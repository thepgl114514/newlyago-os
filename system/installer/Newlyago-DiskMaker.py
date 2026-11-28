#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Newlyago OS - boot disk maker
=============================
Writes the newest build/newlyago-*.img onto a physical USB stick so that a
BIOS/Legacy PC can boot Newlyago from it.

Run it in an ADMIN command prompt:

    python Newlyago-DiskMaker.py list
    python Newlyago-DiskMaker.py write <disk-number>
    python Newlyago-DiskMaker.py verify <disk-number>

WARNING: writing replaces the WHOLE target disk (partition table + data).
The tool asks you to type ERASE before it writes anything.
"""
import ctypes
import glob
import json
import os
import re
import subprocess
import sys

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(BASE, "build")
SECTOR = 512


def is_admin():
    try:
        return bool(ctypes.windll.shell32.IsUserAnAdmin())
    except Exception:
        return False


def newest_image():
    imgs = glob.glob(os.path.join(BUILD, "newlyago-*.img"))

    def ver(p):
        m = re.search(r"newlyago-(\d+)\.(\d+)\.(\d+)", os.path.basename(p))
        return tuple(int(x) for x in m.groups()) if m else (0, 0, 0)

    imgs.sort(key=ver)
    return imgs[-1] if imgs else None


def list_disks():
    ps = ("Get-Disk | Select-Object Number,FriendlyName,Size,BusType,PartitionStyle "
          "| ConvertTo-Json -Compress")
    out = subprocess.run(["powershell", "-NoProfile", "-Command", ps],
                         capture_output=True, text=True).stdout.strip()
    if not out:
        print("Could not query disks.")
        return []
    data = json.loads(out)
    if isinstance(data, dict):
        data = [data]
    print("\nPhysical disks on this computer:\n")
    print("  %-4s %-32s %10s  %-8s %s" % ("No.", "Name", "Size", "Bus", "Layout"))
    for d in data:
        size = d.get("Size") or 0
        mark = "  <-- USB" if str(d.get("BusType")).lower() == "usb" else ""
        print("  %-4s %-32s %9.1fG  %-8s %s%s" % (
            d.get("Number"), (d.get("FriendlyName") or "")[:32],
            size / (1024 ** 3), d.get("BusType") or "?",
            d.get("PartitionStyle") or "-", mark))
    print("\nWARNING: the disk you choose will be COMPLETELY ERASED.\n")
    return data


def write_disk(num, img):
    path = "\\\\.\\PhysicalDrive%d" % num
    data = open(img, "rb").read()
    if len(data) % SECTOR:
        data += b"\0" * (SECTOR - len(data) % SECTOR)

    print("\n  target : %s" % path)
    print("  image  : %s (%d bytes)" % (img, len(data)))
    print("  This ERASES the whole disk.")
    if input("\n  type ERASE to continue: ").strip() != "ERASE":
        print("  cancelled")
        return 1

    k32 = ctypes.windll.kernel32
    k32.CreateFileW.restype = ctypes.c_void_p
    handle = k32.CreateFileW(path, 0xC0000000, 3, None, 3, 0, None)
    if handle == ctypes.c_void_p(-1).value or handle is None:
        print("  cannot open %s (error %d) - run as administrator"
              % (path, k32.GetLastError()))
        return 1

    written = ctypes.c_ulong(0)
    ok = k32.WriteFile(handle, data, len(data), ctypes.byref(written), None)
    k32.FlushFileBuffers(handle)
    k32.CloseHandle(handle)
    if not ok:
        print("  write failed (error %d)" % k32.GetLastError())
        return 1
    print("  wrote %d bytes" % written.value)
    return 0


def verify_disk(num):
    path = "\\\\.\\PhysicalDrive%d" % num
    k32 = ctypes.windll.kernel32
    k32.CreateFileW.restype = ctypes.c_void_p
    handle = k32.CreateFileW(path, 0x80000000, 3, None, 3, 0, None)
    if handle == ctypes.c_void_p(-1).value or handle is None:
        print("  cannot open for reading - run as administrator")
        return 1
    buf = ctypes.create_string_buffer(512)
    read = ctypes.c_ulong(0)
    k32.ReadFile(handle, buf, 512, ctypes.byref(read), None)
    k32.CloseHandle(handle)
    b = buf.raw
    sig = (b[510] << 8) | b[511]
    print("  sector 0 signature: 0x%04x %s" % (sig, "OK" if sig == 0xAA55 else "BAD"))
    print("  first bytes: %r" % b.split(b"\0")[0][:40])
    return 0 if sig == 0xAA55 else 1


def main():
    if not is_admin():
        print("This tool must run as administrator")
        print("(right-click the .bat -> Run as administrator).")
        return 2

    img = newest_image()
    if not img:
        print("no image found in build\\ - run: python src64\\build64.py")
        return 1

    cmd = sys.argv[1] if len(sys.argv) > 1 else "list"
    if cmd == "list":
        print("newest image: %s" % img)
        list_disks()
        return 0
    if cmd in ("write", "verify") and len(sys.argv) > 2:
        num = int(sys.argv[2])
        return write_disk(num, img) if cmd == "write" else verify_disk(num)

    print(__doc__)
    return 0


if __name__ == "__main__":
    sys.exit(main())
