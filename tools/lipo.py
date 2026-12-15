#!/usr/bin/env python3
"""Merge thin Mach-O files into one universal (fat) binary, like Apple's lipo -create.
Usage: lipo.py out in1 in2 ..."""
import struct, sys

CPU = {0x01000007: (3, 12), 0x0100000C: (0, 14)}  # x86_64: subtype ALL, align 2^12 ; arm64: subtype ALL, align 2^14

def main(out, *ins):
    slices = []
    for path in ins:
        data = open(path, 'rb').read()
        magic, cputype, cpusub = struct.unpack('<III', data[:12])
        if magic != 0xFEEDFACF:
            sys.exit(f'{path}: not a 64-bit little-endian Mach-O')
        slices.append((cputype, cpusub, data))
    hdr = struct.pack('>II', 0xCAFEBABE, len(slices))
    offset = 1 << 14
    entries, body = b'', []
    for cputype, cpusub, data in slices:
        align = CPU.get(cputype, (0, 14))[1]
        offset = (offset + (1 << align) - 1) & ~((1 << align) - 1)
        entries += struct.pack('>IIIII', cputype, cpusub, offset, len(data), align)
        body.append((offset, data))
        offset += len(data)
    blob = bytearray(offset)
    blob[:len(hdr) + len(entries)] = hdr + entries
    for off, data in body:
        blob[off:off + len(data)] = data
    open(out, 'wb').write(blob)

if __name__ == '__main__':
    main(*sys.argv[1:])
