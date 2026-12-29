"""Build an unsigned STM32N6 v2.3 boot image for the Nucleo echo sample."""

import argparse
import struct
from pathlib import Path


def boot_image(binary: bytes) -> bytes:
    # STM32N657X0HXQ_AXISRAM2_fsbl.ld places the vectors 1 KiB into SRAM.
    vectors = 0x34180400
    if not 8 <= len(binary) <= 255 * 1024:
        raise ValueError("Unexpected N6 image size")
    stack, entry = struct.unpack_from("<II", binary)
    if stack != 0x34200000 or not entry & 1 or not vectors <= entry < vectors + len(binary):
        raise ValueError("Unexpected N6 stack or reset vector")

    # UM3234, tables 36 and 40. The gap after the 576-byte header is part
    # of the payload, so it counts towards both image length and checksum.
    header = bytearray(0x240)
    payload = bytes(0x400 - len(header)) + binary
    payload += bytes(-len(payload) % 16)
    extension_size = len(header) - 0xA0
    header[:4] = b"STM2"
    struct.pack_into("<4I", header, 0x64, sum(payload), 0x00020300, len(payload), entry)
    struct.pack_into("<I", header, 0x78, 0xFFFFFFFF)  # Boot ROM default load address
    struct.pack_into("<3I", header, 0x84, 0x80000000, extension_size, 0x10)  # FSBL
    struct.pack_into("<4sI", header, 0xA0, b"ST\xff\xff", extension_size)
    return bytes(header) + payload


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.binary.resolve() == args.output.resolve():
        parser.error("Specify a separate output file")
    args.output.write_bytes(boot_image(args.binary.read_bytes()))
