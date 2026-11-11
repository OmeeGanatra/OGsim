"""Unpack an Assetto Corsa data.acd (the packed 'data' folder of a car).

python3 acd.py <car folder>            -> writes <car folder>/data/*
The file is obfuscated with a key derived from the car's folder name (the folder must keep its original name).
"""
import os, struct, sys


def _cdiv(a, b):  # C-style integer division / remainder (truncate toward zero)
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


def _cmod(a, b):
    return a - _cdiv(a, b) * b


def key_for(folder_name):
    s = [ord(c) for c in folder_name.lower()]
    n = len(s)
    k1 = sum(s)
    k2 = 0
    for i in range(0, n - 1, 2): k2 = s[i] * k2 - s[i + 1]
    k3 = 0
    for i in range(1, n - 3, 3): k3 = _cdiv(s[i] * k3, s[i + 1] + 0x1b) - 0x1b - s[i - 1]
    k4 = 0x1683
    for i in range(1, n): k4 -= s[i]
    k5 = 0x42
    for i in range(1, n - 4, 4): k5 = (s[i - 1] + 0xf) * ((s[i] + 0xf) * k5) + 0x16
    k6 = 0x65
    for i in range(0, n - 2, 2): k6 -= s[i]
    k7 = 0xab
    for i in range(0, n - 2, 2): k7 = _cmod(k7, s[i])
    k8 = 0xab
    for i in range(0, n - 1): k8 = _cdiv(k8, s[i]) + s[i + 1]
    return '-'.join(str(k & 0xff) for k in (k1, k2, k3, k4, k5, k6, k7, k8))


def unpack(path, folder_name):
    raw = open(path, 'rb').read()
    key = [ord(c) for c in key_for(folder_name)]
    pos = 0
    if struct.unpack_from('<i', raw, 0)[0] == -1111: pos = 8
    out = {}
    while pos < len(raw):
        n = struct.unpack_from('<i', raw, pos)[0]; pos += 4
        name = raw[pos:pos + n].decode('utf-8', 'replace'); pos += n
        size = struct.unpack_from('<i', raw, pos)[0]; pos += 4
        vals = struct.unpack_from(f'<{size}i', raw, pos); pos += size * 4
        out[name] = bytes((v - key[i % len(key)]) & 0xff for i, v in enumerate(vals))
    return out


if __name__ == '__main__':
    car = sys.argv[1].rstrip('/')
    name = sys.argv[2] if len(sys.argv) > 2 else os.path.basename(car)
    files = unpack(os.path.join(car, 'data.acd'), name)
    os.makedirs(os.path.join(car, 'data'), exist_ok=True)
    for n, b in files.items():
        open(os.path.join(car, 'data', n), 'wb').write(b)
    print(len(files), 'files;', 'car.ini starts:', files.get('car.ini', b'')[:60])
