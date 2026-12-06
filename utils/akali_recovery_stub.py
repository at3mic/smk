#!/usr/bin/env python3
"""Build an application image that returns the board to the stock ISP bootloader.

The stock bootloader jumps to the reset target named by the image's 0x0000
vector after it enables the firmware. This image points that vector at a
10-byte stub which performs the same ISP entry sequence the stock application
uses at 0xC552:

    C2 AF        CLR IE.7
    75 F0 A5     MOV B,#0xA5
    74 5A        MOV A,#0x5A
    02 FF 00     LJMP 0xFF00

Flashing this leaves the board enumerating as the stock bootloader
(0603:1020), where sinowisp can write the real firmware. The rest of the image
is zero-filled, matching sinowisp's own padding, so the read-back verification
passes.

Usage: akali_recovery_stub.py [OUTPUT.bin]
"""

import sys
from pathlib import Path

FIRMWARE_SIZE = 61440  # SH68F90 application region, below the 4 KiB bootloader
STUB_ADDR = 0x0100

RESET_VECTOR = bytes((0x02, STUB_ADDR >> 8, STUB_ADDR & 0xFF))
STUB = bytes.fromhex("c2 af 75 f0 a5 74 5a 02 ff 00")


def build_image() -> bytearray:
    image = bytearray(FIRMWARE_SIZE)
    image[0:3] = RESET_VECTOR
    image[STUB_ADDR : STUB_ADDR + len(STUB)] = STUB
    return image


def main() -> None:
    out = Path(sys.argv[1] if len(sys.argv) > 1 else "akali_recovery_stub.bin")
    image = build_image()
    out.write_bytes(image)
    print(f"wrote {out} ({len(image)} bytes)")
    print(f"reset vector -> 0x{STUB_ADDR:04x}, stub: {STUB.hex(' ')}")


if __name__ == "__main__":
    main()
