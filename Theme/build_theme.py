from __future__ import annotations

import argparse
import re
import sys
import zipfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent
STYLE_ID = "better_default_dark"
DEFAULT_THEME_DIR = ROOT / "Better Default Dark"
DEFAULT_OUTPUT = ROOT / "dist" / "BetterDefaultDark.ts3_style"

REQUIRED_FILES = (
    "package.ini",
    f"styles/{STYLE_ID}.qss",
    f"styles/{STYLE_ID}_chat.qss",
    f"styles/{STYLE_ID}/clientinfo.tpl",
    f"styles/{STYLE_ID}/clientinfo_de.tpl",
    f"styles/{STYLE_ID}/channelinfo.tpl",
    f"styles/{STYLE_ID}/channelinfo_de.tpl",
    f"styles/{STYLE_ID}/serverinfo.tpl",
    f"styles/{STYLE_ID}/serverinfo_de.tpl",
    f"styles/{STYLE_ID}/tree_tooltip_client.tpl",
    f"styles/{STYLE_ID}/tree_tooltip_channel.tpl",
)

TEXT_SUFFIXES = {".ini", ".qss", ".tpl", ".txt", ".md", ".svg"}
STALE_PATTERNS = (
    re.compile(r"better_default(?!_dark)", re.IGNORECASE),
    re.compile(r"default_extended", re.IGNORECASE),
    re.compile(r"styles:default", re.IGNORECASE),
    re.compile(r"styles:/default", re.IGNORECASE),
)


def relative_zip_name(path: Path, theme_dir: Path) -> str:
    return path.relative_to(theme_dir).as_posix()


def iter_theme_files(theme_dir: Path) -> list[Path]:
    return sorted(path for path in theme_dir.rglob("*") if path.is_file())


def fail(message: str) -> None:
    raise RuntimeError(message)


def validate_source(theme_dir: Path) -> list[Path]:
    if not theme_dir.exists():
        fail(f"Theme folder does not exist: {theme_dir}")
    if not theme_dir.is_dir():
        fail(f"Theme path is not a folder: {theme_dir}")

    missing = [name for name in REQUIRED_FILES if not (theme_dir / name).is_file()]
    if missing:
        fail("Missing required theme files:\n  " + "\n  ".join(missing))

    package_text = (theme_dir / "package.ini").read_text(encoding="utf-8")
    if "Name = BetterDefaultDark" not in package_text:
        fail("package.ini must identify this package as BetterDefaultDark")
    if "Type = Style" not in package_text:
        fail("package.ini must declare Type = Style")

    files = iter_theme_files(theme_dir)
    stale_hits: list[str] = []
    for path in files:
        relative = relative_zip_name(path, theme_dir)
        if relative.startswith("styles/better_default/"):
            stale_hits.append(relative)
            continue
        if path.suffix.lower() not in TEXT_SUFFIXES:
            continue
        text = path.read_text(encoding="utf-8", errors="ignore")
        if any(pattern.search(text) for pattern in STALE_PATTERNS):
            stale_hits.append(relative)

    if stale_hits:
        fail("Stale Better Default references remain:\n  " + "\n  ".join(stale_hits))

    return files


def build_archive(theme_dir: Path, output: Path) -> None:
    files = validate_source(theme_dir)
    output.parent.mkdir(parents=True, exist_ok=True)
    if output.exists():
        output.unlink()

    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for path in files:
            archive.write(path, relative_zip_name(path, theme_dir))


def validate_archive(output: Path) -> None:
    if not output.is_file():
        fail(f"Output archive was not created: {output}")

    with zipfile.ZipFile(output, "r") as archive:
        corrupt = archive.testzip()
        if corrupt:
            fail(f"Archive integrity check failed at: {corrupt}")

        names = set(archive.namelist())
        missing = [name for name in REQUIRED_FILES if name not in names]
        if missing:
            fail("Archive is missing required entries:\n  " + "\n  ".join(missing))

        if any(name.startswith("Better Default Dark/") for name in names):
            fail("Archive includes the source folder as a top-level wrapper")
        if any(name.startswith("styles/better_default/") for name in names):
            fail("Archive still contains the original better_default asset folder")
        if "styles/better_default.qss" in names or "styles/better_default_chat.qss" in names:
            fail("Archive still contains the original Better Default qss names")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Build the BetterDefaultDark TeamSpeak .ts3_style package."
    )
    parser.add_argument(
        "--theme-dir",
        type=Path,
        default=DEFAULT_THEME_DIR,
        help=f"Theme source folder. Default: {DEFAULT_THEME_DIR}",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=DEFAULT_OUTPUT,
        help=f"Output .ts3_style path. Default: {DEFAULT_OUTPUT}",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    theme_dir = args.theme_dir.resolve()
    output = args.output.resolve()

    try:
        build_archive(theme_dir, output)
        validate_archive(output)
    except Exception as exc:
        print(f"Build failed: {exc}", file=sys.stderr)
        return 1

    print(f"Built: {output}")
    print(f"Size: {output.stat().st_size} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
