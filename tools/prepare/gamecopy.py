"""prepare.py's copies of the player's game into the game folder: loose files COPY_JOBS at a time, resumable, and the
files the copied version does not have removed.

Why: its own module so prepare.py keeps the steps; imported by tools/prepare/prepare.py, nothing to run by hand.
Adapted from mkw-recomp tools/prepare/gamecopy.py @ 63c127bc (MIT) for Tennis: its RomFS is one 8 GB file and a
.nrr/ folder the game reads (runtime/sdk/fs/romfs.c), so progress counts bytes and only the dump tool's own files are
left behind; no packages.
"""

import os
import shutil
import sys
import threading
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

from machine import Failed, emit

COPY_JOBS = 6  # files copied at once: NTFS creates ~170 small files a second from one stream, ~460 from six (Windows test PC, 08/11/2026)


def same_contents(s: Path, t: Path) -> bool:
    """Check equal-sized files when the destination can contain bytes from another version."""
    if s.samefile(t):
        return True
    with s.open("rb") as source, t.open("rb") as target:
        while block := source.read(1 << 20):
            if block != target.read(len(block)):
                return False
        return not target.read(1)


BLOCK = 64 << 20  # bytes between two progress counts of one file


def copy_one(s: Path, t: Path, *, verify_existing: bool = False, moved=lambda n: None) -> None:
    """Keep a complete copy, or write through .part so an interrupted copy is never taken. moved(n) after each block."""
    size = s.stat().st_size
    if t.is_file() and t.stat().st_size == size and (not verify_existing or same_contents(s, t)):
        moved(size)
        return
    part = t.with_name(t.name + ".part")
    with s.open("rb") as src, part.open("wb") as dst:
        while block := src.read(BLOCK):
            dst.write(block)
            moved(len(block))
    shutil.copystat(s, part)
    part.replace(t)


def game_file(name: str) -> bool:
    """Not the dump tool's (.listing in every folder) nor macOS's (._ files, #1199)."""
    return name not in (".listing", ".DS_Store") and not name.startswith("._")


def game_dir(name: str) -> bool:
    """Not a hidden folder (macOS's .fseventsd), but the RomFS's .nrr/, which Tennis reads (runtime/sdk/fs/romfs.c)."""
    return name == ".nrr" or not name.startswith(".")
def host_path(p: str) -> Path:
    """A path the state kept, as this system names it: a folder set up by the Windows package under Wine or Proton
    keeps Wine's Z:\\home\\... for the Linux root, which the Linux package then took for a moved copy (Discord help,
    0.1.24: "error moved Z:\\home\\...\\Mario Kart World [...].nup" with the .nup in its place)."""
    if os.name != "nt" and len(p) > 2 and p[0] in "Zz" and p[1] == ":" and p[2] in "\\/":
        return Path("/" + p[3:].replace("\\", "/"))
    return Path(p)


def own_dir(d: Path, src: Path) -> bool:
    """d a folder of the game folder's own, not a link to another (the player's copy, a developer's game/romfs), nor
    one holding src (a package kept in game/romfs, the game folder as its own source): only those lose files."""
    if not d.is_dir() or d.is_symlink() or os.path.isjunction(d):
        return False
    return not src.resolve().is_relative_to(d.resolve())


def remove_stale(dst: Path, src: Path, kept: set[str], version: str) -> None:
    """dst's files that kept (paths under dst, with /) does not have removed, then the folders that left empty: a copy
    over a folder set up from another version leaves that version's files behind (1.0.0's general_format.Product_100
    among 1.8.0's Product_180), and tools that look for the game's own files then find two: the resolution overlay
    built from the stale one, mods checked against it (#261)."""
    if not own_dir(dst, src):
        return
    removed, dirs = 0, []
    for d, subdirs, files in os.walk(dst, topdown=False):
        dirs += [Path(d, s) for s in subdirs]
        for f in files:
            p = Path(d, f)
            if p.relative_to(dst).as_posix() not in kept:
                p.unlink()
                removed += 1
    for d in dirs:
        try:
            d.rmdir()  # only when the pruning emptied it
        except OSError:
            pass
    if removed:
        print(f"copy: removed {removed} stale files that {version} does not have from {dst}", file=sys.stderr)


def clear_dir(d: Path, src: Path) -> None:
    """d emptied before a copy from src that writes every file anyway, so no other version's stay."""
    if own_dir(d, src):
        shutil.rmtree(d)
        print(f"copy: {d} emptied before copying {src}", file=sys.stderr)


def copy_tree(src: Path, dst: Path, version: str = "", *, verify_existing: bool = False) -> None:
    """src into dst, COPY_JOBS files at a time, with progress in MiB. With version, then the files src does not have
    are removed (remove_stale), so the folder is src's."""

    def scan_failed(error: OSError) -> None:
        # An incomplete source listing would make remove_stale delete files the scan could not see.
        raise error

    jobs: list[tuple[Path, Path]] = []
    for d, dirs, files in os.walk(src, onerror=scan_failed):
        dirs[:] = [x for x in dirs if game_dir(x)]
        out = dst / Path(d).relative_to(src)
        jobs += [(Path(d, f), out / f) for f in files if game_file(f)]
    kept = {s.relative_to(src).as_posix() for s, _ in jobs}
    total = max(1, sum(s.stat().st_size for s, _ in jobs) >> 20)
    done, shown, lock = 0, -1, threading.Lock()

    def moved(n: int) -> None:
        nonlocal done, shown
        with lock:
            done += n
            mib = min(done >> 20, total)
            if mib != shown:
                shown = mib
                emit("progress", mib, total)

    with ThreadPoolExecutor(COPY_JOBS) as pool:
        pending = []
        for s, t in jobs:
            t.parent.mkdir(parents=True, exist_ok=True)
            pending.append(pool.submit(copy_one, s, t, verify_existing=verify_existing, moved=moved))
        for fut in as_completed(pending):
            fut.result()
    if version:
        remove_stale(dst, src, kept, version)


# What a setup writes besides a copied RomFS. mtf-recomp, update 327680 (15/12/2026): the generated C 0.5 GiB, the
# shader stages 0.3 and their spirv/ 2.4 (28 923 programs, with their GLSL); the objects and the library not measured
# yet, Mario Kart World's took 0.9 GiB.
GIB = 1 << 30
BUILD_BYTES = 5 * GIB


def romfs_bytes(src: Path) -> int:
    """What a copy of src's RomFS takes."""
    return tree_bytes(src) if src.is_dir() else 0


def tree_bytes(d: Path) -> int:
    """The bytes already in d: what a copy cut short left (copy_one keeps a file of the right size)."""
    total = 0
    for top, _, files in os.walk(d):
        for f in files:
            try:
                total += os.stat(os.path.join(top, f)).st_size
            except OSError:
                pass
    return total


def check_space(game: Path, need: int) -> None:
    """Fails before the setup writes anything when the game folder's drive has less than need free: a disk filled
    half-way through the RomFS copy failed with the system's "No space left on device" after up to 20 GiB and left the
    cut copy taking that room (a Steam Deck of 64 GB, a full SD card). The start screen says it in the player's
    language, and that keeping the RomFS where it is needs no copy."""
    at = game
    while not at.exists() and at.parent != at:
        at = at.parent
    free = shutil.disk_usage(at).free
    if need and free < need:
        detail = f"{need / GIB:.1f} GB, {free / GIB:.1f} GB free in {at}"
        raise Failed(f"not enough free space for the setup: it needs {detail}", "space", detail)
