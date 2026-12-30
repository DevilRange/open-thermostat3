"""A time server in the network of the emulated unit, which has no other way to a clock: QEMU keeps everything but the web page and the broker away. It
is one more member of that network (OT3_FRAMES_PORT of firmware/emulate.sh) at 10.0.2.77, answers ARP and the time questions, and tells the time of the PC."""
import socket
import struct
import sys
import threading
import time
from pathlib import Path

sys.path.append(str(Path(__file__).resolve().parent.parent / 'network/emulated'))
from ipv6_check import ARP, OUR_IPV4, OUR_MAC, UDP, Line, checksum  # noqa: E402

ADDRESS = socket.inet_ntoa(OUR_IPV4)
IPV4, PORT = 0x0800, 123
SECONDS_1900_TO_1970 = 2208988800


def ntp_time(unix_s):
    return struct.pack('!II', int(unix_s) + SECONDS_1900_TO_1970, int(unix_s % 1 * 2**32))


def answer_to(question, now_s):
    """RFC 4330: a server of the first level. What the unit calls its own time comes back, so that it knows the answer is for this question."""
    now = ntp_time(now_s)
    return struct.pack('!BBbbII4s', 0x24, 1, 6, -20, 0, 0, b'LOCL') + now + question[40:48] + now + now


class TimeServer:
    def __init__(self, port):
        self.answers = 0
        self.line = Line(port)
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self):
        try:
            while True:
                for frame in self.line.frames(3600):
                    self._take(frame)
        except OSError:
            pass  # the unit has no power

    def _take(self, frame):
        sender, kind, content = frame[6:12], struct.unpack('!H', frame[12:14])[0], frame[14:]
        if kind == ARP and content[6:8] == b'\0\1' and content[24:28] == OUR_IPV4:
            self.line.send(sender, ARP, struct.pack('!HHBBH', 1, IPV4, 6, 4, 2) + OUR_MAC + OUR_IPV4 + content[8:18])
        elif kind == IPV4 and content[9] == UDP and content[16:20] == OUR_IPV4:
            datagram = content[(content[0] & 15) * 4:]
            source_port, port, length = struct.unpack('!HHH', datagram[:6])
            question = datagram[8:length]
            if port == PORT and len(question) >= 48 and question[0] & 7 == 3:
                self._send(sender, content[12:16], source_port, answer_to(question, time.time()))
                self.answers += 1

    def _send(self, mac, address, port, data):
        datagram = struct.pack('!HHHH', PORT, port, 8 + len(data), 0) + data  # without a check sum, as IPv4 allows
        head = struct.pack('!BBHHHBBH', 0x45, 0, 20 + len(datagram), 0, 0, 64, UDP, 0) + OUR_IPV4 + address
        self.line.send(mac, IPV4, head[:10] + struct.pack('!H', checksum(head)) + head[12:] + datagram)
