#!/usr/bin/env python3
"""Checks that a running unit in the emulator is silent on IPv6, which is not built in (LWIP_IPV6=n). Usage:
  OT3_FRAMES=1 tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/ipv6_check.py
A second member of the unit's network sends the frames of Ethernet itself: a question for the neighbour with the address that the unit would have, a ping to it
and to all, a connection to the web page and a question over mDNS. An ARP question before and after shows that the unit hears it. Exit code 1 if something of
IPv6 comes from the unit, also if that was before these questions: since the start every frame is recorded. The same check has to fail with an image that has IPv6 and asks for its address (esp_netif_create_ip6_linklocal)."""
import ipaddress
import os
import socket
import struct
import sys
import time

ARP, IPV6 = 0x0806, 0x86DD
ICMP, TCP, UDP = 58, 6, 17
OUR_MAC, OUR_IPV4 = bytes.fromhex('020000000099'), ipaddress.IPv4Address('10.0.2.77').packed
UNIT_IPV4 = ipaddress.IPv4Address('10.0.2.15').packed
RECORD = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../firmware/build', os.environ.get('OT3_VARIANT', 'emulator'), 'frames.pcap')
TO_ALL = b'\xff' * 6
WAIT_S = 3


def address_for(mac):
    """The address that a unit gives itself (RFC 4291, appendix A)."""
    return ipaddress.IPv6Address('fe80::').packed[:8] + bytes([mac[0] ^ 2]) + mac[1:3] + b'\xff\xfe' + mac[3:]


def checksum(data):
    total = sum(struct.unpack(f'!{(len(data) + 1) // 2}H', data + b'\0' * (len(data) % 2)))
    while total >> 16:
        total = (total & 0xFFFF) + (total >> 16)
    return ~total & 0xFFFF


class Line:
    """Our place at the unit's network: QEMU hands every frame over with its length in front."""

    def __init__(self, port):
        self.socket = socket.create_connection(('127.0.0.1', port), timeout=5)
        self.received = b''

    def send(self, target, kind, content):
        frame = (target + OUR_MAC + struct.pack('!H', kind) + content).ljust(60, b'\0')
        self.socket.sendall(struct.pack('!I', len(frame)) + frame)

    def send_ipv6(self, mac, target, protocol, content, place_of_sum):
        """With the check sum, whose place in the content is given."""
        source = address_for(OUR_MAC)
        total = checksum(source + target + struct.pack('!II', len(content), protocol) + content)
        content = content[:place_of_sum] + struct.pack('!H', total or 0xFFFF) + content[place_of_sum + 2:]
        self.send(mac, IPV6, struct.pack('!IHBB', 6 << 28, len(content), protocol, 255) + source + target + content)

    def frames(self, seconds):
        """Everything that comes within this time."""
        end = time.monotonic() + seconds
        while (left := end - time.monotonic()) > 0:
            self.socket.settimeout(left)
            try:
                piece = self.socket.recv(65536)
            except TimeoutError:
                return
            if not piece:
                raise ConnectionError('the emulator has ended')
            self.received += piece
            while len(self.received) >= 4 and len(self.received) >= 4 + (length := struct.unpack('!I', self.received[:4])[0]):
                yield self.received[4:4 + length]
                self.received = self.received[4 + length:]


def mac_of_unit(line):
    """The answer of the unit to an ARP question of ours."""
    line.send(TO_ALL, ARP, struct.pack('!HHBBH', 1, 0x0800, 6, 4, 1) + OUR_MAC + OUR_IPV4 + b'\0' * 6 + UNIT_IPV4)
    found = None
    for frame in line.frames(WAIT_S):
        if frame[12:14] == struct.pack('!H', ARP) and frame[20:22] == b'\0\2' and frame[28:32] == UNIT_IPV4:
            found = frame[22:28]
    if found is None:
        raise ConnectionError('the unit does not answer ARP, so this check says nothing')
    return found


def multicast(address):
    return b'\x33\x33' + address[12:]


def questions(mac):
    """Name, target in Ethernet, target in IPv6, protocol, content and the place of its check sum."""
    unit = address_for(mac)
    group = ipaddress.IPv6Address('ff02::1:ff00:0').packed[:13] + unit[13:]
    all_nodes, all_mdns = ipaddress.IPv6Address('ff02::1').packed, ipaddress.IPv6Address('ff02::fb').packed
    neighbour = struct.pack('!BBHI', 135, 0, 0, 0) + unit + b'\1\1' + OUR_MAC
    ping = struct.pack('!BBHHH', 128, 0, 0, 0x4F54, 1) + b'open thermostat'
    connection = struct.pack('!HHIIBBHHH', 40000, 80, 1, 0, 5 << 4, 2, 4096, 0, 0)
    name = b''.join(bytes([len(part)]) + part for part in (b'_http', b'_tcp', b'local')) + b'\0'
    question = struct.pack('!HHHHHH', 0, 0, 1, 0, 0, 0) + name + struct.pack('!HH', 12, 1)
    mdns = struct.pack('!HHHH', 5353, 5353, 8 + len(question), 0) + question
    return [('neighbour', multicast(group), group, ICMP, neighbour, 2), ('ping', mac, unit, ICMP, ping, 2),
            ('ping to all', multicast(all_nodes), all_nodes, ICMP, ping, 2), ('web page', mac, unit, TCP, connection, 16),
            ('mDNS', multicast(all_mdns), all_mdns, UDP, mdns, 6)]


def recorded():
    """The frames of the record that the emulator has written since its start."""
    with open(RECORD, 'rb') as file:
        file.read(24)
        while len(head := file.read(16)) == 16:
            yield file.read(struct.unpack('<4I', head)[2])


def main():
    line = Line(int(os.environ['OT3_FRAMES_PORT']))
    mac, answers = mac_of_unit(line), {}
    for name, *question in questions(mac):
        line.send_ipv6(*question)
        found = [frame for frame in line.frames(WAIT_S) if frame[6:12] == mac and frame[12:14] == struct.pack('!H', IPV6)]
        if found:
            answers[name] = ', '.join(f'protocol {frame[20]} type {frame[54]}' for frame in found)
    if mac_of_unit(line) != mac:
        raise ConnectionError('another unit answers')
    early = sum(frame[6:12] == mac and frame[12:14] == struct.pack('!H', IPV6) for frame in recorded())
    if early:
        answers['since the start'] = f'{early} frames'
    print(f'WRONG, IPv6 comes from the unit: {answers}' if answers else f'nothing over IPv6 to {len(questions(mac))} questions')
    return 1 if answers else 0


if __name__ == '__main__':
    sys.exit(main())
