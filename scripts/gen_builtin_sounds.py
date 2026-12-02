import math, struct, os

SR = 22050
OUT = os.path.join(os.path.dirname(__file__), '..', 'src', 'ui', 'sounds')

def envelope(i, n, attack=0.004, release=0.03):
    t = i / SR
    dur = n / SR
    a = min(1.0, t / attack) if attack > 0 else 1.0
    r = min(1.0, (dur - t) / release) if release > 0 else 1.0
    return max(0.0, min(a, r)) * (0.25 + 0.75 * math.exp(-3.0 * t))

def write_header(path, name, pcm):
    data = b'RIFF' + struct.pack('<I', 36 + len(pcm) * 2) + b'WAVE'
    data += b'fmt ' + struct.pack('<IHHIIHH', 16, 1, 1, SR, SR * 2, 2, 16)
    data += b'data' + struct.pack('<I', len(pcm) * 2)
    for s in pcm:
        s = max(-1.0, min(1.0, s))
        v = int(s * 32767 + 0.5) if s >= 0 else int(s * 32767 - 0.5)
        data += struct.pack('<h', v)
    lines = ['#pragma once\n', f'inline unsigned char {name}[] = {{\n']
    for off in range(0, len(data), 12):
        chunk = data[off:off + 12]
        lines.append('  ' + ', '.join(f'0x{b:02x}' for b in chunk) + ',\n')
    lines.append('};\n')
    open(path, 'w').write(''.join(lines))
    print(path, len(data), 'bytes')

os.makedirs(OUT, exist_ok=True)

n = int(SR * 0.10)
pcm = [0.55 * envelope(i, n) * math.sin(2 * math.pi * 987.77 * i / SR) for i in range(n)]
write_header(os.path.join(OUT, 'notify.h'), 'snd_notify_wav', pcm)

n = int(SR * 0.20)
pcm = []
for i in range(n):
    t = i / SR
    f = 784.0 if t < 0.095 else 622.0
    pcm.append(0.5 * envelope(i, n) * math.sin(2 * math.pi * f * i / SR))
write_header(os.path.join(OUT, 'warning.h'), 'snd_warning_wav', pcm)

n = int(SR * 0.22)
pcm = []
for i in range(n):
    t = i / SR
    f = 440.0 + (150.0 - 440.0) * (t / (n / SR))
    s = math.sin(2 * math.pi * f * i / SR)
    pcm.append(0.5 * envelope(i, n) * math.tanh(2.2 * s))
write_header(os.path.join(OUT, 'error.h'), 'snd_error_wav', pcm)
