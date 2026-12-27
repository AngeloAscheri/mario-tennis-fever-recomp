"""Play tennis matches in a running game, to reach the screens that come after a win.

Why: the port's open frontier (issue #7) is behind matches somebody has to win: a tournament's next round, a tower's
next floor, the story. An input script cannot rally, as it does not see the ball. This reads the ball's and both
players' positions from the running game's memory, stands on the ball's line, hits and aims at the open side, and
presses A through the screens between matches. With --win it also keeps the score at 1-0 in games and 40-0, so any point it
wins is the game, and in a cup the set: the aim is to see the port draw and run what comes next, not to play fair.

Linux only (/proc/PID/mem, which needs the same user and kernel.yama.ptrace_scope 0) and update 327680 only: the score's
address below is that build's. The game must run with MTF_CTL=<fifo> (runtime/core/base/ctl.c).

Usage: MTF_CTL=build/run/ctl build/mtf ... &
       uv run tools/run/autoplay.py --ctl build/run/ctl [--seconds 600] [--speed 2] [--win] [--pid PID]
"""

import argparse
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

import numpy as np

BASIC = 0x7000E00000  # where the runtime loads the engine ("loaded basic at" in the log)
# The ball's position (x, y, z floats; metres, y up, the net at z = 0) heads the constants of an effect drawn around it.
# Of these, rows 3 and 4 are (r, any, 50, 0) and (0, r, 1.5, 0), which nothing else in memory was found to have.
BALL_ROWS = 5
SCORE = BASIC + 0x3E4A832  # bytes: games of player 1, of player 2, points of player 1, of player 2 (3 is 40)
GUEST_HEAP = (0x540000000, 0x940000000)
MIN_BONES = 8  # a skeleton at the start of a match repeats its root matrix for every bone at rest
GRAVITY = 9.8


class Game:
    def __init__(self, pid: int, ctl: str, speed: int = 1):
        self.pid, self.ctl, self.speed = pid, ctl, speed
        self.mem = os.open(f"/proc/{pid}/mem", os.O_RDWR)

    def read(self, addr: int, size: int) -> bytes:
        return os.pread(self.mem, size, addr)

    def vec3(self, addr: int) -> tuple[float, float, float]:
        return tuple(float(v) for v in np.frombuffer(self.read(addr, 12), "<f4"))

    def write(self, addr: int, data: bytes) -> None:
        os.pwrite(self.mem, data, addr)

    def command(self, line: str) -> None:
        with open(self.ctl, "w") as f:
            f.write(line + "\n")

    def press(self, line: str) -> None:
        self.command(f"press 1 {line}")

    def now(self) -> float:
        """Seconds of game time, which goes `speed` times faster than the clock."""
        return time.time() * self.speed

    def wait(self, seconds: float) -> None:
        time.sleep(seconds / self.speed)

    def alive(self) -> bool:
        return os.path.exists(f"/proc/{self.pid}")

    def regions(self) -> list[tuple[int, int]]:
        out = []
        with open(f"/proc/{self.pid}/maps") as f:
            for line in f:
                span, perms = line.split()[:2]
                lo, hi = (int(x, 16) for x in span.split("-"))
                if perms.startswith("rw") and GUEST_HEAP[0] <= lo < GUEST_HEAP[1]:
                    out.append((lo, hi - lo))
        return out

    def region_bytes(self, lo: int, size: int) -> bytes:
        """The region, with zeros where a page cannot be read."""
        buf = bytearray(size)
        view, at = memoryview(buf), 0
        while at < size:
            try:
                got = os.preadv(self.mem, [view[at : at + (64 << 20)]], lo + at)
            except OSError:
                got = 0
            at = at + got if got else (at // 4096 + 1) * 4096
        return bytes(buf)


def scan(data: bytes, base: int) -> tuple[list[int], list[tuple[bytes, int, int]]]:
    """Ball positions' addresses, and (matrix, end, address of its position) of each upright matrix on the court.

    A matrix is four rows of four floats, the fourth the position; end is 1 for z > 0 (player 1's side), else -1."""
    rows = np.frombuffer(data[: len(data) // 16 * 16], "<f4").reshape(-1, 4)
    if len(rows) < BALL_ROWS:
        return [], []
    a, b = rows[3:-1], rows[4:]
    ball = (a[:, 2] == 50) & (a[:, 3] == 0) & (a[:, 0] > 0) & (b[:, 0] == 0) & (b[:, 1] == a[:, 0]) & (b[:, 2] == 1.5)
    balls = [base + int(i) * 16 for i in np.nonzero(ball & (b[:, 3] == 0))[0]]
    pos, up = rows[3:], rows[1:-2]
    with np.errstate(all="ignore"):
        x, z = np.abs(pos[:, 0]), np.abs(pos[:, 2])
        ok = (z > 3) & (z < 16) & (x > 2e-3) & (x < 9) & (np.abs(pos[:, 1]) < 0.08) & (pos[:, 3] == 0)
        ok &= (np.abs(up[:, 1] - 1) < 0.02) & (np.abs(up[:, 0]) < 0.02) & (up[:, 3] == 0)
    return balls, [(rows[i : i + 4].tobytes(), 1 if pos[i, 2] > 0 else -1, base + (int(i) + 3) * 16)
                   for i in np.nonzero(ok)[0]]


def pick(found: list[tuple[list[int], list[tuple[bytes, int, int]]]]) -> tuple[int, dict[int, list[int]]]:
    """The ball (0 when there is none) and each end's candidates for its player, the most repeated matrix first."""
    balls = [b for r in found for b in r[0]]
    same: dict[tuple[bytes, int], list[int]] = {}
    for _, matrices in found:
        for matrix, end, addr in matrices:
            same.setdefault((matrix, end), []).append(addr)
    players: dict[int, list[int]] = {}
    for (_, end), addrs in sorted(same.items(), key=lambda kv: -len(kv[1])):
        if len(addrs) >= MIN_BONES:
            players.setdefault(end, []).append(min(addrs))
    return (balls[0] if balls else 0), players


def locate(game: Game) -> tuple[int, int, int]:
    """(ball, my player, the rival), 0 for what is not there."""
    with ThreadPoolExecutor(8) as pool:
        ball, players = pick(list(pool.map(lambda r: scan(game.region_bytes(*r), r[0]), game.regions())))
    mine, rivals = players.get(1, []), players.get(-1, [])
    if len(mine) > 1:  # things on the court repeat theirs too (a banana skin's bones): mine is the one the stick moves
        before = [game.vec3(a) for a in mine]
        game.press(f"LSTICK {-32000 if before[0][0] > 0 else 32000} 0 14")
        game.wait(0.35)
        moved = [a for a, b in zip(mine, before, strict=True) if 0.05 < abs(game.vec3(a)[0] - b[0]) < 5]
        # none moved (the serve holds me): the one nearest the baseline, as Bowser's fire lies inside the court
        mine = moved or sorted(mine, key=lambda a: -game.vec3(a)[2])
    return ball, mine[0] if mine else 0, rivals[0] if rivals else 0


def intercept(ball, vel, me) -> tuple[float, float, float]:
    """(seconds until the ball reaches my line, sideways metres to it, metres to step back) for a ball coming to +z."""
    eta = (me[2] - ball[2]) / vel[2]
    land = (vel[1] + max(0.0, vel[1] ** 2 + 2 * GRAVITY * ball[1]) ** 0.5) / GRAVITY
    bounce = ball[2] + vel[2] * land
    stand = min(13.0, max(5.0, bounce + 4)) if ball[1] > 0.3 and bounce > 0 else me[2]
    return eta, ball[0] + vel[0] * eta - me[0], stand - me[2]


def stick(dx: float, dz: float, hold: int) -> str:
    n = max(1.0, (dx * dx + dz * dz) ** 0.5)
    return f"LSTICK {int(32000 * dx / n)} {int(32000 * dz / n)} {hold}"


def rally(game: Game, ball_at: int, me_at: int, rival_at: int, win: bool, until: float) -> str:
    """Plays until the ball object is gone, the player's matrix holds something else, or the time is up."""
    seen: list[tuple[float, ...]] = []
    swung = 0.0
    start = moving = last_a = game.now()
    lost = 0
    while game.now() < until and game.alive():
        now = game.now()
        if not scan(game.read(ball_at, 16 * BALL_ROWS), ball_at)[0]:
            return "the match ended"
        if win:
            # at least 3 for me, never fewer: a tower's match goes to 5 points or more
            games, points = game.read(SCORE, 1)[0], game.read(SCORE + 2, 1)[0]
            game.write(SCORE, bytes([max(1, games), 0, max(3, points), 0]))
        ball, me = game.vec3(ball_at), game.vec3(me_at)
        rival = game.vec3(rival_at) if rival_at else (0.0, 0.0, 0.0)  # not found (Bowser): only the shot's side needs it
        lost = lost + 1 if not (abs(me[0]) < 25 and abs(me[1]) < 6 and 0 < me[2] < 30) else 0
        if lost > 60:
            return "lost the player"
        if now - max(swung, start) > 12:  # located during the introduction, whose matrices are not the match's
            return "no rally"
        seen = [*seen, (now, *ball)][-6:]
        if len(seen) < 6:
            time.sleep(0.012)
            continue
        vel = [(seen[-1][i] - seen[0][i]) / (now - seen[0][0]) for i in (1, 2, 3)]
        if sum(v * v for v in vel) > 0.16:
            moving = now
        toss = ball[2] > 9 and abs(vel[0]) < 1.5 and abs(vel[2]) < 1.5  # straight up behind my baseline
        if max(abs(seen[-1][i] - seen[-2][i]) for i in (1, 2, 3)) > 3:  # put back for the next point
            seen = []
        elif toss and ball[1] > 1.6 and vel[1] < 0.8 and now - last_a > 0.3:  # my toss, on top
            game.press(stick(-1 if me[0] > 0 else 1, 0.6, 8))
            game.press("A 4")
            last_a = now
        elif (now - moving > 0.6 and now - last_a > 0.9) or now - last_a > 4:  # nothing moves, or a replay: toss, skip
            game.press("A 4")
            last_a = now
        elif vel[2] > 3 and ball[2] < me[2] + 0.5:
            eta, dx, dz = intercept(ball, vel, me)
            # pressed early on the ball's line, the shot charges until the ball arrives
            if (eta < 0.55 and abs(dx) < 1.6 or eta < 0.95 and abs(dx) < 0.5) and now - last_a > 0.8:
                game.press("A 5")
                last_a = swung = now
            if now - swung < 1.0:
                game.press(stick(-1 if rival[0] > 0 else 1, 0.15, 4))
            elif abs(dx) > 0.35 or abs(dz) > 1:
                game.press(stick(dx, -dz if abs(dz) > 1 else 0, 3))
        elif vel[2] < -3 and (abs(me[0]) > 0.6 or me[2] < 11):  # hit: back to the middle of the baseline
            game.press(stick(-me[0], me[2] - 11.8, 3))
        time.sleep(0.012)
    return "time"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--ctl", required=True, help="the running game's MTF_CTL fifo")
    ap.add_argument("--pid", type=int, help="the game's process (default: the one named mtf)")
    ap.add_argument("--seconds", type=float, default=600)
    ap.add_argument("--speed", type=int, default=1, help="run the game this many times faster (MTF_TURBO, 2 to 8)")
    ap.add_argument("--win", action="store_true", help="keep the score at 1-0 and 40-0 for player 1")
    args = ap.parse_args()
    pids = [args.pid] if args.pid else [int(p) for p in subprocess.run(
        ["pgrep", "-x", "mtf"], capture_output=True, text=True).stdout.split()]
    if len(pids) != 1:
        sys.exit(f"{len(pids)} games named mtf are running: start one with MTF_CTL, or pass --pid")
    game, t0 = Game(pids[0], args.ctl, args.speed), time.time()
    if args.speed > 1:
        game.command(f"set MTF_TURBO_SPEED {args.speed}")
    game.command(f"set MTF_TURBO {'on' if args.speed > 1 else 'off'}")
    while time.time() - t0 < args.seconds and game.alive():
        ball, me, rival = locate(game)
        if ball and me:
            print(f"{time.time() - t0:.0f} s: in a match", flush=True)
            # players are looked for again now and then: the heap block of one can be reused between games
            why = rally(game, ball, me, rival, args.win, game.now() + 45)
            print(f"{time.time() - t0:.0f} s: {why}, games and points {list(game.read(SCORE, 4))}", flush=True)
        else:
            for _ in range(2):  # through a screen, or a serve: the toss and the hit
                game.press("A 5")
                game.wait(0.55)
    return 0


if __name__ == "__main__":
    sys.exit(main())
