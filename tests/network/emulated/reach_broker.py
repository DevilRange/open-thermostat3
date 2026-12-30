"""Connects standard input and output with a broker on this PC. The emulator starts it for every connection of the unit (OT3_BROKER_PORT of
firmware/emulate.sh). Usage: reach_broker.py PORT"""
import os
import socket
import sys
import threading


def pass_on(read, write, finish):
    try:
        while data := read():
            write(data)
    except OSError:
        pass
    finish()


def write_all(data):
    while data:
        data = data[os.write(1, data):]


broker = socket.socket()
# As little as possible in between, so that the unit notices soon when the broker reads nothing.
broker.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 4096)
broker.connect(("127.0.0.1", int(sys.argv[1])))
# Without an answer the unit has gone; without a broker nothing is left to do.
threading.Thread(target=pass_on, args=(lambda: os.read(0, 4096), broker.sendall, lambda: os._exit(0)), daemon=True).start()
pass_on(lambda: broker.recv(65536), write_all, lambda: os._exit(0))
