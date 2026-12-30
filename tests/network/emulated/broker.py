"""A small MQTT broker for the tests in the emulator: one client at a time, quality of service 0, on 127.0.0.1 only. It does what a test tells it: refuse a
login, go away, stop reading. Everything that the client does is kept for the test."""
import dataclasses
import socket
import ssl
import threading
import time

CONNECT, CONNACK, PUBLISH, SUBSCRIBE, SUBACK, PINGREQ, PINGRESP, DISCONNECT = 1, 2, 3, 8, 9, 12, 13, 14


@dataclasses.dataclass
class Message:
    topic: str
    payload: str
    retained: bool
    time: float


@dataclasses.dataclass
class Login:
    client_id: str
    keep_alive_s: int
    time: float
    user: str | None = None
    password: str | None = None
    will: Message | None = None


def text(data):
    """Bytes with their length in front."""
    return len(data).to_bytes(2, 'big') + data


def packet(kind, body, flags=0):
    size, rest = b'', len(body)
    while True:
        size += bytes([rest % 128 | (128 if rest > 127 else 0)])
        rest //= 128
        if not rest:
            return bytes([kind << 4 | flags]) + size + body


def matches(pattern, topic):
    return topic == pattern or pattern.endswith('/#') and topic.startswith(pattern[:-1])


class Reader:
    def __init__(self, data):
        self.data, self.position = data, 0

    def take(self, count):
        self.position += count
        return self.data[self.position - count:self.position]

    def number(self, count=2):
        return int.from_bytes(self.take(count), 'big')

    def text(self):
        return self.take(self.number())


class Broker:
    def __init__(self, port):
        self.port = port
        self.answer = 0          # to a login: 0 is yes, 4 and 5 are no
        self.tls = None          # an ssl.SSLContext, if it wants TLS
        self.suback = 0          # to a subscription: 0 is yes, 128 is no, None is no answer at all
        self.refused_tls = []    # why the other side did not want ours
        self.reads = threading.Event()
        self.reads.set()
        self.logins, self.messages, self.filters, self.retained = [], [], [], {}
        self.farewells = 0
        self.client = self.listener = None
        self.lock = threading.Lock()

    def open(self):
        self.listener = socket.create_server(('127.0.0.1', self.port))
        self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)   # before the connection, or it does not count
        threading.Thread(target=self._listen, args=(self.listener,), daemon=True).start()

    def close(self):
        """The broker is gone: no connection and no new one."""
        listener, self.listener = self.listener, None
        listener.shutdown(socket.SHUT_RDWR)
        listener.close()
        self.drop()

    def drop(self):
        """Breaks the connection without a word."""
        client = self.client
        if client:
            client.shutdown(socket.SHUT_RDWR)

    def publish(self, topic, payload, retained=False):
        """As if another client had sent it: whoever is subscribed gets it without the mark `retained`."""
        data = payload if isinstance(payload, bytes) else payload.encode()
        if retained:
            self.retained[topic] = data
        with self.lock:
            if self.client and any(matches(pattern, topic) for pattern in self.filters):
                self.client.sendall(packet(PUBLISH, text(topic.encode()) + data))

    def _listen(self, listener):
        while self.listener is listener:
            try:
                connection = listener.accept()[0]
            except OSError:
                return
            threading.Thread(target=self._serve, args=(connection,), daemon=True).start()

    def _packets(self, connection):
        stream = connection.makefile('rb')
        while True:
            self.reads.wait()
            head = stream.read(1)
            if not head:
                return
            size = shift = 0
            while True:
                byte = stream.read(1)[0]
                size |= (byte & 127) << shift
                shift += 7
                if byte < 128:
                    break
            body = stream.read(size)
            if len(body) < size:
                return
            yield head[0] >> 4, head[0] & 15, Reader(body)

    def _serve(self, connection):
        login, parted = None, False
        try:
            if self.tls:
                connection = self.tls.wrap_socket(connection, server_side=True)
            for kind, flags, body in self._packets(connection):
                if kind == CONNECT:
                    login = self._read_login(body)
                    self.logins.append(login)
                    connection.sendall(packet(CONNACK, bytes([0, self.answer])))
                    if self.answer:
                        login = None
                        break
                    self.filters = []
                    self.client = connection
                elif kind == PUBLISH:
                    self._keep(Message(body.text().decode(), body.data[body.position:].decode(), bool(flags & 1), time.monotonic()))
                elif kind == SUBSCRIBE:
                    self._subscribe(connection, body)
                elif kind == PINGREQ:
                    connection.sendall(packet(PINGRESP, b''))
                elif kind == DISCONNECT:
                    parted = True
                    self.farewells += 1
        except ssl.SSLError as error:
            self.refused_tls.append(error.reason)
        except (OSError, IndexError):
            pass
        with self.lock:
            if self.client is connection:
                self.client = None
        connection.close()
        if login and login.will and not parted:
            self._keep(login.will)

    def _keep(self, message):
        self.messages.append(message)
        if message.retained:
            self.retained[message.topic] = message.payload.encode()

    def _read_login(self, body):
        assert body.text() == b'MQTT' and body.number(1) == 4
        flags = body.number(1)
        login = Login(keep_alive_s=body.number(), client_id=body.text().decode(), time=time.monotonic())
        if flags & 4:
            topic = body.text().decode()
            login.will = Message(topic, body.text().decode(), bool(flags & 32), login.time)
        if flags & 128:
            login.user = body.text().decode()
        if flags & 64:
            login.password = body.text().decode()
        return login

    def _subscribe(self, connection, body):
        number, count = body.take(2), 0
        while body.position < len(body.data):
            pattern = body.text().decode()
            body.take(1)
            count += 1
            self.filters.append(pattern)
            with self.lock:
                for topic, data in list(self.retained.items()):
                    if matches(pattern, topic):
                        connection.sendall(packet(PUBLISH, text(topic.encode()) + data, flags=1))
        if self.suback is not None:
            connection.sendall(packet(SUBACK, number + bytes([self.suback] * count)))
