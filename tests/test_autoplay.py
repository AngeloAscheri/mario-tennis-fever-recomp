"""tools/run/autoplay.py: finding the ball and the players in memory, and where to stand, on made-up data."""

import importlib.util
import struct
from pathlib import Path

spec = importlib.util.spec_from_file_location("autoplay", Path(__file__).parents[1] / "tools/run/autoplay.py")
autoplay = importlib.util.module_from_spec(spec)
spec.loader.exec_module(autoplay)

BASE = 0x540000000


def matrix(x: float, z: float, facing: float = 1) -> bytes:
    return struct.pack("<16f", facing, 0, 0, 0, 0, 1, 0, 0, 0, 0, facing, 0, x, 0, z, 0)


def region() -> bytes:
    ball = struct.pack("<Q", autoplay.BALL_VTABLE) + bytes(autoplay.BALL_POS - 8) + struct.pack("<4f", 1, 2, 3, 0)
    lone = matrix(-3.8, 13.2) * 4  # scenery: not repeated enough
    centre = matrix(0, 13) * 30  # an unset position
    return bytes(64) + ball + lone + centre + matrix(0.98, 12.4, -1) * 27 + matrix(-1.55, -13.36) * 24


def test_finds_the_ball_and_both_players():
    ball, players = autoplay.pick([autoplay.scan(bytes(4096), 0x530000000), autoplay.scan(region(), BASE)])
    data = region()
    assert struct.unpack_from("<3f", data, ball - BASE) == (1, 2, 3)
    assert {end: [round(v, 2) for v in struct.unpack_from("<3f", data, at - BASE)] for end, at in players.items()} == {
        1: [0.98, 0, 12.4], -1: [-1.55, 0, -13.36]}


def test_nothing_to_find_outside_a_match():
    assert autoplay.pick([autoplay.scan(bytes(4096), BASE), autoplay.scan(b"", BASE)]) == (0, {})


def test_stands_on_the_balls_line():
    eta, dx, dz = autoplay.intercept((-1.0, 1.0, -8.0), (1.0, 2.0, 20.0), (0.0, 0.0, 12.0))
    assert eta == 1.0
    assert dx == 0.0
    assert -7 <= dz <= 1  # never past 5 to 13 m from the net


def test_stick_is_a_ctl_line_within_range():
    word, x, z, hold = autoplay.stick(-30, 40, 3).split()
    assert (word, hold) == ("LSTICK", "3")
    assert (int(x), int(z)) == (-19200, 25600)
