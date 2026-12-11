"""Build and verify the Windows MOD SDK. Packaging needs Pandoc and Playwright."""

import argparse
from datetime import date
from filecmp import cmp
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / "sdk"
GCC = Path("tools/gnu_gcc/arm_gcc/mingw")
MODELS = ("t4modv2", "t4modv4")
RELEASE_PATHS = ("CMake", "Platform", "Projects", "cpbin", "recovery",
                 "tools", "README.md", "build.bat", "apversion.txt")
RELEASE_DOCS = (
    "docs/BW_U560_Freertos_MOD_OTA技术方案.md",
    "docs/BW_U560_Freertos_MOD_开发板使用手册.md",
    "docs/BW_U560_Freertos_MOD_软件规格说明书.md",
)


def private_dirs():
    folders = []
    for line in (SDK / "private_lib_list.txt").read_text(encoding="utf-8-sig").splitlines():
        if not line.strip():
            continue
        path = Path(line.strip())
        if (not re.fullmatch(r"[\w./\\+-]+", line.strip(), re.ASCII) or path.is_absolute()
                or path.drive or ".." in path.parts or path == Path(".")
                or not (ROOT / path).is_dir()):
            raise ValueError(f"Invalid private directory: {line!r}")
        if any(path.is_relative_to(p) or p.is_relative_to(path) for p in folders):
            raise ValueError(f"Overlapping private directory: {path}")
        folders.append(path)
    return folders


def toolchain_file(path):
    # The AP and updater both use the Cortex-A7 Thumb hard-float C multilib.
    name = path.name
    parent = path.parent.as_posix()
    if parent == "bin":
        return name == "mingw32-make.exe" or name in {
            f"arm-none-eabi-{tool}.exe"
            for tool in ("ar", "as", "gcc", "ld", "nm", "objcopy", "ranlib", "readelf", "size")
        }
    if parent == "arm-none-eabi/bin":
        return name in ("as.exe", "ld.exe")
    if path.is_relative_to("arm-none-eabi/include"):
        return "c++" not in path.parts
    if parent == "arm-none-eabi/lib/thumb/v7-a+simd/hard":
        return name in ("libc_nano.a", "libg_nano.a", "libm.a", "libnosys.a",
                        "nano.specs", "nosys.specs")
    if parent == "arm-none-eabi/lib":
        return name in ("nano.specs", "nosys.specs")
    if path.is_relative_to("lib/gcc/arm-none-eabi"):
        return ("include" in path.parts or "include-fixed" in path.parts
                or name in ("cc1.exe", "collect2.exe", "liblto_plugin-0.dll", "lto-wrapper.exe")
                or (parent.endswith("/thumb/v7-a+simd/hard") and name == "libgcc.a"))
    return False


def copy_release(stage, folders):
    files = subprocess.check_output(
        ["git", "ls-files", "-z", "--error-unmatch", "--", *RELEASE_PATHS, *RELEASE_DOCS], cwd=ROOT)
    documents = []
    for entry in files.split(b"\0"):
        if not entry:
            continue
        path = Path(entry.decode("utf-8"))
        if path.suffix.lower() == ".c" and any(path.is_relative_to(p) for p in folders):
            continue
        if path.is_relative_to("docs"):
            documents.append(path)
            continue
        if path.is_relative_to(GCC) and not toolchain_file(path.relative_to(GCC)):
            continue
        dest = stage / path
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / path, dest)
    return documents


def convert_docs(documents, stage, work):
    from playwright.sync_api import sync_playwright

    css = """
        @page { size: A4; margin: 18mm 17mm; }
        body { margin: 0; color: #17242b; font: 10pt/1.55 "Microsoft YaHei", sans-serif; }
        h1, h2, h3, h4 { break-after: avoid; line-height: 1.3; }
        h1 { font-size: 20pt; } h2 { font-size: 15pt; } h3 { font-size: 12pt; }
        p { orphans: 2; widows: 2; } a { color: #15516f; }
        table { border-collapse: collapse; width: 100%; font-size: 9pt; }
        th, td { padding: 4px 6px; border: 1px solid #a5b6bc; overflow-wrap: anywhere; }
        th { background: #edf2f4; } tr, figure { break-inside: avoid; }
        figure { margin: 1em 0; } img { max-width: 100%; max-height: 155mm; object-fit: contain; }
        pre, code { font-family: Consolas, "Microsoft YaHei", monospace; overflow-wrap: anywhere; }
        pre { white-space: pre-wrap; } figcaption { color: #485b64; font-size: 9pt; }
    """
    with sync_playwright() as api:
        browser = api.chromium.launch(channel="msedge")
        page = browser.new_page()
        for path in documents:
            source = ROOT / path
            fragment = subprocess.check_output(
                ["pandoc", "--from=gfm", "--to=html5", "--wrap=none", source.name],
                cwd=source.parent, encoding="utf-8")
            html = work / "document.html"
            html.write_text(f'<!doctype html><html lang="zh-CN"><meta charset="utf-8">'
                            f'<base href="{source.parent.as_uri()}/"><style>{css}</style>'
                            f'<body>{fragment}</body></html>', encoding="utf-8")
            page.goto(html.as_uri())
            broken = page.locator("img").evaluate_all(
                "imgs => imgs.filter(i => !i.naturalWidth).map(i => i.getAttribute('src'))")
            if broken:
                raise ValueError(f"{path}: unreadable images: {broken}")
            dest = (stage / path).with_suffix(".pdf")
            dest.parent.mkdir(parents=True, exist_ok=True)
            page.pdf(path=str(dest), prefer_css_page_size=True, print_background=True)
        browser.close()


def build(root, product, model, options, output=None):
    args = [sys.executable, root / "tools/build_mod.py", "-p", product, "-m", model, *options]
    if output:
        args.extend(["--build-root", output.relative_to(root)])
    subprocess.run(args, cwd=root, check=True)
    # Each invocation has its own fresh output root or a distinct model prefix.
    base = output or root / "build"
    matches = [p.parent for p in base.glob("*/image")
               if ("-t4modv4" in p.parent.name) == (model == "t4modv4")]
    if len(matches) != 1:
        raise RuntimeError(f"Expected a single {model} image in {base}: {matches}")
    return matches[0]


def export_libraries(out, lib, model):
    archives = sorted((out / "application/sdk_private").glob("*.a"))
    archives.extend(sorted((out / "recovery").glob("librecovery_*.a")))
    for archive in archives:
        dest = lib / archive.name
        if model != MODELS[0] and dest.exists():
            dest = lib / model / archive.name
        dest.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run([ROOT / GCC / "bin/arm-none-eabi-objcopy.exe", "-D", "--strip-debug",
                        archive, dest], check=True)
        if dest.parent != lib:
            if cmp(dest, lib / archive.name, shallow=False):
                dest.unlink()
            elif archive.parent.name == "recovery":
                raise ValueError(f"Unexpected model-specific recovery library: {archive.name}")


def write_config(stage, lib, folders, out):
    (lib / "private_dirs.txt").write_text("".join(p.as_posix() + "\n" for p in folders),
                                          encoding="utf-8")
    app = out / "application"
    header = (app / "generated/ap_version_autogen.h").read_text(encoding="utf-8")
    lines = []
    for variable in ("AP_GIT_VERSION", "AP_BUILD_TIME"):
        macro = variable.replace("AP_", "AP_VERSION_", 1)
        value = re.search(rf'^#define {macro} "([^"]+)"$', header, re.M)[1]
        lines.append(f'set({variable} "{value}")')
    (stage / "CMake/sdk_version.cmake").write_text("\n".join(lines) + "\n", encoding="utf-8")

    project = (stage / "Projects/t4mod/CMakeLists.txt").read_text(encoding="utf-8")
    cache = (app / "CMakeCache.txt").read_text(encoding="utf-8")
    options = re.findall(r"^option\((\w+)\s", project, re.M)
    lines = ["# Configuration used to compile the distributed libraries."]
    for option in options:
        value = re.search(rf"^{option}:BOOL=(ON|OFF)$", cache, re.M)[1]
        lines.extend([f'if(DEFINED {option} AND NOT "${{{option}}}" STREQUAL "{value}")',
                      f'    message(FATAL_ERROR "SDK libraries were built with {option}={value}")',
                      "endif()", f'set({option} {value} CACHE BOOL "SDK build option")'])
    (lib / "config.cmake").write_text("\n".join(lines) + "\n", encoding="utf-8")


def verify_image(reference, rebuilt):
    expected = {p.relative_to(reference) for p in reference.rglob("*") if p.is_file()}
    actual = {p.relative_to(rebuilt) for p in rebuilt.rglob("*") if p.is_file()}
    if expected != actual:
        raise ValueError(f"Different image file lists: {expected ^ actual}")
    for path in sorted(expected):
        if not cmp(reference / path, rebuilt / path, shallow=False):
            raise ValueError(f"Image differs: {rebuilt / path}")
    print(f"Verified {len(actual)} identical files in {rebuilt}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-p", "--product", default="evbv1p3_mod")
    parser.add_argument("-D", dest="options", action="append", default=[],
                        help="compile the SDK with OPTION=ON or OPTION=OFF")
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_]+", args.product):
        parser.error("invalid product name")
    options = ["-D" + value for value in args.options]
    version = (ROOT / "apversion.txt").read_text(encoding="utf-8").strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        parser.error("apversion.txt must contain x.x.x")
    name = f"bw_freertos_mod_sdk_v{version}_{date.today():%Y%m%d}.zip"
    folders = private_dirs()
    (ROOT / "build").mkdir(exist_ok=True)
    with TemporaryDirectory(prefix="pkg", dir=ROOT / "build") as temp:
        work = Path(temp)
        stage = work / "stage"
        docs = copy_release(stage, folders)
        convert_docs(docs, stage, work)
        lib = stage / "Projects/t4mod" / args.product / "lib"
        lib.mkdir(parents=True)
        references = {}
        for model in MODELS:
            out = build(ROOT, args.product, model, options, work / "ref")
            references[model] = out / "image"
            export_libraries(out, lib, model)
            if model == MODELS[0]:
                write_config(stage, lib, folders, out)

        with ZipFile(work / name, "w", ZIP_DEFLATED, compresslevel=6) as archive:
            for file in sorted(stage.rglob("*")):
                if file.is_file():
                    archive.write(file, file.relative_to(stage))
        with TemporaryDirectory(prefix="mod") as extracted:
            unpacked = Path(extracted)
            with ZipFile(work / name) as archive:
                archive.extractall(unpacked)
            for model in MODELS:
                out = build(unpacked, args.product, model, [])
                verify_image(references[model], out / "image")
        (work / name).replace(SDK / name)
    print(SDK / name)


if __name__ == "__main__":
    main()
