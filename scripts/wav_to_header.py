#!/usr/bin/env python3
# Конвертирует WAV в C++-заголовок с byte array (паттерн как у шрифтов в src/ui/fonts/).
# Использование: python3 scripts/wav_to_header.py input.wav out_header.h array_name
# Рекомендуется WAV PCM 22050 Hz, mono, 16 bit.
import sys, os

def main():
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(1)
    src, dst, name = sys.argv[1], sys.argv[2], sys.argv[3]
    data = open(src, 'rb').read()
    lines = []
    lines.append('#pragma once\n')
    lines.append(f'inline unsigned char {name}[] = {{\n')
    row = []
    for i, b in enumerate(data):
        row.append(f'0x{b:02x}')
        if len(row) == 12:
            lines.append('  ' + ', '.join(row) + ',\n')
            row = []
    if row:
        lines.append('  ' + ', '.join(row) + '\n')
    lines.append('};\n')
    open(dst, 'w').write(''.join(lines))
    print(f'{os.path.basename(src)} ({len(data)} bytes) -> {dst} as {name}')

if __name__ == '__main__':
    main()
