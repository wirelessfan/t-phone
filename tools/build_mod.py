"""Build the AP and Recovery, then assemble the selected module image."""
import hashlib
import argparse
import os
from pathlib import Path
import json
import re
import subprocess
import xml.etree.ElementTree as ET
from zipfile import ZipFile

ROOT = Path(os.path.abspath(__file__)).parents[1]


def check_thumb_image(readelf, elf):
    symbols = subprocess.check_output([readelf, "-sW", elf], text=True)
    vectors = re.search(r"^\s*\d+:\s+(\w+)\s+32 FUNC\s+GLOBAL\s+DEFAULT\s+(\d+) reset$", symbols, re.M)
    if not vectors:
        raise ValueError(f"{elf.name}: missing 32-byte reset vector table")
    base = int(vectors[1], 16)
    mappings = re.findall(r"^\s*\d+:\s+(\w+)\s+0 NOTYPE\s+LOCAL\s+DEFAULT\s+(\d+) \$([atd])(?:\.\S+)?$", symbols, re.M)
    markers = {(section, int(addr, 16), kind) for addr, section, kind in mappings}
    arm = {(section, addr) for section, addr, kind in markers if kind == "a"}
    # The reserved vector is data; the literal pool ends the second ARM block.
    if (arm != {(vectors[2], base), (vectors[2], base + 24)} or
            (vectors[2], base + 20, "d") not in markers or
            (vectors[2], base + 32, "d") not in markers or
            not any(kind == "t" for _, _, kind in markers)):
        raise ValueError(f"{elf.name}: unexpected instruction set layout; ARM blocks: {sorted(arm)}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("-p", "--product", default="evbv1p3_mod")
    parser.add_argument("-m", "--model", type=str.lower, choices=("t4modv2", "t4modv4"), default="t4modv2")
    parser.add_argument("-D", dest="options", action="append", default=[])
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_]+", args.product):
        parser.error("invalid product name")
    project = ROOT / "Projects/t4mod"
    if not (project / args.product / "product.cmake").is_file():
        parser.error("unknown module product")
    switches = {}
    for flag in args.options:
        match = re.fullmatch(r"U560_ENABLE_(SDIO|ETHERNET|LCD)=(ON|OFF)", flag.upper())
        if not match:
            parser.error("expected -DU560_ENABLE_{SDIO,ETHERNET,LCD}=ON or OFF")
        switches[match[1]] = match[2]
    variant = args.product
    if args.model != "t4modv2":
        variant += "-" + args.model
    if switches:
        variant += "-" + "-".join(k.lower() + v.lower() for k, v in sorted(switches.items()))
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
                    *[f"-DU560_ENABLE_{key}={value}" for key, value in switches.items()]],
                   env=env, check=True)
    subprocess.run(["cmake", "--build", out / "application", "--parallel", "8"], env=env, check=True)
    for elf in (out / "application/u560_p1.elf", out / "recovery/updater.elf"):
        check_thumb_image(gcc / "arm-none-eabi-readelf.exe", elf)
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


if __name__ == "__main__":
    if str(ROOT).isascii() and " " not in str(ROOT):
        main()
    else:
        # The bundled GNU Make and ARM GCC require an ASCII source path.
        import sys
        import tempfile
        key = hashlib.sha256(os.fsencode(ROOT)).hexdigest()[:16]
        link = Path(tempfile.gettempdir()) / ("u560-mod-" + key)
        if not str(link).isascii() or " " in str(link):
            sys.exit("Set TEMP to a short ASCII directory for ARM GCC.")
        if not link.exists():
            subprocess.run(["cmd", "/d", "/c", "mklink", "/J", str(link), str(ROOT)], check=True)
        if not link.samefile(ROOT):
            sys.exit("Temporary build junction points to another directory.")
        sys.exit(subprocess.run([sys.executable, link / "tools/build_mod.py", *sys.argv[1:]]).returncode)
