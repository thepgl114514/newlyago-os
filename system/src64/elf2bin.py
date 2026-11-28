# -*- coding: utf-8 -*-
"""Minimal ELF64 -> flat binary converter (replacement for objcopy -O binary).

Writes all PT_LOAD segments back to back, padded with zeros up to their
virtual addresses, starting at the lowest virtual address.
"""
import struct
import sys


def elf_to_binary(elf_path, out_path):
    data = open(elf_path, "rb").read()
    if data[:4] != b"\x7fELF" or data[4] != 2:
        raise SystemExit("not an ELF64 file: " + elf_path)

    e_phoff = struct.unpack_from("<Q", data, 0x20)[0]
    e_phentsize = struct.unpack_from("<H", data, 0x36)[0]
    e_phnum = struct.unpack_from("<H", data, 0x38)[0]

    segs = []
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type = struct.unpack_from("<I", data, off)[0]
        if p_type != 1:                     # PT_LOAD
            continue
        p_offset = struct.unpack_from("<Q", data, off + 0x10)[0]
        p_vaddr = struct.unpack_from("<Q", data, off + 0x18)[0]
        p_filesz = struct.unpack_from("<Q", data, off + 0x20)[0]
        p_memsz = struct.unpack_from("<Q", data, off + 0x28)[0]
        segs.append((p_vaddr, p_offset, p_filesz, p_memsz))

    if not segs:
        raise SystemExit("no loadable segments")

    segs.sort()
    base = segs[0][0]
    out = bytearray()
    for vaddr, offset, filesz, memsz in segs:
        target = vaddr - base
        if target > len(out):
            out.extend(b"\0" * (target - len(out)))
        chunk = data[offset:offset + filesz]
        end = target + len(chunk)
        if end > len(out):
            out.extend(b"\0" * (end - len(out)))
        out[target:end] = chunk
        # zero-fill the .bss part
        if memsz > filesz:
            need = target + memsz
            if need > len(out):
                out.extend(b"\0" * (need - len(out)))

    open(out_path, "wb").write(bytes(out))
    print("elf2bin: %d segments, base 0x%x, %d bytes" % (len(segs), base, len(out)))


if __name__ == "__main__":
    elf_to_binary(sys.argv[1], sys.argv[2])
