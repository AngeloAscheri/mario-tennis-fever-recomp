"""The setup's search for the player's copies (tools/prepare/finddumps.py), for Steam's Gaming Mode where no file dialog
opens: loose exefs/ + romfs/42 copies of a known build found with their version (the dump tool's base/ and
updates/<version>/ both), a copy of an unknown build, one without the archive and the installation folder itself left
out, and the search stopping at its depth, its count and its time. Adapted from mkw-recomp
tests/tools/prepare/test_finddumps.py @ 63c127bc (MIT): Tennis has no packages to find.

Usage: uv run pytest tests
"""

import subprocess
import sys
from pathlib import Path
from types import SimpleNamespace

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/prepare"))
import finddumps  # noqa: E402
from versions import VERSIONS  # noqa: E402

BUILD = {v.name: bytes.fromhex(v.main_build_id) for v in VERSIONS}


def loose(path: Path, build: bytes, archive: bool = True) -> Path:
    (path / "exefs").mkdir(parents=True)
    (path / "romfs").mkdir()
    (path / "exefs/main").write_bytes(b"NSO0" + b"\0" * 0x3C + build + b"\0" * 64)
    if archive:
        (path / "romfs/42").write_bytes(b"\0" * 16)
    return path


def found(roots: list[Path], game: Path | None = None) -> set[tuple[str, str, str]]:
    out = set()
    finddumps.search(roots, game, 10.0, lambda kind, version, path: out.add((kind, version, Path(path).name)))
    return out


def test_the_dump_tools_folders(tmp_path: Path) -> None:
    loose(tmp_path / "Games/tennis/base", BUILD["base"])
    loose(tmp_path / "Games/tennis/updates/327680", BUILD["327680"])
    loose(tmp_path / "Games/other", bytes(8))  # an unknown build
    loose(tmp_path / "Games/empty", BUILD["base"], archive=False)  # no archive 42: not Tennis's RomFS
    assert found([tmp_path]) == {("folder", "base", "base"), ("folder", "327680", "327680")}


@pytest.mark.parametrize("name", ["Plain", "Café", "玩家"])
def test_cli_emits_utf8_dump_paths(tmp_path: Path, name: str) -> None:
    path = loose(tmp_path / name, BUILD["327680"])
    # -I ignores PYTHONIOENCODING. Give the CLI the same initial pipe encoding as cp1252 Windows explicitly.
    driver = (
        "import runpy,sys; sys.stdout.reconfigure(encoding='cp1252'); "
        "sys.argv=sys.argv[1:]; runpy.run_path(sys.argv[0],run_name='__main__')"
    )
    result = subprocess.run(
        [sys.executable, "-I", "-c", driver, str(ROOT / "tools/prepare/finddumps.py"), str(tmp_path)],
        capture_output=True, timeout=10,
    )  # fmt: skip
    assert result.returncode == 0, result.stderr.decode("utf-8", "replace")
    assert result.stdout.decode("utf-8").splitlines() == [f"dump\tfolder\t327680\t{path}", "done 1"]


def test_installation_hidden_and_deep_folders_left_out(tmp_path: Path) -> None:
    game = loose(tmp_path / "mtf-recomp", BUILD["327680"])
    loose(tmp_path / ".cache/tennis", BUILD["base"])
    loose(tmp_path / "a/b/c/d/e/f/tennis", BUILD["base"])  # six folders below the root, past DEPTH
    loose(tmp_path / "a/b/c/tennis", BUILD["base"])
    assert found([tmp_path], game) == {("folder", "base", "tennis")}


def test_result_cap(tmp_path: Path) -> None:
    for i in range(finddumps.MAX_FOUND + 4):
        loose(tmp_path / f"copy{i}", BUILD["base"])
    rows = []
    count = finddumps.search([tmp_path], None, 10, lambda *row: rows.append(row))
    assert count == len(rows) == finddumps.MAX_FOUND


def test_deadline_inside_one_directory(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    for i in range(5):
        (tmp_path / f"d{i}").mkdir()
    scandir = finddumps.os.scandir
    scan = scandir(tmp_path)
    consumed = 0
    closed = False

    class TimedScan:
        def __enter__(self):
            return self

        def __exit__(self, *_):
            nonlocal closed
            scan.close()
            closed = True

        def __iter__(self):
            return self

        def __next__(self):
            nonlocal consumed
            entry = next(scan)
            consumed += 1  # one simulated second per entry fetched
            return entry

    monkeypatch.setattr(finddumps, "os", SimpleNamespace(path=finddumps.os.path, scandir=lambda _: TimedScan()))
    monkeypatch.setattr(finddumps, "time", SimpleNamespace(monotonic=lambda: consumed))
    try:
        finddumps.search([tmp_path], None, 2, lambda *row: None)
    finally:
        scan.close()
    assert consumed == 2  # the scan stopped at the deadline, inside the folder
    assert closed
