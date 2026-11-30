#!/usr/bin/env python3
"""Sanity-check key memory layout boundaries from the linker map."""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path


SYMBOL_RE = re.compile(r"0x(?P<addr>[0-9a-fA-F]+)\s+(?P<name>\S+)")


CP_IDLE_STACK_BASE = 0x6021A400


def _parse_int(value: str) -> int:
    return int(value, 0)


def _find_symbol(lines: list[str], symbol: str) -> int:
    for line in lines:
        match = SYMBOL_RE.search(line)
        if match and match.group("name") == symbol:
            return int(match.group("addr"), 16)
    raise RuntimeError(f"symbol '{symbol}' not found in map")


def _fmt(value: int) -> str:
    return f"0x{value:08X}"


def main() -> int:
    parser = argparse.ArgumentParser(description="Check linker memory layout guardrails.")
    parser.add_argument("--map", required=True, dest="map_path", help="GNU ld .map path")
    parser.add_argument("--bss-limit", required=True, type=_parse_int, help="Highest allowed _ebss / __bss_end__ address")
    parser.add_argument(
        "--dma-limit",
        required=True,
        type=_parse_int,
        help="Highest allowed static __dma_uncached_end__ address",
    )
    args = parser.parse_args()

    lines = Path(args.map_path).read_text(encoding="utf-8", errors="replace").splitlines()
    bss_end = _find_symbol(lines, "__bss_end__")
    dma_end = _find_symbol(lines, "__dma_uncached_end__")
    vring_end = _find_symbol(lines, "__virtio_vring_end__")
    adma_start = _find_symbol(lines, "__sdio_adma_start__")

    errors: list[str] = []
    if bss_end > args.bss_limit:
        errors.append(f"__bss_end__={_fmt(bss_end)} exceeds DDR/DMA boundary {_fmt(args.bss_limit)}")
    if dma_end > args.dma_limit:
        errors.append(f"__dma_uncached_end__={_fmt(dma_end)} exceeds fixed uncached boundary {_fmt(args.dma_limit)}")
    if vring_end > adma_start:
        errors.append(
            f"virtio vring end {_fmt(vring_end)} exceeds SDIO ADMA base {_fmt(adma_start)}"
        )
    adma0 = _find_symbol(lines, "__sdio0_adma_start__")
    adma1 = _find_symbol(lines, "__sdio1_adma_start__")
    adma_end = _find_symbol(lines, "__sdio_adma_end__")
    usb_start = _find_symbol(lines, "__usb_rndis_aggr_start__")
    usb_end = _find_symbol(lines, "__usb_rndis_aggr_end__")
    desc_start = _find_symbol(lines, "__usb_sg_desc_start__")
    desc_end = _find_symbol(lines, "__usb_sg_desc_end__")
    usb_limit = _find_symbol(lines, "__usb_rndis_aggr_limit__")
    trace_start = _find_symbol(lines, "__trace_shared_start__")
    cp_idle_stack = _find_symbol(lines, "__cp_idle_stack_base__")
    if cp_idle_stack != CP_IDLE_STACK_BASE or max(vring_end, adma_end, usb_end, desc_end, usb_limit) > CP_IDLE_STACK_BASE:
        errors.append(f"AP virtio/SDIO/USB allocation exceeds CP idle stack boundary {_fmt(CP_IDLE_STACK_BASE)}")
    if not (adma_start == adma0 < adma1 < adma_end <= usb_start <= usb_end <= desc_start <= desc_end <= usb_limit <= trace_start):
        errors.append("TOPRAM rings/ADMA/USB/trace ownership boundaries overlap or are out of order")
    if min(adma1 - adma0, adma_end - adma1) < 136 * 8:
        errors.append("SDIO ADMA reservation cannot hold 136 packed 32-bit descriptors per controller")

    if errors:
        for error in errors:
            print(f"[mem-layout] ERROR: {error}", file=sys.stderr)
        return 1

    print(
        "[mem-layout] OK: "
        f"bss_end={_fmt(bss_end)} (< {_fmt(args.bss_limit)}), "
        f"dma_uncached_end={_fmt(dma_end)} (< {_fmt(args.dma_limit)}), "
        f"vring_end={_fmt(vring_end)} (<= SDIO ADMA {_fmt(adma_start)}), "
        f"usb_end={_fmt(desc_end)} (<= CP idle stack {_fmt(cp_idle_stack)}; free={cp_idle_stack - desc_end} B)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
