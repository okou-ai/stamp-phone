"""Read-only macOS check for Stamp P4X. No pairing, media, or HID traffic."""
import concurrent.futures
import http.client
import plistlib
import re
import socket
import subprocess
import sys

mac = sys.argv[1].upper()
assert re.fullmatch(r'([0-9A-F]{2}:){5}[0-9A-F]{2}', mac)
compact = mac.replace(':', '')
name = 'Stamp P4X'
raop_name = compact + '@' + name
host = 'stamp-p4x-' + compact[-6:].lower() + '.local.'
airplay = '_airplay._tcp'
raop = '_raop._tcp'


def dns(args):
    try:
        out = subprocess.check_output(['dns-sd', *args, 'local.'],
                                      stderr=subprocess.STDOUT, timeout=6)
    except subprocess.TimeoutExpired as exc:
        out = exc.output or b''
    return out.decode('utf-8', 'replace').replace(r'\032', ' ')


def browse(service, result, instance):
    assert any(' Add ' in line and service in line and line.rstrip().endswith(instance)
               for line in result.splitlines()), service + ' not visible in browse'
    print(service, 'browse OK')


def resolve(result, instance):
    assert any(instance in line and 'can be reached at ' + host + ':7000' in line
               for line in result.splitlines()), instance + ' missing SRV or wrong host'
    return dict(re.findall(r'(?:^|\s)(\w+)=([^\s]+)', result))


with concurrent.futures.ThreadPoolExecutor(4) as pool:
    ab, rb, al, rl = pool.map(dns, [('-B', airplay), ('-B', raop),
                                  ('-L', name, airplay), ('-L', raop_name, raop)])

browse(airplay, ab, name)
browse(raop, rb, raop_name)
ap = resolve(al, name)
rp = resolve(rl, raop_name)
assert ap['deviceid'].upper() == mac
assert ap['pk'] == rp['pk'] and len(ap['pk']) == 64
assert ap['features'] == rp['ft'] == '0x5A7FFEE6,0x0'
assert ap['model'] == rp['am'] and ap['srcvers'] == rp['vs']
assert ap['pi'].lower().endswith(compact.lower())
ip = socket.gethostbyname(host)
print('Paired SRV/TXT identity and features verified:', host, ip, 7000)


def read(method, path, seq=True):
    with socket.create_connection((ip, 7000), timeout=4) as sock:
        header = 'CSeq: 1\r\n' if seq else ''
        sock.sendall(f'{method} {path} RTSP/1.0\r\n{header}\r\n'.encode())
        with sock.makefile('rb') as f:
            assert f.readline(512).startswith(b'RTSP/1.0 200')
            n = 0
            for i in range(40):
                line = f.readline(4096).strip()
                if not line:
                    break
                if line.lower().startswith(b'content-length:'):
                    n = int(line.split(b':')[1])
            assert 0 <= n < 65536
            return f.read(n)


def txt(raw):
    items = {}
    while raw:
        n = raw[0]
        assert 0 < n < len(raw)
        key, value = raw[1:1+n].decode().split('=', 1)
        items[key] = value
        raw = raw[1+n:]
    return items


read('OPTIONS', '*')
info = plistlib.loads(read('GET', '/info'))
d = info['displays'][0]
assert info['deviceID'].upper() == mac and info['name'] == name
assert info['pi'] == ap['pi'] and info['pk'].hex() == ap['pk']
assert info['features'] == 0x5A7FFEE6 and info['audioFormats']
assert (d['widthPixels'], d['heightPixels'], d['maxFPS']) == (640, 420, 5)
print('OPTIONS and /info 200, hardware verified, 640x420 @ 5 fps')
both = plistlib.loads(read('GET', '/info?txtAirPlay&txtRAOP', seq=False))
for record, expected in [('txtAirPlay', ap), ('txtRAOP', rp)]:
    fields = txt(both[record])
    assert all(expected.get(k) == v for k, v in fields.items()), record
    print(record, 'matches Bonjour')
conn = http.client.HTTPConnection(ip, 7000, timeout=4)
conn.request('GET', '/check')
resp = conn.getresponse()
assert resp.status == 200 and resp.getheader('Cache-Control') == 'no-store'
assert resp.read(512).decode().startswith('Stamp P4X 已连通')
conn.close()
print('LAN reachability check OK')

conn = http.client.HTTPConnection(ip, 80, timeout=4)
conn.request('GET', '/')
response = conn.getresponse()
assert response.status == 200 and '局域网直连' in response.read().decode()
for path in ['/api/status', '/snapshot.jpg']:
    conn.request('GET', path)
    response = conn.getresponse()
    assert response.status == 403 and response.read() == b'{"ok":false}'
conn.close()
print('LAN shell available, unauthenticated state and image access rejected')
