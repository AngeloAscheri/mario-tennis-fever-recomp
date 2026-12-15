"""The check step of prepare.py: the player's copy of Mario Tennis Fever found (loose exefs/ and romfs/ folders), its
version read from exefs/main's build id, and its RomFS checked against that version; and the engine rebuilt from it.

Why apart: prepare.py holds the order of the steps and their keys; this is everything about the copy itself. Not run
on its own. Adapted from mkw-recomp tools/prepare/gamesource.py @ 63c127bc (MIT) for Tennis: its RomFS is one file,
the archive 42 (tools/cra.py), checked by its size; there are no .nup or .nx packages of it to read yet; the dump
tool's folders hold the base game and each update side by side (base/, updates/<version>/), the newest is taken; and
the engine `basic` is rebuilt from exefs/main (tools/unpack_engine.py) beside the copied ExeFS.
"""

import sys
from pathlib import Path

from machine import Failed, emit

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "recomp"))
sys.path.insert(0, str(ROOT / "tools"))
from versions import VERSIONS, Version, build_id_of, detect_id  # noqa: E402

ARCHIVE = "42"
DEPTH = 3  # base/exefs, updates/327680/exefs: the dump tool's layout, from the folder above them


def version_of(exefs: Path) -> Version:
    where = str(exefs / "main")
    try:
        got = build_id_of((exefs / "main").read_bytes()[:0x48], where)
    except ValueError:
        raise Failed(f"{where} is not an NSO: decrypted exefs needed", "encrypted", where) from None
    try:
        return detect_id(got)
    except ValueError as e:
        raise Failed(str(e), "version", got) from None


def find_game(src: Path) -> tuple[Path, Path]:
    """exefs/ and romfs/ in src or up to DEPTH levels below it; of several known versions, the newest."""
    if src.is_file():
        raise Failed(f"{src} is a file: choose the folder with exefs/ and romfs/", "nogame", str(src))
    found = []
    for depth in range(DEPTH + 1):
        for d in src.glob("/".join(["*"] * depth)) if depth else [src]:
            if (d / "exefs/main").is_file() and (d / "romfs").is_dir():
                found.append(d)
    if not found:
        raise Failed(f"no exefs/main and romfs/ in {src}", "nogame", str(src))
    order = [v.name for v in VERSIONS]

    def rank(d: Path) -> int:
        try:
            return order.index(version_of(d / "exefs").name)
        except Failed:
            return -1

    best = max(found, key=rank)
    return best / "exefs", best / "romfs"


def check(src: Path, game: Path, runtime: Path | None = None) -> tuple[Path, Path, Version]:
    exefs, romfs = find_game(src)
    v = version_of(exefs)
    archive = romfs / ARCHIVE
    if not archive.is_file():
        raise Failed(f"{romfs} has no {ARCHIVE}: not Mario Tennis Fever's RomFS", "romfs", "0")
    size = archive.stat().st_size
    if v.archive_bytes and size != v.archive_bytes:
        # a cut copy, or the RomFS of another version beside this exefs (the base game's next to an update's exefs)
        why = f"{ARCHIVE} has {size} bytes, {v.name}'s has {v.archive_bytes}"
        raise Failed(f"the RomFS does not match exefs/main ({why})", "mismatch", why)
    emit("version", v.name)
    return exefs, romfs, v


def rebuild_engine(exefs: Path) -> None:
    """exefs/basic: the engine rebuilt from exefs/main (the game unpacks it at boot; the port lifts it ahead)."""
    import unpack_engine

    nro = unpack_engine.unpack(exefs)
    if nro[0x10:0x14] != b"NRO0" or int.from_bytes(nro[0x18:0x1C], "little") != len(nro):
        raise Failed(f"the engine rebuilt from {exefs / 'main'} is not an NRO", "failed", "engine")
    tmp = exefs / "basic.part"
    tmp.write_bytes(nro)
    tmp.replace(exefs / "basic")
