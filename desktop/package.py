"""Zabalí výstup Electron Packageru do přenositelného archivu."""

import argparse
import json
from pathlib import Path
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parent
PACKAGE = json.loads((ROOT / "package.json").read_text(encoding="utf-8-sig"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=("win32", "linux", "darwin"))
    parser.add_argument("arch", choices=("x64", "arm64"))
    args = parser.parse_args()
    name = f"{PACKAGE['productName']}-{args.platform}-{args.arch}"
    folder = ROOT / "dist" / PACKAGE["version"] / name
    if not folder.is_dir():
        parser.error(f"Nejprve sestavte {name}")
    output = ROOT / "dist" / f"ridenlink-desktop-{PACKAGE['version']}-{args.platform}-{args.arch}"
    (folder / "LICENSE-RidenLink.txt").write_bytes((ROOT.parent / "LICENSE").read_bytes())
    if args.platform == "win32":
        output = output.with_suffix(output.suffix + ".zip")
        with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            for item in sorted(folder.rglob("*")):
                archive.write(item, item.relative_to(folder.parent))
    else:
        output = output.with_suffix(output.suffix + ".tar.gz")

        def preserve_linux_modes(info):
            # Cross-packaging on Windows may lose Linux executable bits. Restore
            # those needed by Electron without granting setuid to any program.
            if args.platform == "linux":
                info.uid = info.gid = 0
                info.uname = info.gname = ""
                info.mode = 0o644
                file = Path(info.name).name
                if info.isdir() or file in ("ridenlink", "chrome-sandbox", "chrome_crashpad_handler") or file.endswith(".so"):
                    info.mode = 0o755
            return info

        with tarfile.open(output, "w:gz", compresslevel=6) as archive:
            archive.add(folder, arcname=folder.name, filter=preserve_linux_modes)
    print(output)


if __name__ == "__main__":
    main()
