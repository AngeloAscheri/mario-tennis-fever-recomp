"""Read the RomFS archive `42` (magic `CRA.`): list its files and write them decrypted, from the user's own dump.

Tennis keeps its whole RomFS in one encrypted file, `42`. The table of contents is not in the archive but in the engine
`basic`'s read-only data, and each file is encrypted with a key made from its size and the start of its name. Learned
from the engine's own reader (update 327680, addresses in `basic`; the base game's in FUNCTIONS), measured against what
the game decrypted in a traced run (docs/research.md, "The RomFS archive 42"):

- 0x7001f97aa0 builds an entry's path; 0x7001f9d400 reads an entry for the decoder (offset and size from the table);
  0x7001f96620 decrypts what was read and checks it against the entry's stored sum.
- Table of contents: N records of variable length, the start of record i at TOC + s16[i] + 18 * i + 2 * N (s16[] at
  TOC). A record: u16 back-reference, u8 shared-prefix length, s8 extension index, u32 size ^ 0xff00ff00, the low 5
  bytes of a u64 at +8 the offset ^ 0xff00ff00ff, then from +0xd the rest of the name up to a 0 byte. A name is the
  shared prefix (taken through the chain of back-referenced records), this record's characters and the extension
  (a string of the engine's .data); each character c of record (or extension) j is stored as (j - c) & 0x7f. A '$'
  repeats the name of the previous directory.
- Key of a file of n bytes whose name (after the last '/', up to the first '.' or '_') starts with up to four
  characters b (big end first): K = crc(crc(~n, A), B) ^ crc(crc(n ^ b, D), C) ^ X, crc being the CPU's CRC32 of one
  8-byte word without the usual inversions; A, B, C, D (8-byte words) and X are read from the engine's code here,
  never written in this file. The reader mixes stack values and a counter into both halves, which cancel.
- Data in 16-byte blocks (a, b) of u64: a variant v = VARIANTS[K & 7] (a table of the engine) picks the CRC (CRC32C
  when v >= 4), which word goes through it (s: a if bit 1 is clear) and whether the pair is stored swapped (bit 0).
  With t = M * crc(K, s) (64 bits, M = 1 | ((K & ~1) ^ MULTIPLIER[v]) << 32): s' = t ^ ~(s << 32), o' = o ^ (t >> 3).
  A file not a multiple of 16 bytes is decrypted with its whole last block (entries start 16-aligned). The sum of every
  o', folded to 32 bits (high ^ low), equals the entry's u32 in the engine's table of sums.

Every file decrypts whole with its sum matching, streamed ones (`.bfstm`, `.webm`) included, though the game reads
those in pieces. Each version's `42` is complete (8,547 files in the base game, 8,672 in 327680).

Usage: uv run tools/cra.py list [--romfs DIR] [--modules DIR]
       uv run tools/cra.py extract REGEX [--out build/romfs-<version>]   writes the matching files, decrypted
Defaults come from build/game.json (tools/setup.py).
"""

import argparse
import json
import re
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "recomp"))
from nso import R_AARCH64_RELATIVE, Nso  # noqa: E402
import versions  # noqa: E402

# Offsets in `basic` of the engine's decoder, its read job and its path builder, per version (versions.py names).
FUNCTIONS = {
    "327680": (0x1196620, 0x119D400, 0x1197AA0),
    "base": (0x1122320, 0x1129100, 0x11237A0),
}
VARIANT_CASES = 8  # entries of the decoder's jump table, indexed by key & 7
MULTIPLIER = (0x11111111, 0x22222223, 0x33333333, 0x44444445, 0x55555555, 0x66666667, 0x77777777, 0x88888889)
SIZE_MASK, OFFSET_MASK = 0xFF00FF00, 0xFF00FF00FF
M32, M64 = 0xFFFFFFFF, (1 << 64) - 1


def _crc_table(poly: int) -> np.ndarray:
    t = np.zeros(256, np.uint32)
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ (poly if c & 1 else 0)
        t[i] = c
    return t


CRC32, CRC32C = _crc_table(0xEDB88320), _crc_table(0x82F63B78)


def crc_word(table: np.ndarray, acc: int, word: int) -> int:
    """The CPU's CRC32X/CRC32CX: acc updated with the 8 bytes of word, low byte first, no inversion."""
    for i in range(8):
        acc = int(table[(acc ^ (word >> (8 * i))) & 0xFF]) ^ (acc >> 8)
    return acc & M32


# ---- reading the engine's code (only what the three functions use: move-wide chains and ADRP + ADD)


def code_constants(img: bytes, start: int, length: int) -> tuple[list[int], list[int], list[int]]:
    """(MOVZ/MOVK chains' final values, ADRP+ADD targets, lone MOVZ values) in [start, start+length), in order."""
    chains, order, adrp, targets, lone = {}, [], {}, [], []
    for a in range(start, start + length, 4):
        w = struct.unpack_from("<I", img, a)[0]
        if (w & 0x1F800000) == 0x12800000:  # move wide immediate
            opc, hw, imm, rd = (w >> 29) & 3, (w >> 21) & 3, (w >> 5) & 0xFFFF, w & 31
            if opc == 2:  # MOVZ
                chains[rd] = [imm << (16 * hw), False]
                order.append(chains[rd])
                lone.append(imm << (16 * hw))
            elif opc == 3 and rd in chains:  # MOVK
                chains[rd][0] = (chains[rd][0] & ~(0xFFFF << (16 * hw))) | (imm << (16 * hw))
                chains[rd][1] = True
        elif (w & 0x9F000000) == 0x90000000:  # ADRP
            imm = ((w >> 5) & 0x7FFFF) << 2 | ((w >> 29) & 3)
            imm -= (1 << 21) if imm >> 20 else 0
            adrp[w & 31] = (a & ~0xFFF) + (imm << 12)
        elif (w & 0xFF800000) == 0x91000000:  # ADD (immediate), 64-bit
            sh, imm12, rn = (w >> 22) & 1, (w >> 10) & 0xFFF, (w >> 5) & 31
            if rn in adrp:  # the page register is consumed: a later ADD to it is not an address
                targets.append(adrp.pop(rn) + (imm12 << (12 * sh)))
    return [c[0] for c in order if c[1]], targets, lone


@dataclass
class Engine:
    """What the archive needs from `basic`: its image, the table offsets and the key words."""

    img: bytes
    relative: dict  # .data word offset -> target, from the module's RELATIVE relocations
    count: int
    toc: int
    sums: int
    ext: int
    variants: bytes
    words: tuple  # A, B, C (decoder), D (read job)
    mix: int

    @classmethod
    def load(cls, basic: Path, version: str) -> "Engine":
        if version not in FUNCTIONS:
            raise ValueError(f"no archive layout for version {version} (known: {', '.join(FUNCTIONS)})")
        nso = Nso(basic)
        img = bytes(nso.image)
        dec, job, names = FUNCTIONS[version]
        d_chains, d_targets, _ = code_constants(img, dec, 0x400)
        j_chains, j_targets, _ = code_constants(img, job, 0x300)
        _, n_targets, n_lone = code_constants(img, names, 0x200)
        # decoder: the read job's address, then the variant table; chains A, B, C, then the 32-bit mix
        # read job: the table of contents, then the sums; its last chain is D. Path builder: count - 1, its first MOVZ.
        toc, sums = j_targets[0], j_targets[1]
        if n_targets[0] != toc or d_targets[0] != job:
            raise ValueError(f"basic does not hold the archive reader of version {version} where expected")
        variants = img[d_targets[1] : d_targets[1] + VARIANT_CASES]
        relative = {r[0]: r[3] for r in nso.relocs if r[1] == R_AARCH64_RELATIVE}
        return cls(img, relative, n_lone[0] + 1, toc, sums, n_targets[1], variants,
                   (d_chains[0], d_chains[1], d_chains[2], j_chains[-1]), d_chains[3] & M32)  # fmt: skip

    def variant(self, key: int) -> int:
        """The decoder's case for this key: its jump table holds case offsets / 4, cases 0x64 or 0x6c bytes apart."""
        steps = sorted(set(self.variants))
        return steps.index(self.variants[key & 7])

    def key(self, size: int, name: str) -> int:
        a, b, c, d = self.words
        left = crc_word(CRC32, crc_word(CRC32, ~size & M32, a), b)
        right = crc_word(CRC32, crc_word(CRC32, (size ^ name_bits(name)) & M32, d), c)
        return left ^ right ^ self.mix


def name_bits(path: str) -> int:
    """Up to four characters of the file name, from after the last '/' to the first '.' or '_', big end first."""
    base = re.split(r"[._]", path.rsplit("/", 1)[-1], maxsplit=1)[0][:4]
    return int.from_bytes(base.encode("latin-1"), "big") if base else 0


def decrypt(data: bytes, key: int, variant: int) -> tuple[bytes, int]:
    """Blocks of 16 bytes (len(data) a multiple of 16) decrypted, and the 32-bit sum the engine checks."""
    table = CRC32C if variant >= 4 else CRC32
    src, swap = (variant >> 1) & 1, variant & 1
    m = np.uint64(1 | ((((key & 0xFFFFFFFE) ^ MULTIPLIER[variant]) & M32) << 32))
    w = np.frombuffer(data, np.uint64).reshape(-1, 2)
    s, o = w[:, src], w[:, 1 - src]
    c = np.full(len(s), key, np.uint32)
    for i in range(8):
        byte = ((s >> np.uint64(8 * i)) & np.uint64(0xFF)).astype(np.uint32)
        c = table[(c ^ byte) & 0xFF] ^ (c >> np.uint32(8))
    t = c.astype(np.uint64) * m
    s2, o2 = t ^ ~(s << np.uint64(32)), o ^ (t >> np.uint64(3))
    out = np.empty_like(w)
    out[:, 0], out[:, 1] = (o2, s2) if swap else (s2, o2)
    total = int(o2.sum(dtype=np.uint64))
    return out.tobytes(), ((total >> 32) ^ total) & M32


def narc_members(data: bytes):
    """(index, bytes) of each member of a NARC package (BTAF: begin and end of each member in GMIF), unpacked: most
    are a 'Z' wrapper (u32 0x5a, u32 unpacked size, a Zstandard frame), some a bare Zstandard frame or an LZ4 block
    (unwrap)."""
    hsz, nsec = struct.unpack_from("<HH", data, 12)
    sec, p = {}, hsz
    for _ in range(nsec):
        sec[data[p : p + 4]], p = p, p + struct.unpack_from("<I", data, p + 4)[0]
    fat, gmif = sec[b"BTAF"], sec[b"GMIF"] + 8
    for k in range(struct.unpack_from("<I", data, fat + 8)[0]):
        begin, end = struct.unpack_from("<II", data, fat + 12 + 8 * k)
        yield k, unwrap(data[gmif + begin : gmif + end])


def unwrap(m: bytes) -> bytes:
    """A member or file unpacked: a bare Zstandard frame; a 'Z' wrapper (u32 0x5a, u32 unpacked size, a Zstandard
    frame); a 0x94 wrapper (u32 0x94, u32 unpacked size, one LZ4 block), which 975 NARC members of 327680 use, among
    them the shader packages shader/grass, shader/audience and shader/blendshape; or an MMMM wrapper (effects .nptl and
    layouts): u32 unpacked size, u32 count n, n u32 piece sizes, then the n pieces from the next 16-byte boundary, each
    a Z or 0x94 wrapper starting 16-aligned, unpacked back to back; or a 0x30 wrapper (u8 0x30, u32 unpacked size big
    end first, zeros to 16 bytes, raw Deflate), which models use for their FRES, FSHA and BNTX. The shaders of the last
    three were missing from the setup's translation (docs/research.md, "Shader programs the archive does not hold").
    Anything else as it is."""
    from compression import zstd

    if m[:4] == b"\x28\xb5\x2f\xfd":
        return zstd.decompress(m)
    if m[:1] == b"\x30" and len(m) > 16 and not any(m[5:16]):
        import zlib

        out = zlib.decompress(m[16:], -15)
        if len(out) != int.from_bytes(m[1:5], "big"):
            raise ValueError("a 0x30 member unpacked to another size than it says")
        return out
    if m[:4] == b"MMMM":
        size, n = struct.unpack_from("<II", m, 4)
        at, parts = (12 + 4 * n + 15) & ~15, []
        for piece in struct.unpack_from(f"<{n}I", m, 12):
            parts.append(unwrap(m[at : at + piece]))
            at = (at + piece + 15) & ~15
        out = b"".join(parts)
        if len(out) != size or at < len(m) - 15:
            raise ValueError("an MMMM wrapper unpacked to another size than it says")
        return out
    if m[:4] in (b"Z\0\0\0", b"\x94\0\0\0"):
        size = struct.unpack_from("<I", m, 4)[0]
        if m[0] == 0x5A:
            out = zstd.decompress(m[8:])
        else:
            import lz4.block

            out = lz4.block.decompress(m[8:], uncompressed_size=size)
        if len(out) != size:
            raise ValueError(f"a {m[0]:#x} member unpacked to another size than it says")
        return out
    return m


@dataclass(frozen=True)
class Entry:
    index: int
    name: str
    offset: int
    size: int


class Archive:
    def __init__(self, path: Path, engine: Engine):
        self.path, self.e = Path(path), engine
        self.entries = [self._entry(i) for i in range(engine.count)]

    def _record(self, i: int) -> int:
        e = self.e
        return e.toc + struct.unpack_from("<h", e.img, e.toc + 2 * i)[0] + 18 * i + 2 * e.count

    def _suffix(self, rec: int) -> bytes:
        end = self.e.img.index(0, rec + 0xD)
        return self.e.img[rec + 0xD : end]

    def _raw_name(self, i: int) -> bytes:
        img, rec = self.e.img, self._record(i)
        rem = img[rec + 2]
        buf = bytearray(rem)
        ref = i - struct.unpack_from("<H", img, rec)[0]
        while rem:
            r = self._record(ref)
            keep = min(rem, img[r + 2])
            for j, ch in enumerate(self._suffix(r)[: rem - keep]):
                buf[keep + j] = (ref - ch) & 0x7F
            rem, ref = keep, ref - struct.unpack_from("<H", img, r)[0]
        buf += bytes((i - ch) & 0x7F for ch in self._suffix(rec))
        ext = struct.unpack_from("<b", img, rec + 3)[0]
        if ext >= 0:
            p = self.e.relative[self.e.ext + 8 * ext]
            while img[p]:
                buf.append((ext - img[p]) & 0x7F)
                p += 1
        return bytes(buf)

    def _entry(self, i: int) -> Entry:
        out, prev, last = bytearray(), 0, 0
        for ch in self._raw_name(i):
            if ch == 0x24:  # '$': the previous directory's name
                start = prev + (1 if out[prev : prev + 1] == b"/" else 0)
                out += out[start:last]
            elif ch == 0x2F:
                prev, last = last, len(out)
                out.append(ch)
            else:
                out.append(ch)
        rec = self._record(i)
        size = struct.unpack_from("<I", self.e.img, rec + 4)[0] ^ SIZE_MASK
        offset = (struct.unpack_from("<Q", self.e.img, rec + 8)[0] & 0xFFFFFFFFFF) ^ OFFSET_MASK
        return Entry(i, out.decode("latin-1"), offset, size)

    def read(self, entry: Entry, f=None) -> bytes:
        """The entry decrypted; ValueError when its sum does not match the engine's."""
        own = f is None
        f = f or self.path.open("rb")
        try:
            f.seek(entry.offset)
            data = f.read((entry.size + 15) & ~15)
        finally:
            if own:
                f.close()
        if len(data) & 15:
            raise ValueError(f"{entry.name}: the archive ends inside the entry")
        key = self.e.key(entry.size, entry.name)
        plain, total = decrypt(data, key, self.e.variant(key))
        if total != struct.unpack_from("<I", self.e.img, self.e.sums + 4 * entry.index)[0]:
            raise ValueError(f"{entry.name}: its sum does not match the engine's")
        return plain[: entry.size]


def open_dump(romfs: Path | None = None, modules: Path | None = None) -> Archive:
    """The archive of the dump tools/setup.py recorded in build/game.json, unless romfs and modules are given."""
    game = json.loads((ROOT / "build/game.json").read_text()) if (ROOT / "build/game.json").is_file() else {}
    romfs = Path(romfs or game["romfs"])
    modules = Path(modules or game["modules"])
    version = versions.detect(modules).name
    arc = Archive(romfs / "42" if romfs.is_dir() else romfs, Engine.load(modules / "basic", version))
    arc.version = version
    return arc


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("command", choices=("list", "extract"))
    ap.add_argument("pattern", nargs="?", default="", help="extract: regex over the paths")
    ap.add_argument("--romfs", type=Path, help="the romfs/ folder or the 42 file (default: build/game.json)")
    ap.add_argument("--modules", type=Path, help="the folder with basic (default: build/game.json)")
    ap.add_argument("--out", type=Path, help="extract: default build/romfs-<version>")
    args = ap.parse_args()
    arc = open_dump(args.romfs, args.modules)
    if args.command == "list":
        for e in arc.entries:
            print(f"{e.index:5} {e.size:11} {e.name}")
        return 0
    out = args.out or ROOT / f"build/romfs-{arc.version}"
    rx, done, refused = re.compile(args.pattern), 0, []
    with arc.path.open("rb") as f:
        for e in arc.entries:
            if not rx.search(e.name) or not e.size:
                continue
            try:
                data = arc.read(e, f)
            except ValueError as err:
                refused.append(str(err))
                continue
            p = out / e.name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(data)
            done += 1
    print(f"{done} files into {out}" + (f"; {len(refused)} refused, as {refused[0]}" if refused else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
