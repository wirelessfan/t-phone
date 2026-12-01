"""Build the AP and Recovery, then assemble the selected module image."""
import hashlib
import argparse
import os
from pathlib import Path
import json
import re
import shutil
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
from zipfile import ZipFile

ROOT = Path(os.path.abspath(__file__)).parents[1]


def check_boot_image(readelf, elf, raw, image):
    base = 0x51708000
    symbols = subprocess.check_output([readelf, "-sW", elf], text=True)
    entries = re.findall(r"^\s*\d+:\s+(\w+)\s+\d+\s+\w+\s+\w+\s+DEFAULT\s+\d+\s+(\S+)$",
                         symbols, re.M)
    addresses = {name: int(addr, 16) for addr, name in entries}
    if (struct.unpack_from("<I", elf.read_bytes(), 24)[0] != base or
            addresses["reset"] != base or addresses["_start"] != base + 32):
        raise ValueError(f"{elf.name}: invalid CA7 reset entry")

    data = image.read_bytes()
    payload = raw.read_bytes()
    size = (len(payload) + 15) & ~15
    header = struct.pack("<8I", size, size ^ 0xffffffff, 0, 0, 0, 0, 0, 0)
    if size < 32 or len(data) != 32 + size or data[:32] != header:
        raise ValueError(f"{image.name}: invalid CM3 boot header")
    if data[32:] != payload.ljust(size, b"\x00"):
        raise ValueError(f"{image.name}: boot payload differs from {raw.name}")
    handlers = ("_start", "Undefined_Handler", "SWI_Handler", "Prefetch_Handler",
                "Abort_Handler", None, "IRQ_Handler", "FIQ_Handler")
    for index, (word, handler) in enumerate(zip(struct.unpack_from("<8I", data, 32), handlers)):
        if handler is None:
            valid = word == 0
        else:
            offset = addresses[handler] - (base + 4 * index + 8)
            valid = offset % 4 == 0 and word == (0xea000000 | ((offset // 4) & 0xffffff))
        if not valid:
            raise ValueError(f"{image.name}: invalid ARM vector {index} ({handler})")

    # Only the baseline startup, FreeRTOS port and linker veneers may use ARM.
    link_map = elf.with_suffix(".map").read_text(errors="replace")
    ranges = []
    for start, length in re.findall(
            r"^\s*(?:\.\S+\s+)?(0x\w+)\s+(0x\w+)\s+"
            r"(?:\S*[/\\](?:cstartup|portASM)(?:\.s)?\.(?:o|obj)|linker stubs)$", link_map, re.M):
        ranges.append(range(int(start, 16), int(start, 16) + int(length, 16)))
    for addr, name in entries:
        if name.split(".")[0] == "$a" and not any(int(addr, 16) in region for region in ranges):
            raise ValueError(f"{elf.name}: unexpected ARM code at {addr}")
    if not all(addresses[name] & 1 for name in ("SystemInit", "main")):
        raise ValueError(f"{elf.name}: expected Thumb C entry points")


def clean_build(product=None, model=None, variant=None):
    build = ROOT.resolve() / "build"
    if build.resolve() != build:
        raise ValueError(f"Refusing to clean a redirected build directory: {build}")
    if not build.exists():
        return
    if product is None:
        targets = [build]
    elif variant is not None:
        targets = [build / variant] if (build / variant).is_dir() else []
    else:
        targets = []
        for entry in build.iterdir():
            name, _, suffix = entry.name.partition("-")
            entry_model = "t4modv4" if suffix.partition("-")[0] == "t4modv4" else "t4modv2"
            if name == product and entry_model == model and entry.is_dir():
                targets.append(entry)
    for path in targets:
        if path.resolve() != path or (path != build and path.parent != build):
            raise ValueError(f"Refusing to clean outside the selected build path: {path}")
        shutil.rmtree(path)
        print(f"Cleaned: {path}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("action", nargs="?", type=str.lower, choices=("clean",))
    parser.add_argument("-p", "--product")
    parser.add_argument("-m", "--model", type=str.lower, choices=("t4modv2", "t4modv4"))
    parser.add_argument("-D", dest="options", action="append", default=[])
    args = parser.parse_args()
    if args.action == "clean" and args.product is None and args.model is None and not args.options:
        clean_build()
        return
    if args.product is None:
        args.product = "evbv1p3_mod"
    if args.model is None:
        args.model = "t4modv2"
    if not re.fullmatch(r"[A-Za-z0-9_]+", args.product):
        parser.error("invalid product name")
    project = ROOT / "Projects/t4mod"
    if not (project / args.product / "product.cmake").is_file():
        parser.error("unknown module product")
    # Use the AP project's public boolean options as the command-line allowlist.
    supported = set(re.findall(r"^option\(([A-Z][A-Z0-9_]*)\s",
                               (project / "CMakeLists.txt").read_text(encoding="utf-8"), re.M))
    switches = {}
    for flag in args.options:
        match = re.fullmatch(r"([A-Z][A-Z0-9_]*)=(ON|OFF)", flag.upper())
        if not match or match[1] not in supported:
            parser.error("expected -D<option>=ON or OFF; options: " + ", ".join(sorted(supported)))
        switches[match[1]] = match[2]
    variant = args.product
    if args.model != "t4modv2":
        variant += "-" + args.model
    if switches:
        suffix = "-".join(re.sub(r"^U560_ENABLE_", "", k).lower() + v.lower()
                          for k, v in sorted(switches.items()))
        if len(suffix) > 32:
            suffix = "cfg-" + hashlib.sha256(suffix.encode("ascii")).hexdigest()[:12]
        variant += "-" + suffix
    if args.action == "clean":
        clean_build(args.product, args.model, variant if switches else None)
        return
    if not str(ROOT).isascii() or " " in str(ROOT):
        sys.exit(build_through_junction())
    out = ROOT / "build" / variant
    manifest = json.loads((project / args.product / "image.json").read_text())
    # Existing single-model product manifests describe t4modv2.
    models = manifest.get("models", {"t4modv2": manifest})
    if args.model not in models:
        parser.error(f"{args.product} has no CP bundle for {args.model}")
    config = models[args.model]
    base = ROOT / "cpbin" / config["cp_bundle"]
    if hashlib.sha256(base.read_bytes()).hexdigest() != config["sha256"]:
        raise ValueError("CP bundle hash does not match the product manifest")
    gcc = ROOT / "tools/gnu_gcc/arm_gcc/mingw/bin"
    env = dict(os.environ, PATH=str(gcc) + os.pathsep + os.environ["PATH"])
    make = gcc / "mingw32-make.exe"
    subprocess.run([make, "-j8", f"PRODUCT={args.product}", f"BUILD_DIR=../build/{variant}/recovery"],
                   cwd=ROOT / "recovery", env=env, check=True)
    digest = hashlib.sha256((out / "recovery/updater_image.bin").read_bytes()).digest()
    generated = out / "application/generated/mod_updater_sha256.h"
    generated.parent.mkdir(parents=True, exist_ok=True)
    content = "static const unsigned char ucTrustedUpdaterHash[32] = {" + ", ".join(map(str, digest)) + "};\n"
    if not generated.exists() or generated.read_text() != content:
        generated.write_text(content)
    subprocess.run(["cmake", "-S", project, "-B", out / "application", "-G", "MinGW Makefiles",
                    f"-DCMAKE_MAKE_PROGRAM={make.as_posix()}", "-DCMAKE_BUILD_TYPE=Debug",
                    f"-DCMAKE_TOOLCHAIN_FILE={(ROOT / 'CMake/cortex_a7.cmake').as_posix()}",
                    "-UU560_*", "-UCONFIG_ETH_POLLING_EN",
                    f"-DPRODUCT={args.product}", f"-DT4MOD_MODEL={args.model}",
                    *[f"-D{key}={value}" for key, value in switches.items()]],
                   env=env, check=True)
    subprocess.run(["cmake", "--build", out / "application", "--parallel", "8"], env=env, check=True)
    readelf = gcc / "arm-none-eabi-readelf.exe"
    app = out / "application"
    recovery = out / "recovery"
    check_boot_image(readelf, app / "u560_p1.elf", app / "rtos.bin", app / "ap_kernel.bin")
    check_boot_image(readelf, recovery / "updater.elf", recovery / "updater.bin", recovery / "updater_image.bin")
    image = out / "image"
    image.mkdir(exist_ok=True)
    generated_files = {"ap_kernel.bin": out / "application/ap_kernel.bin",
                       "apversion.txt": out / "application/generated/apversion.txt",
                       "updater.bin": out / "recovery/updater_image.bin"}
    generated_files["ota_public.pem"] = project / args.product / "ota_public.pem"
    files = {"module_target.txt": (args.product + "/" + config["layout"] + "\n").encode("ascii")}
    with ZipFile(base) as archive:
        for name in manifest["files"]:
            candidates = [item for item in archive.namelist() if Path(item).name == name]
            if len(candidates) != 1 or Path(name).name != name:
                raise ValueError(f"Invalid CP bundle entry: {name}")
            files[name] = archive.read(candidates[0])
    for name, path in generated_files.items():
        files[name] = path.read_bytes()
    xml = ET.fromstring(files["download_apusb.xml"])
    for steps in xml.iter("Steps"):
        for step in steps.findall("Step"):
            if step.findtext("File") == "ap_rootfs.bin":
                steps.remove(step)
            elif step.findtext("File") not in files:
                raise ValueError(f"Missing download file: {step.findtext('File')}")
    files["download_apusb.xml"] = ET.tostring(xml, encoding="utf-8", xml_declaration=True)
    marker = image / "SHA256SUMS"
    extra = {p.name for p in image.iterdir()} - files.keys() - {marker.name}
    if extra:
        raise RuntimeError(f"Unexpected files in image directory: {sorted(extra)}")
    marker.unlink(missing_ok=True)
    for name, data in files.items():
        dest = image / name
        temp = out / (name + ".tmp")
        temp.write_bytes(data)
        temp.replace(dest)
    marker.write_text("".join(f"{hashlib.sha256(files[name]).hexdigest()}  {name}\n"
                              for name in sorted(files)), encoding="ascii")
    print(f"Module image: {image}")


def build_through_junction():
    import tempfile
    from concurrent.futures import ThreadPoolExecutor

    # The bundled GNU Make and ARM GCC require an ASCII source path.
    key = hashlib.sha256(os.fsencode(ROOT)).hexdigest()[:16]
    link = Path(tempfile.gettempdir()) / ("u560-mod-" + key)
    if not str(link).isascii() or " " in str(link):
        sys.exit("Set TEMP to a short ASCII directory for ARM GCC.")
    if not link.exists():
        subprocess.run(["cmd", "/d", "/c", "mklink", "/J", str(link), str(ROOT)],
                       stdout=subprocess.DEVNULL, check=True)
    if not link.samefile(ROOT):
        sys.exit("Temporary build junction points to another directory.")

    # Show SDK-relative paths without changing the toolchain's paths or cache.
    prefix = re.compile(re.escape(str(link).encode("ascii")).replace(rb"\\", rb"[\\/]") +
                        rb"(?=[\\/]|$)", re.IGNORECASE)

    def forward(source, destination):
        for line in source:
            destination.buffer.write(prefix.sub(b".", line))
            destination.buffer.flush()

    command = [sys.executable, "-u", link / "tools/build_mod.py", *sys.argv[1:]]
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as process:
        with ThreadPoolExecutor(max_workers=1) as pool:
            errors = pool.submit(forward, process.stderr, sys.stderr)
            forward(process.stdout, sys.stdout)
            errors.result()
        return process.wait()


if __name__ == "__main__":
    main()
