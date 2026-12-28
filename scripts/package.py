"""Package an installed, tested CMake target for GitHub Releases."""

import platform
import shutil
import sys
from pathlib import Path


def main():
    if platform.machine().lower() not in ("amd64", "x86_64"):
        raise SystemExit("Unsupported release architecture")
    system, suffix, fmt = {
        "linux": ("linux", "", "gztar"),
        "win32": ("windows", ".exe", "zip"),
    }[sys.platform]
    name = f"mitool-{system}-x86_64"
    root = Path("package")
    binary = root / "bin" / ("mitool" + suffix)
    if not binary.is_file():
        raise SystemExit(
            f"Run cmake --install build --prefix package first (missing {binary})"
        )
    for doc in ("LICENSE", "README.md"):
        shutil.copy2(doc, root)
    for directory in ("docs", "assets"):
        shutil.copytree(directory, root / directory, dirs_exist_ok=True)
    shutil.copytree("build/licenses", root / "licenses", dirs_exist_ok=True)
    Path("dist").mkdir(exist_ok=True)
    print(shutil.make_archive(f"dist/{name}", fmt, root_dir=root))


if __name__ == "__main__":
    main()
