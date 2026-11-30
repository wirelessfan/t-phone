#!/usr/bin/env python3
"""
Generate multi-level CSV memory usage from a GNU ld map file.

Level 1: memory region usage
Level 2: output section usage (grouped by region)
Level 3: input section/object contribution (grouped by output section)
Level 4: symbol contribution (grouped by input section)
Level 5: cache-class summary (cached / uncached)
Level 6: logical segment summary (code / rodata / .data / .bss)
Level 7: DMA logical layout summary (reserved/runtime windows in DDR_DMA)
Level 8: effective region accounting summary (logical occupied/headroom)

Every row includes a hierarchy path and accounting metadata.  In particular,
DMA aliases and nested subranges are intentionally not peers in the report:
``logical.virtio_shm`` aliases ``logical.shared``, while ``netbuf_main`` and
``virtio_shm_slack`` partition the virtio shared-memory window.
"""

import argparse
import csv
import io
import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple


MEMCFG_RE = re.compile(
    r"^(?P<name>\S+)\s+0x(?P<origin>[0-9a-fA-F]+)\s+0x(?P<length>[0-9a-fA-F]+)\s*(?P<attrs>\S*)$"
)
SECTION_RE = re.compile(
    r"^(?P<name>\.[^\s]+)\s+0x(?P<addr>[0-9a-fA-F]+)\s+0x(?P<size>[0-9a-fA-F]+)\b"
)
INPUT_SECTION_RE = re.compile(
    r"^\s+(?P<name>\.[^\s]+)\s+0x(?P<addr>[0-9a-fA-F]+)\s+0x(?P<size>[0-9a-fA-F]+)\s+(?P<object>\S.*)$"
)
INPUT_SECTION_NAME_ONLY_RE = re.compile(r"^\s+(?P<name>\.[^\s]+)\s*$")
INPUT_SECTION_DATA_RE = re.compile(
    r"^\s+0x(?P<addr>[0-9a-fA-F]+)\s+0x(?P<size>[0-9a-fA-F]+)\s+(?P<object>\S.*)$"
)
SYMBOL_RE = re.compile(
    r"^\s+0x(?P<addr>[0-9a-fA-F]+)\s+(?P<name>\S.*)$"
)
DEFINE_RE = re.compile(r"^#define\s+(?P<name>\w+)\s+(?P<expr>.+?)\s*$")


def _is_uncached_region(region_name: str) -> bool:
    return region_name.endswith("_NC") or region_name in {
        "DDR_DMA",
        "DDR_DMA_FIXED",
        "DDR_DMA_RUNTIME",
        "DDR_DMA_AP_CRASH",
        "DDR_SHARED_SLACK",
        "DDR_DMA_APDIAG_CP",
        "TOPRAM_TRACE",
        "TOPRAM_VIRTIO",
        "TOPRAM_USB_RNDIS_AGGR",
        "USB_NC",
    }


def _cache_class_for_region(region_name: str) -> str:
    return "uncached" if _is_uncached_region(region_name) else "cached"


def _logical_segment_for_input(section_name: str, input_name: str) -> Optional[str]:
    if section_name != ".text":
        return None
    if input_name.startswith(".rodata"):
        return "rodata"
    if input_name.startswith(".text") or input_name.startswith(".glue_") or input_name in {".init", ".fini"}:
        return "code"
    return None


def _strip_c_numeric_suffixes(expr: str) -> str:
    return re.sub(r"(?<=\d)[uUlL]+", "", expr)


def _safe_eval_int(expr: str, values: Dict[str, int]) -> int:
    normalized = _strip_c_numeric_suffixes(expr)
    for name, value in values.items():
        normalized = re.sub(rf"\b{name}\b", str(value), normalized)
    if re.search(r"[^0-9a-fA-FxX\+\-\*/\(\)\s]", normalized):
        raise ValueError(f"unsupported expression: {expr}")
    return int(eval(normalized, {"__builtins__": {}}, {}))


def _parse_dma_layout(script_path: str) -> Dict[str, int]:
    repo_root = Path(script_path).resolve().parents[2]
    header_path = repo_root / "Projects" / "t4mod" / "common" / "main_entry" / "u560_addr.h"
    lines = header_path.read_text(encoding="utf-8", errors="replace").splitlines()
    wanted = [
        "U560_KIB",
        "U560_MIB",
        "U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE",
        "U560_VIRTIO_NETBUF_MAIN_COUNT",
        "U560_VIRTIO_NETBUF_MAIN_SIZE",
        "U560_VIRTIO_SHM_LEGACY_SIZE",
        "U560_DRAM_DMA_FIXED_SIZE",
        "U560_APDIAG_CP_SHAREMEM_SIZE",
        "U560_CA7_WAKE_STACK_SIZE",
        "U560_CA7_RET_CTX_SIZE",
        "U560_CA7_RET_CTX_GUARD_SIZE",
        "U560_CA7_RET_CTX_OFFSET",
    ]
    exprs: Dict[str, str] = {}
    for line in lines:
        match = DEFINE_RE.match(line.strip())
        if match and match.group("name") in wanted:
            exprs[match.group("name")] = match.group("expr")

    values: Dict[str, int] = {}
    for name in wanted:
        expr = exprs.get(name)
        if expr is None:
            continue
        values[name] = _safe_eval_int(expr, values)

    required = {
        "U560_DRAM_DMA_FIXED_SIZE",
        "U560_VIRTIO_SHM_LEGACY_SIZE",
        "U560_APDIAG_CP_SHAREMEM_SIZE",
        "U560_CA7_RET_CTX_OFFSET",
        "U560_VIRTIO_NETBUF_MAIN_SIZE",
        "U560_CA7_WAKE_STACK_SIZE",
    }
    missing = [name for name in required if name not in values]
    if missing:
        raise RuntimeError(f"dma layout parse error: missing {', '.join(missing)} from {header_path}")

    return values


def _merge_ranges(ranges: List[Tuple[int, int]]) -> List[Tuple[int, int]]:
    normalized = sorted((start, end) for start, end in ranges if end > start)
    if not normalized:
        return []

    merged: List[Tuple[int, int]] = [normalized[0]]
    for start, end in normalized[1:]:
        last_start, last_end = merged[-1]
        if start <= last_end:
            merged[-1] = (last_start, max(last_end, end))
            continue
        merged.append((start, end))
    return merged


def _find_line(lines: List[str], needle: str) -> int:
    for i, line in enumerate(lines):
        if line.strip() == needle:
            return i
    return -1


def _parse_regions(lines: List[str]) -> List[Dict[str, object]]:
    memcfg_idx = _find_line(lines, "Memory Configuration")
    if memcfg_idx < 0:
        raise RuntimeError("map parse error: 'Memory Configuration' not found")

    regions: List[Dict[str, object]] = []
    started = False
    for line in lines[memcfg_idx + 1 :]:
        s = line.strip()
        if not s:
            if started:
                break
            continue
        if s.startswith("Name ") or s.startswith("Name\t"):
            started = True
            continue
        if not started:
            continue

        m = MEMCFG_RE.match(s)
        if not m:
            continue

        name = m.group("name")
        if name == "*default*":
            continue

        regions.append(
            {
                "name": name,
                "origin": int(m.group("origin"), 16),
                "length": int(m.group("length"), 16),
                "attrs": m.group("attrs"),
                "used": 0,
            }
        )

    if not regions:
        raise RuntimeError("map parse error: no memory regions parsed")

    return regions


def _region_for_range(
    regions: List[Dict[str, object]], start: int, size: int
) -> Optional[str]:
    end = start + size
    containing: List[str] = []

    for r in regions:
        r_start = int(r["origin"])
        r_end = r_start + int(r["length"])
        if size == 0:
            if r_start <= start < r_end:
                return str(r["name"])
            continue
        if (start >= r_start) and (end <= r_end):
            containing.append(str(r["name"]))

    if len(containing) == 1:
        return containing[0]
    if len(containing) > 1:
        return "MULTI"
    return None


def _normalize_object_name(name: str) -> str:
    return " ".join(name.strip().split())


def _should_skip_symbol(name: str) -> bool:
    if not name:
        return True
    if name.startswith("*fill*"):
        return True
    if name.startswith("="):
        return True
    if name.startswith("PROVIDE"):
        return True
    if name.startswith("ASSERT"):
        return True
    if name.startswith("LOAD "):
        return True
    return False


def _parse_map(
    lines: List[str], regions: List[Dict[str, object]]
) -> Dict[str, List[Dict[str, object]]]:
    map_idx = _find_line(lines, "Linker script and memory map")
    if map_idx < 0:
        raise RuntimeError("map parse error: 'Linker script and memory map' not found")

    sections: List[Dict[str, object]] = []
    inputs: List[Dict[str, object]] = []
    symbols: List[Dict[str, object]] = []

    current_section: Optional[Dict[str, object]] = None
    current_input: Optional[Dict[str, object]] = None
    pending_input_name: Optional[str] = None
    input_id = 0

    def start_input(input_name: str, addr: int, size: int, object_name: str) -> None:
        nonlocal current_input, input_id

        if size == 0:
            current_input = None
            return

        assert current_section is not None
        section_start = int(current_section["addr"])
        section_end = section_start + int(current_section["size"])
        input_end = addr + size
        if addr < section_start or input_end > section_end:
            current_input = None
            return

        region = current_section["region"]
        if region is None:
            region = _region_for_range(regions, addr, size)
        if region is None:
            current_input = None
            return

        current_input = {
            "id": input_id,
            "section": current_section["name"],
            "name": input_name,
            "addr": addr,
            "size": size,
            "region": region,
            "object": _normalize_object_name(object_name),
        }
        input_id += 1
        inputs.append(current_input)

    for raw_line in lines[map_idx + 1 :]:
        line = raw_line.rstrip("\r\n")

        m = SECTION_RE.match(line)
        if (m is not None) and (not line[:1].isspace()):
            name = m.group("name")
            addr = int(m.group("addr"), 16)
            size = int(m.group("size"), 16)
            region = _region_for_range(regions, addr, size)
            current_section = {
                "name": name,
                "addr": addr,
                "size": size,
                "region": region,
            }
            current_input = None
            pending_input_name = None
            sections.append(current_section)
            continue

        if current_section is None:
            continue

        m = INPUT_SECTION_RE.match(line)
        if m is not None:
            pending_input_name = None
            start_input(
                m.group("name"),
                int(m.group("addr"), 16),
                int(m.group("size"), 16),
                m.group("object"),
            )
            continue

        m = INPUT_SECTION_NAME_ONLY_RE.match(line)
        if m is not None:
            pending_input_name = m.group("name")
            current_input = None
            continue

        if pending_input_name is not None:
            m = INPUT_SECTION_DATA_RE.match(line)
            if m is not None:
                start_input(
                    pending_input_name,
                    int(m.group("addr"), 16),
                    int(m.group("size"), 16),
                    m.group("object"),
                )
                pending_input_name = None
                continue

            pending_input_name = None

        m = SYMBOL_RE.match(line)
        if m is None or current_input is None:
            continue

        addr = int(m.group("addr"), 16)
        name = " ".join(m.group("name").strip().split())
        input_start = int(current_input["addr"])
        input_end = input_start + int(current_input["size"])

        if (addr < input_start) or (addr >= input_end):
            continue
        if _should_skip_symbol(name):
            continue

        symbols.append(
            {
                "input_id": current_input["id"],
                "region": current_input["region"],
                "section": current_input["section"],
                "input_section": current_input["name"],
                "object": current_input["object"],
                "name": name,
                "addr": addr,
                "size": 0,
            }
        )

    for sec in sections:
        region_name = sec["region"]
        if region_name is None:
            continue
        for region in regions:
            if region["name"] == region_name:
                region["used"] = int(region["used"]) + int(sec["size"])
                break

    sections.sort(key=lambda s: (int(s["addr"]), str(s["name"])))
    inputs.sort(key=lambda s: (int(s["addr"]), str(s["name"]), str(s["object"])))

    symbols_by_input: Dict[int, List[Dict[str, object]]] = {}
    for sym in symbols:
        symbols_by_input.setdefault(int(sym["input_id"]), []).append(sym)

    for input_entry in inputs:
        sym_list = symbols_by_input.get(int(input_entry["id"]), [])
        if not sym_list:
            continue

        sym_list.sort(key=lambda s: (int(s["addr"]), str(s["name"])))
        input_start = int(input_entry["addr"])
        input_end = input_start + int(input_entry["size"])

        for idx, sym in enumerate(sym_list):
            sym_addr = int(sym["addr"])
            next_addr = input_end
            for nxt in sym_list[idx + 1 :]:
                if int(nxt["addr"]) > sym_addr:
                    next_addr = int(nxt["addr"])
                    break
            sym["size"] = max(0, next_addr - sym_addr)

    symbols.sort(key=lambda s: (int(s["addr"]), str(s["name"])))

    return {
        "sections": sections,
        "inputs": inputs,
        "symbols": symbols,
    }


def _build_csv(
    regions: List[Dict[str, object]],
    sections: List[Dict[str, object]],
    inputs: List[Dict[str, object]],
    symbols: List[Dict[str, object]],
    dma_layout: Dict[str, int],
) -> str:
    out = io.StringIO()
    fieldnames = [
        "level",
        "hierarchy",
        "node",
        "parent",
        "relation",
        "accounting",
        "depth",
        "region",
        "section",
        "input_section",
        "symbol",
        "object_file",
        "address_hex",
        "end_address_exclusive_hex",
        "size_hex",
        "size_bytes",
        "capacity_bytes",
        "usage_pct",
        "attributes",
        "note",
    ]
    writer = csv.DictWriter(out, fieldnames=fieldnames, lineterminator="\n")
    writer.writeheader()

    def write_row(
        level: str,
        hierarchy: str = "",
        node: str = "",
        parent: str = "",
        relation: str = "",
        accounting: str = "",
        depth: Optional[int] = None,
        region: str = "",
        section: str = "",
        input_section: str = "",
        symbol: str = "",
        object_file: str = "",
        address: Optional[int] = None,
        size: int = 0,
        capacity: int = 0,
        attributes: str = "",
        note: str = "",
    ) -> None:
        row = {name: "" for name in fieldnames}
        row.update(
            {
                "level": level,
                "hierarchy": hierarchy,
                "node": node,
                "parent": parent,
                "relation": relation,
                "accounting": accounting,
                "region": region,
                "section": section,
                "input_section": input_section,
                "symbol": symbol,
                "object_file": object_file,
                "size_hex": f"0x{size:x}",
                "size_bytes": str(size),
                "capacity_bytes": str(capacity),
                "usage_pct": f"{(float(size) * 100.0 / float(capacity)) if capacity else 0.0:.2f}",
                "attributes": attributes,
                "note": note,
            }
        )
        if depth is not None:
            row["depth"] = str(depth)
        if address is not None:
            row["address_hex"] = f"0x{address:08x}"
            row["end_address_exclusive_hex"] = f"0x{address + size:08x}"
        writer.writerow(row)

    region_caps: Dict[str, int] = {str(r["name"]): int(r["length"]) for r in regions}
    section_caps: Dict[str, int] = {
        f"{s['region']}::{s['name']}::{int(s['addr'])}": int(s["size"]) for s in sections if s["region"] is not None
    }
    input_caps: Dict[int, int] = {int(i["id"]): int(i["size"]) for i in inputs}
    cache_caps: Dict[str, int] = {"cached": 0, "uncached": 0}
    cache_used: Dict[str, int] = {"cached": 0, "uncached": 0}
    segment_caps: Dict[str, int] = {
        "code": 0,
        "rodata": 0,
        ".data": 0,
        ".bss": 0,
    }
    segment_used: Dict[str, int] = {
        "code": 0,
        "rodata": 0,
        ".data": 0,
        ".bss": 0,
    }

    def find_parent_section_capacity(input_entry: Dict[str, object]) -> int:
        for sec in sections:
            sec_start = int(sec["addr"])
            sec_end = sec_start + int(sec["size"])
            input_addr = int(input_entry["addr"])
            if (
                sec["region"] == input_entry["region"]
                and sec["name"] == input_entry["section"]
                and sec_start <= input_addr < sec_end
            ):
                return section_caps.get(f"{sec['region']}::{sec['name']}::{sec_start}", 0)
        return 0

    def section_total_size(section_name: str) -> int:
        return sum(int(sec["size"]) for sec in sections if str(sec["name"]) == section_name)

    def find_region(region_name: str) -> Optional[Dict[str, object]]:
        for region in regions:
            if str(region["name"]) == region_name:
                return region
        return None

    for region in regions:
        used = int(region["used"])
        cap = int(region["length"])
        cache_class = _cache_class_for_region(str(region["name"]))
        cache_caps[cache_class] += cap
        cache_used[cache_class] += used
        region_name = str(region["name"])
        write_row(
            "region",
            hierarchy=region_name,
            node=region_name,
            relation="root",
            accounting="exclusive",
            depth=0,
            region=region_name,
            address=int(region["origin"]),
            size=used,
            capacity=cap,
            attributes=str(region["attrs"]),
        )

    for cache_class in ("cached", "uncached"):
        used = cache_used[cache_class]
        cap = cache_caps[cache_class]
        write_row(
            "cache_class",
            hierarchy=f"cache_class/{cache_class}",
            node=cache_class,
            relation="summary",
            accounting="summary",
            depth=0,
            region=cache_class,
            size=used,
            capacity=cap,
        )

    fixed_region = find_region("DDR_DMA_FIXED")
    runtime_region = find_region("DDR_DMA_RUNTIME")
    crash_region = find_region("DDR_DMA_AP_CRASH")
    payload_region = find_region("DDR_PAYLOAD")
    if (fixed_region is None) and (find_region("DDR_DMA") is not None):
        fixed_region = find_region("DDR_DMA")

    dma_fixed_size = int(dma_layout["U560_DRAM_DMA_FIXED_SIZE"])
    # Profile-dependent sizes come from the linked image, not unpreprocessed
    # #define branches (which previously selected whichever appeared last).
    dma_shared_size = int(payload_region["length"]) if payload_region is not None else int(dma_layout["U560_VIRTIO_SHM_LEGACY_SIZE"])
    dma_cap = sum(int(r["length"]) for r in regions if str(r["name"]).startswith("DDR_DMA"))
    apdiag_cp_size = int(dma_layout["U560_APDIAG_CP_SHAREMEM_SIZE"])
    dma_origin = int(fixed_region["origin"]) if fixed_region is not None else 0
    dma_shared_base = dma_origin + dma_fixed_size
    apdiag_region = find_region("DDR_DMA_APDIAG_CP")
    apdiag_cp_base = int(apdiag_region["origin"]) if apdiag_region is not None else (dma_origin + dma_cap - apdiag_cp_size)
    dma_runtime_base = int(runtime_region["origin"]) if runtime_region is not None else (dma_shared_base + dma_shared_size)
    dma_runtime_size = int(runtime_region["length"]) if runtime_region is not None else max(0, dma_cap - dma_fixed_size - dma_shared_size - apdiag_cp_size)
    virtio_shm_size = dma_shared_size
    netbuf_main_size = int(dma_layout["U560_VIRTIO_NETBUF_MAIN_SIZE"])
    if payload_region is not None:
        # Pure-section layout: the payload window is its own cached region.
        netbuf_main_base = int(payload_region["origin"])
        shared_path = "DDR_PAYLOAD/logical.shared"
    else:
        # Legacy layout: shared window inside the NC DMA window.
        netbuf_main_base = dma_shared_base
        shared_path = "DDR_DMA/logical.shared"
    shared_root = shared_path.split("/")[0]
    virtio_shm_base = netbuf_main_base
    netbuf_main_end = netbuf_main_base + netbuf_main_size
    virtio_shm_slack = max(0, virtio_shm_size - netbuf_main_size)
    dma_root = "DDR_DMA"
    virtio_path = f"{shared_path}/logical.virtio_shm"
    layout_rows = [
        {
            "name": "logical.fixed",
            "addr": dma_origin,
            "size": dma_fixed_size,
            "attributes": "fixed",
            "parent": dma_root,
            "relation": "child",
            "accounting": "exclusive",
            "depth": 1,
            "note": "DDR_DMA fixed window",
        },
        {
            "name": "logical.shared",
            "addr": netbuf_main_base,
            "size": dma_shared_size,
            "attributes": "shared",
            "parent": shared_root,
            "relation": "child",
            "accounting": "container",
            "depth": 1,
            "note": "physical shared window; virtio_shm aliases this range",
        },
        {
            "name": "logical.runtime",
            "addr": dma_runtime_base,
            "size": dma_runtime_size,
            "attributes": "runtime",
            "parent": dma_root,
            "relation": "child",
            "accounting": "exclusive",
            "depth": 1,
            "note": "DDR_DMA runtime window",
        },
        {
            "name": "logical.apdiag_cp_shared",
            "addr": apdiag_cp_base,
            "size": apdiag_cp_size,
            "attributes": "shared",
            "parent": dma_root,
            "relation": "child",
            "accounting": "exclusive",
            "depth": 1,
            "note": "APDIAG/CP shared window",
        },
        {
            "name": "logical.virtio_shm",
            "addr": virtio_shm_base,
            "size": virtio_shm_size,
            "attributes": "shared",
            "parent": shared_path,
            "relation": "alias",
            "accounting": "alias",
            "depth": 2,
            "note": "same address range as logical.shared; do not add",
        },
        {
            "name": "logical.netbuf_main",
            "addr": netbuf_main_base,
            "size": netbuf_main_size,
            "attributes": "shared,cached,WBWA" if payload_region is not None else "shared,uncached,XN",
            "parent": virtio_path,
            "relation": "subrange",
            "accounting": "nested",
            "depth": 3,
            "note": "MAIN reservation; nested in virtio_shm; do not add (cached sections also contain executable app code)",
        },
        {
            "name": "logical.virtio_shm_slack",
            "addr": netbuf_main_end,
            "size": virtio_shm_slack,
            "attributes": "runtime",
            "parent": virtio_path,
            "relation": "remainder",
            "accounting": "remainder",
            "depth": 3,
            "note": "virtio_shm - netbuf_main; netbuf_main + slack = virtio_shm",
        },
    ]
    if crash_region is not None:
        layout_rows.append({
            "name": "logical.ap_crash_retained",
            "addr": crash_region["origin"],
            "size": crash_region["length"],
            "attributes": "retained,uncached,XN",
            "parent": dma_root,
            "relation": "child",
            "accounting": "exclusive",
            "depth": 1,
            "note": "AP crash report buffer",
        })
    logical_occupied = dma_fixed_size if payload_region is not None else (dma_fixed_size + dma_shared_size)
    logical_headroom = dma_runtime_size
    effective_rows = [
        {
            "name": "logical_occupied",
            "addr": dma_origin,
            "size": logical_occupied,
            "attributes": "fixed+shared",
            "note": "fixed + shared; do not add nested DMA layout rows",
        },
        {
            "name": "logical_headroom",
            "addr": dma_runtime_base,
            "size": logical_headroom,
            "attributes": "runtime_free",
            "note": "runtime free window",
        },
    ]
    if find_region("DDR_WORK") is not None:
        # Recovery uses the whole DDR_DMA as scratch, with no netbuf pool or
        # normal-image subpartitions. Its real regions/sections are sufficient.
        layout_rows = []
        effective_rows = []
    for row in effective_rows:
        name = str(row["name"])
        write_row(
            "region_effective",
            hierarchy=f"{dma_root}/effective/{name}",
            node=name,
            parent=f"{dma_root}/effective",
            relation="aggregate",
            accounting="summary",
            depth=2,
            region=dma_root,
            address=int(row["addr"]),
            size=int(row["size"]),
            capacity=dma_cap,
            attributes=str(row["attributes"]),
            note=str(row["note"]),
        )
    for row in layout_rows:
        name = str(row["name"])
        parent = str(row["parent"])
        hierarchy = f"{parent}/{name}"
        in_payload = payload_region is not None and parent.startswith("DDR_PAYLOAD")
        write_row(
            "dma_layout",
            hierarchy=hierarchy,
            node=name,
            parent=parent,
            relation=str(row["relation"]),
            accounting=str(row["accounting"]),
            depth=int(row["depth"]),
            region=shared_root if in_payload else dma_root,
            address=int(row["addr"]),
            size=int(row["size"]),
            capacity=dma_shared_size if in_payload else dma_cap,
            attributes=str(row["attributes"]),
            note=str(row["note"]),
        )

    for sec in sections:
        if sec["region"] is None or int(sec["size"]) == 0:
            continue
        cap = region_caps.get(str(sec["region"]), 0)
        region_name = str(sec["region"])
        section_name = str(sec["name"])
        section_path = f"{region_name}/{section_name}"
        write_row(
            "section",
            hierarchy=section_path,
            node=section_name,
            parent=region_name,
            relation="child",
            accounting="exclusive",
            depth=1,
            region=region_name,
            section=section_name,
            address=int(sec["addr"]),
            size=int(sec["size"]),
            capacity=cap,
        )

    segment_caps[".data"] = section_total_size(".data")
    segment_used[".data"] = segment_caps[".data"]
    segment_caps[".bss"] = section_total_size(".bss")
    segment_used[".bss"] = segment_caps[".bss"]

    for input_entry in inputs:
        logical_segment = _logical_segment_for_input(str(input_entry["section"]), str(input_entry["name"]))
        if logical_segment is not None:
            segment_used[logical_segment] += int(input_entry["size"])
        cap = find_parent_section_capacity(input_entry)
        region_name = str(input_entry["region"])
        section_name = str(input_entry["section"])
        input_name = str(input_entry["name"])
        section_path = f"{region_name}/{section_name}"
        input_path = f"{section_path}/{input_name}"
        write_row(
            "input_section",
            hierarchy=input_path,
            node=input_name,
            parent=section_path,
            relation="child",
            accounting="exclusive",
            depth=2,
            region=region_name,
            section=section_name,
            input_section=input_name,
            object_file=str(input_entry["object"]),
            address=int(input_entry["addr"]),
            size=int(input_entry["size"]),
            capacity=cap,
        )

    text_total = section_total_size(".text")
    segment_caps["code"] = text_total
    segment_caps["rodata"] = text_total

    for segment_name in ("code", "rodata", ".data", ".bss"):
        used = segment_used[segment_name]
        cap = segment_caps[segment_name]
        write_row(
            "segment_summary",
            hierarchy=f"segment_summary/{segment_name}",
            node=segment_name,
            relation="summary",
            accounting="summary",
            depth=0,
            size=used,
            capacity=cap,
        )

    for sym in symbols:
        cap = input_caps.get(int(sym["input_id"]), 0)
        region_name = str(sym["region"])
        section_name = str(sym["section"])
        input_name = str(sym["input_section"])
        symbol_name = str(sym["name"])
        section_path = f"{region_name}/{section_name}"
        input_path = f"{section_path}/{input_name}"
        write_row(
            "symbol",
            hierarchy=f"{input_path}/{symbol_name}",
            node=symbol_name,
            parent=input_path,
            relation="child",
            accounting="exclusive",
            depth=3,
            region=region_name,
            section=section_name,
            input_section=input_name,
            symbol=symbol_name,
            object_file=str(sym["object"]),
            address=int(sym["addr"]),
            size=int(sym["size"]),
            capacity=cap,
        )

    return out.getvalue()


def main() -> int:
    parser = argparse.ArgumentParser(description="Print memory region/section/symbol usage as CSV.")
    parser.add_argument("--map", required=True, dest="map_path", help="GNU ld .map path")
    parser.add_argument("--out", dest="out_path", default="", help="Optional CSV output path")
    args = parser.parse_args()

    with open(args.map_path, "r", encoding="utf-8", errors="replace") as f:
        lines = f.readlines()

    regions = _parse_regions(lines)
    parsed = _parse_map(lines, regions)
    dma_layout = _parse_dma_layout(__file__)
    csv_text = _build_csv(regions, parsed["sections"], parsed["inputs"], parsed["symbols"], dma_layout)

    # Only print to stdout when no output file is specified
    if not args.out_path:
        sys.stdout.write(csv_text)
        sys.stdout.flush()

    if args.out_path:
        try:
            with open(args.out_path, "w", encoding="utf-8", newline="") as f:
                f.write(csv_text)
        except PermissionError:
            fallback_path = str(Path(args.out_path).with_name(Path(args.out_path).stem + "_latest.csv"))
            with open(fallback_path, "w", encoding="utf-8", newline="") as f:
                f.write(csv_text)
            print(
                f"[mem-map] WARN: '{args.out_path}' is locked; wrote fallback CSV to '{fallback_path}'",
                file=sys.stderr,
            )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
