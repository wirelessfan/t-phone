#!/usr/bin/env python3
"""Pack a raw RTOS binary into the CM3 boot header format."""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path
from typing import Sequence


BOOT_BIN_HEADER_BASE_SIZE = 16
BOOT_BIN_HEADER_ALLOWED_SIZES = (16, 32)
BOOT_BIN_HEADER_FORMAT = "<IIII"


def parse_int(value: str) -> int:
    return int(value, 0)


def align_up(value: int, alignment: int) -> int:
    if alignment <= 0:
        raise ValueError("alignment must be positive")
    return (value + alignment - 1) & ~(alignment - 1)


def parse_args(argv: Sequence[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Pack a raw RTOS binary into BOOT_BIN_HEADER + aligned payload."
    )
    parser.add_argument("--input", required=True, help="Input raw binary, e.g. rtos.bin")
    parser.add_argument("--output", required=True, help="Output boot image, e.g. ap_kernel.bin")
    parser.add_argument(
        "--header-size",
        default="16",
        help="Boot header size in bytes. Supported values: 16, 32",
    )
    parser.add_argument(
        "--align",
        default="16",
        help="Payload alignment in bytes before the header is prepended",
    )
    parser.add_argument(
        "--max-size",
        default="0",
        help="Optional maximum allowed output size in bytes, 0 disables the check",
    )
    return parser.parse_args(argv)


def build_image(payload: bytes, alignment: int, header_size: int) -> tuple[bytes, int]:
    if header_size not in BOOT_BIN_HEADER_ALLOWED_SIZES:
        raise ValueError(
            "header-size must be one of: "
            + ", ".join(str(size) for size in BOOT_BIN_HEADER_ALLOWED_SIZES)
        )

    aligned_len = align_up(len(payload), alignment)
    padded_payload = payload.ljust(aligned_len, b"\x00")
    header = struct.pack(
        BOOT_BIN_HEADER_FORMAT,
        aligned_len,
        aligned_len ^ 0xFFFFFFFF,
        0,
        0,
    )
    if header_size > BOOT_BIN_HEADER_BASE_SIZE:
        header += b"\x00" * (header_size - BOOT_BIN_HEADER_BASE_SIZE)
    return header + padded_payload, aligned_len


def main(argv: Sequence[str]) -> int:
    args = parse_args(argv)

    input_path = Path(args.input)
    output_path = Path(args.output)
    header_size = parse_int(args.header_size)
    alignment = parse_int(args.align)
    max_size = parse_int(args.max_size)

    if not input_path.is_file():
        print(f"pack_boot_header.py: input not found: {input_path}", file=sys.stderr)
        return 1

    payload = input_path.read_bytes()
    if not payload:
        print(f"pack_boot_header.py: input is empty: {input_path}", file=sys.stderr)
        return 1

    try:
        image, aligned_len = build_image(payload, alignment, header_size)
    except ValueError as exc:
        print(f"pack_boot_header.py: {exc}", file=sys.stderr)
        return 1

    if max_size and len(image) > max_size:
        print(
            "pack_boot_header.py: output exceeds limit: "
            f"{len(image)} > {max_size} bytes",
            file=sys.stderr,
        )
        return 1

    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(image)

    print(
        "pack_boot_header.py: generated",
        output_path,
        (
            f"(header={header_size} bytes, payload={len(payload)} bytes, "
            f"aligned_payload={aligned_len} bytes, total={len(image)} bytes)"
        ),
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
