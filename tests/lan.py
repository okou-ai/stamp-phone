"""Exercise an approved LAN session from macOS. No HID reports or preview reads."""
from base64 import b64encode
from hashlib import sha1
from http.client import HTTPConnection
import json
import math
import os
import secrets
import socket
import statistics
import subprocess
import sys
import time


def verify(host, expected_mac):
    address = socket.gethostbyname(host)
    conn = HTTPConnection(address, timeout=4)
    conn.request('GET', '/')
    r = conn.getresponse()
    assert r.status == 200 and '局域网直连' in r.read().decode()
    assert expected_mac.lower() in subprocess.check_output(['arp', '-n', address]).decode().lower()
    conn.close()
    return address


def request(method, path, key=None, ticket=None, status=200):
    conn = HTTPConnection(ip, timeout=4)
    headers = {}
    if key:
        headers['X-Stamp-Session'] = key
    if ticket:
        headers['X-Stamp-Ticket'] = ticket
    if path == '/api/lan':
        headers['X-Stamp-LAN'] = '1'
    conn.request(method, path, headers=headers)
    r = conn.getresponse()
    assert r.status == status, (method, path, r.status)
    val = json.loads(r.read())
    conn.close()
    return val


class InputCheck:
    def __init__(self):
        self.sock = socket.create_connection((ip, 8081), 4)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.reader = self.sock.makefile('rb')
        nonce = b64encode(secrets.token_bytes(16)).decode()
        self.sock.sendall((f'GET /input HTTP/1.1\r\nHost: {ip}:8081\r\nOrigin: http://{ip}\r\n'
                           'Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n'
                           f'Sec-WebSocket-Key: {nonce}\r\n\r\n').encode())
        assert b' 101 ' in self.reader.readline(512)
        fields = {}
        for _ in range(30):
            line = self.reader.readline(1024).strip()
            if not line:
                break
            k, v = line.split(b':', 1)
            fields[k.lower()] = v.strip()
        spec = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11'
        assert fields[b'sec-websocket-accept'] == b64encode(sha1((nonce + spec).encode()).digest())

    def text(self, msg):
        data = msg.encode()
        assert 0 < len(data) <= 32
        mask = secrets.token_bytes(4)
        self.sock.sendall(bytes([0x81, 128 + len(data)]) + mask +
                          bytes(c ^ mask[i % 4] for i, c in enumerate(data)))
        header = self.reader.read(2)
        if not header or header[0] == 0x88:
            return 'closed'
        assert header[0] == 0x81 and header[1] <= 125
        return self.reader.read(header[1]).decode()

    def close(self):
        self.reader.close()
        self.sock.close()


ip = verify(sys.argv[1], sys.argv[2])
ticket = sys.stdin.readline().strip()
assert len(ticket) == 32
request('GET', '/api/status', status=403)
request('POST', '/api/lan', status=403)
request('POST', '/api/mouse', status=403)
request('POST', '/api/tap', status=403)
request('POST', '/api/pair', status=403)
key = request('POST', '/api/claim', ticket=ticket)['session']
assert len(key) == 32
try:
    request('POST', '/api/claim', ticket=ticket, status=403)
    first = request('GET', '/api/status', key=key)
    assert first['web'] and first['mdns'] and first['rtsp']
    # An obsolete BLE connection ID cannot generate a touch. No image is read.
    old = dict(width=332, height=720, seq=1, stream=1, reports=first['reports'],
               tick=first['tick'], touch=2, rotation=0, x=5000, y=5000)
    assert first['touch'] != old['touch']  # real link IDs are odd
    for body, expected in [({}, 400), (dict(old, x=10001), 400),
                           (dict(old, rotation=90), 400), (old, 409)]:
        check = HTTPConnection(ip, timeout=4)
        check.request('POST', '/api/tap', body=json.dumps(body), headers={
            'X-Stamp-Touch':'1','X-Stamp-Session':key,'Content-Type':'application/json'})
        response = check.getresponse()
        assert response.status == expected, response.status
        response_body = response.read()
        if expected == 409:
            assert json.loads(response_body) == dict(ok=False, sent=False, reason='link', seq=old['seq'])
        check.close()
    print('Tap validation OK for missing fields, invalid coordinates, rotation and mismatched connection')
    print('Session OK, one-use ticket consumed, mouse', first['ble'], 'touch', bool(first['touch']), 'cast', first['cast'])
    ws = InputCheck()
    assert ws.text(key) == 'ready'
    samples = []
    for i in range(60):
        t = time.monotonic()
        assert ws.text('ping') == 'pong'
        samples.append(round(1000 * (time.monotonic() - t), 1))
        time.sleep(0.016)
    print('Input socket ping ms, n/min/median/p95/max', len(samples), min(samples),
          statistics.median(samples), sorted(samples)[math.ceil(len(samples)*.95)-1], max(samples))
    last = request('GET', '/api/status', key=key)
    print('Board reports before and after', first['reports'], last['reports'])
finally:
    assert request('POST', '/api/leave', key=key)['ok']
request('GET', '/api/status', key=key, status=403)
try:
    assert ws.text('ping') == 'closed'
except (ConnectionResetError, BrokenPipeError):
    pass
ws.close()
print('Revoked on HTTP and existing WebSocket, no mouse input requested')
