"""The weather services and their name server for a unit in the emulator, all on this computer. Only made-up keys and places. The key says what comes back."""
import json
import socket
import threading
import time

THIS_COMPUTER = '10.0.2.2'   # as the unit sees it
OK = b'HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n'


def with_length(body, head=OK):
    return head + b'Content-Length: %d\r\n\r\n' % len(body) + body


def temperatures(weather_api, measured, feels_like):
    """Shaped like the answers of the two services, with other members around the temperatures."""
    if weather_api:
        return {'location': {'name': 'Nowhere'}, 'current': {'temp_c': measured, 'temp_f': 1, 'feelslike_c': feels_like}}
    return {'coord': {'lon': 0, 'lat': 0}, 'main': {'temp': measured, 'feels_like': feels_like, 'humidity': 81}, 'cod': 200}


def name_server():
    with open('/etc/resolv.conf', encoding='ascii') as lines:
        return next(line.split()[1] for line in lines if line.startswith('nameserver'))


class StandIn:
    """`requests` has one entry per connection: [time of its begin, text of the request, time of its end or None]."""

    def __init__(self):
        self.requests = []
        self.names = []
        self.knows_names = True
        self.dns = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.dns.bind((name_server(), 53))
        self.web = socket.create_server(('127.0.0.1', 80))
        for work in (self.answer_names, self.accept):
            threading.Thread(target=work, daemon=True).start()

    def answer_names(self):
        while True:
            question, sender = self.dns.recvfrom(512)
            end = question.index(b'\0', 12)
            self.names.append('.'.join(part.decode() for part in labels(question[12:end])))
            is_ipv4 = question[end + 1:end + 3] == b'\0\1'
            count = b'\0\1' if self.knows_names and is_ipv4 else b'\0\0'
            flags = b'\x81\x80' if self.knows_names else b'\x81\x83'
            answer = question[:2] + flags + b'\0\1' + count + b'\0\0\0\0' + question[12:end + 5]
            if count == b'\0\1':
                answer += b'\xc0\x0c\0\1\0\1\0\0\0\0\0\4' + socket.inet_aton(THIS_COMPUTER)
            self.dns.sendto(answer, sender)

    def accept(self):
        while True:
            connection, _ = self.web.accept()
            threading.Thread(target=self.serve, args=(connection,), daemon=True).start()

    def serve(self, connection):
        entry = [time.monotonic(), '', None]
        self.requests.append(entry)
        try:
            data = b''
            while b'\r\n\r\n' not in data:
                piece = connection.recv(1024)
                if not piece:
                    return
                data += piece
            entry[1] = data.decode('latin-1')
            answer(connection, entry[1])
        except OSError:
            pass   # the unit has ended it
        finally:
            connection.close()
            entry[2] = time.monotonic()


def labels(name):
    while name:
        yield name[1:1 + name[0]]
        name = name[1 + name[0]:]


def drip(connection, begin, pause_s, piece=b'x'):
    """Something comes all the time, but no end. Ends with an error as soon as the unit has closed the connection."""
    connection.sendall(begin)
    while True:
        time.sleep(pause_s)
        connection.sendall(piece)


def answer(connection, request):
    weather_api = request.startswith('GET /v1/')
    good = json.dumps(temperatures(weather_api, -3.5, -8.25)).encode()
    special = {
        'refused': with_length(b'{}', b'HTTP/1.1 401 Unauthorized\r\n'),
        'quota': with_length(b'{}', b'HTTP/1.1 429 Too Many Requests\r\n'),
        'moved': with_length(b'', b'HTTP/1.1 301 Moved Permanently\r\nLocation: http://api.weatherapi.com/other\r\n'),
        'damaged': with_length(good[:-9]),
        'broken': OK + b'Content-Length: 500\r\n\r\n' + good,
        'chunked': OK + b'Transfer-Encoding: chunked\r\n\r\n' + b''.join(b'%x\r\n%s\r\n' % (len(part), part) for part in (good[:40], good[40:])) + b'0\r\n\r\n',
        'unmeasured': OK + b'\r\n' + good,   # its end is that of the connection
        'large': with_length(b'{"a":"' + b'x' * 100_000 + b'"}'),
    }
    for word, text in special.items():
        if word in request:
            connection.sendall(text)
            return
    if 'silent' in request:
        connection.recv(1)   # nothing is said until the unit ends it
    elif 'slowhead' in request:
        drip(connection, b'HTTP/1.1 200 OK\r\nX-Long: ', 1)
    elif 'slowlines' in request:
        drip(connection, OK, 1, b'X-Line: x\r\n')
    elif 'hugehead' in request:
        connection.sendall(OK + b'X-Line: x\r\n' * 5000)
        connection.recv(1)
    elif 'slowbody' in request:
        drip(connection, OK + b'Content-Length: 3000\r\n\r\n{"a":"', 1)
    elif 'late' in request:
        time.sleep(4)
        connection.sendall(with_length(good))
    else:
        connection.sendall(with_length(good))
