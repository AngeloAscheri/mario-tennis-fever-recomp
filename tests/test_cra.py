"""tools/cra.py reads the archive 42 the way the engine does, checked on synthetic data: no byte of the game.

The key words, the variant table and the tables of contents and sums are made up here; the decryption is compared
with a slow reference written from the description in cra.py's docstring, one 16-byte block at a time.
"""

import random
import struct
from compression import zstd

import pytest

import cra

M32, M64 = 0xFFFFFFFF, (1 << 64) - 1


def crc_ref(acc: int, word: int, poly: int) -> int:
    for byte in word.to_bytes(8, "little"):
        acc ^= byte
        for _ in range(8):
            acc = (acc >> 1) ^ (poly if acc & 1 else 0)
    return acc


def decrypt_ref(data: bytes, key: int, variant: int) -> tuple[bytes, int]:
    poly = 0x82F63B78 if variant >= 4 else 0xEDB88320
    m = 1 | ((((key & ~1) ^ cra.MULTIPLIER[variant]) & M32) << 32)
    out, total = bytearray(), 0
    for i in range(0, len(data), 16):
        w = struct.unpack_from("<QQ", data, i)
        s, o = (w[1], w[0]) if variant & 2 else (w[0], w[1])
        t = (m * crc_ref(key, s, poly)) & M64
        s2, o2 = (t ^ ~(s << 32)) & M64, o ^ (t >> 3)
        total = (total + o2) & M64
        out += struct.pack("<QQ", *((o2, s2) if variant & 1 else (s2, o2)))
    return bytes(out), ((total >> 32) ^ total) & M32


@pytest.mark.parametrize("variant", range(8))
def test_decrypt_matches_the_reference_in_every_variant(variant):
    rng = random.Random(variant)
    data = rng.randbytes(16 * 37)
    key = rng.getrandbits(32)
    assert cra.decrypt(data, key, variant) == decrypt_ref(data, key, variant)


def test_name_bits_take_up_to_four_characters_before_a_dot_or_underscore():
    assert cra.name_bits("movie/title/titlemovie_en.webm") == int.from_bytes(b"titl", "big")
    assert cra.name_bits("msg/i18n_eu/msg_kernel.dat") == int.from_bytes(b"msg", "big")
    assert cra.name_bits("vibs.narc") == int.from_bytes(b"vibs", "big")
    assert cra.name_bits("dir/.hidden") == 0


def engine(**kw) -> cra.Engine:
    base = dict(img=b"", relative={}, count=0, toc=0, sums=0, ext=0, variants=bytes([0, 25, 52, 77, 104, 129, 156, 180]),
                words=(0x1111222233334444, 0x5555666677778888, 0x99990000AAAABBBB, 0xCCCCDDDDEEEEFFFF), mix=0x12345678)  # fmt: skip
    base.update(kw)
    return cra.Engine(**base)


def test_the_readers_stack_values_cancel_out_of_the_key():
    # The engine adds the same 32-bit value D (from stack slots and a counter) to the size in both halves of the key;
    # the CRC is linear, so any D gives the key of D = 0, which is what cra.Engine.key computes.
    e, rng = engine(), random.Random(1)
    a, b, c, d = e.words
    for _ in range(20):
        n, nb, dd = rng.getrandbits(24), rng.getrandbits(32), rng.getrandbits(32)
        left = cra.crc_word(cra.CRC32, cra.crc_word(cra.CRC32, ~(n + dd) & M32, a), b)
        right = cra.crc_word(cra.CRC32, cra.crc_word(cra.CRC32, ((n + dd) & M32) ^ nb, d), c)
        name = "x/" + nb.to_bytes(4, "big").decode("latin-1")
        if any(ch in name[2:] for ch in "._/") or "\0" in name:
            continue
        assert left ^ right ^ e.mix == e.key(n, name)


def test_variant_reads_the_jump_table_by_key():
    e = engine(variants=bytes([104, 0, 180, 25, 52, 156, 77, 129]))
    assert [e.variant(k) for k in range(8)] == [4, 0, 7, 1, 2, 6, 3, 5]


def encode(chars: bytes, j: int) -> bytes:
    return bytes((j - ch) & 0x7F for ch in chars)


def build_archive(tmp_path, files: list[tuple[str, int, int, int, bytes]]):
    """An engine image with a table of contents for files given as (suffix, back reference, shared prefix length,
    extension index, data), the extension strings and the sums, and an archive file holding random 'ciphertext'."""
    rng = random.Random(7)
    n = len(files)
    toc, exts = 0x100, [b".narc", b".webm"]
    img = bytearray(0x8000)
    ext_strings, ext_table = 0x6000, 0x7000
    relative = {}
    p = ext_strings
    for k, s in enumerate(exts):
        img[p : p + len(s) + 1] = encode(s, k) + b"\0"
        relative[ext_table + 8 * k] = p
        p += len(s) + 1
    records, at, offset, archive = [], toc + 2 * n, 0, bytearray()
    for i, (suffix, back, shared, ext, size) in enumerate(files):
        rec = struct.pack("<HBbI", back, shared, ext, size ^ cra.SIZE_MASK)
        rec += struct.pack("<Q", (offset ^ cra.OFFSET_MASK) | (0xAB << 40))[:5] + encode(suffix, i) + b"\0"
        struct.pack_into("<h", img, toc + 2 * i, at - (toc + 18 * i + 2 * n))
        img[at : at + len(rec)] = rec
        at += len(rec)
        padded = (size + 15) & ~15
        archive += rng.randbytes(padded)
        records.append((offset, size))
        offset += padded
    sums = 0x5000
    e = engine(img=bytes(img), relative=relative, count=n, toc=toc, sums=sums, ext=ext_table)
    arc = cra.Archive.__new__(cra.Archive)  # names only: no file yet
    arc.path, arc.e = tmp_path / "42", e
    plain = []
    for i in range(n):
        entry = arc._entry(i)
        key = e.key(entry.size, entry.name)
        off, size = records[i]
        data, total = decrypt_ref(bytes(archive[off : off + ((size + 15) & ~15)]), key, e.variant(key))
        struct.pack_into("<I", img, sums + 4 * i, total)
        plain.append(data[:size])
    e.img = bytes(img)
    (tmp_path / "42").write_bytes(archive)
    return cra.Archive(tmp_path / "42", e), plain


def test_names_offsets_and_contents(tmp_path):
    arc, plain = build_archive(tmp_path, [
        (b"model/chr/$_rig", 0, 0, 0, 0x40),     # '$' repeats the previous directory: model/chr/chr_rig.narc
        (b"mario_rig", 1, 10, 0, 0x23),         # model/chr/ shared with entry 0: model/chr/mario_rig.narc
        (b"title", 1, 6, 1, 0x30),              # model/ through entry 1 and on to entry 0: model/title.webm
    ])  # fmt: skip
    assert [e.name for e in arc.entries] == ["model/chr/chr_rig.narc", "model/chr/mario_rig.narc", "model/title.webm"]
    assert [e.size for e in arc.entries] == [0x40, 0x23, 0x30]
    assert [e.offset for e in arc.entries] == [0, 0x40, 0x70]
    for e, want in zip(arc.entries, plain):
        assert arc.read(e) == want


def test_a_wrong_sum_is_refused(tmp_path):
    arc, _ = build_archive(tmp_path, [(b"a", 0, 0, -1, 0x20)])
    img = bytearray(arc.e.img)
    img[arc.e.sums] ^= 1
    arc.e.img = bytes(img)
    with pytest.raises(ValueError, match="sum"):
        arc.read(arc.entries[0])


def test_narc_members_unwrap_z_and_bare_frames():
    members = [b"first member", b"second, raw", b"third" * 50]
    stored = [b"Z\0\0\0" + struct.pack("<I", len(members[0])) + zstd.compress(members[0]), members[1],
              zstd.compress(members[2])]  # fmt: skip
    gmif, fat, pos = b"", b"", 0
    for s in stored:
        fat += struct.pack("<II", pos, pos + len(s))
        gmif += s
        pos += len(s)
    btaf = b"BTAF" + struct.pack("<II", 12 + len(fat), len(stored)) + fat
    gmif = b"GMIF" + struct.pack("<I", 8 + len(gmif)) + gmif
    head = b"NARC\xfe\xff\0\x01" + struct.pack("<IHH", 16 + len(btaf) + len(gmif), 16, 2)
    assert [m for _, m in cra.narc_members(head + btaf + gmif)] == members


def z_member(data: bytes) -> bytes:
    return struct.pack("<II", 0x5A, len(data)) + zstd.compress(data)


def lz4_member(data: bytes) -> bytes:
    import lz4.block

    return struct.pack("<II", 0x94, len(data)) + lz4.block.compress(data, store_size=False)


def deflate_member(data: bytes) -> bytes:
    import zlib

    packer = zlib.compressobj(9, zlib.DEFLATED, -15)
    return b"\x30" + len(data).to_bytes(4, "big") + bytes(11) + packer.compress(data) + packer.flush()


def test_unwrap_opens_the_lz4_and_deflate_wrappers():
    data = b"BNSH\0\0\0\0" + bytes(range(256)) * 9 + b"tail"
    assert cra.unwrap(lz4_member(data)) == data
    assert cra.unwrap(deflate_member(data)) == data
    other = b"0123456789abcdef: a member that only starts with the tag"
    assert cra.unwrap(other) == other
    with pytest.raises(ValueError):
        cra.unwrap(struct.pack("<II", 0x94, len(data) + 1) + lz4_member(data)[8:])


def test_unwrap_joins_the_pieces_of_an_mmmm_wrapper():
    parts = [b"SARC" + bytes(range(200)), b"second piece " * 40, b"x" * 77]
    pieces = [z_member(parts[0]), lz4_member(parts[1]), z_member(parts[2])]
    head = b"MMMM" + struct.pack("<II", sum(map(len, parts)), len(pieces)) + b"".join(struct.pack("<I", len(p)) for p in pieces)
    body = bytearray(head + bytes(-len(head) % 16))
    for piece in pieces:
        body += piece + bytes(-len(piece) % 16)
    assert cra.unwrap(bytes(body)) == b"".join(parts)
    with pytest.raises(ValueError):
        cra.unwrap(bytes(body[:4]) + struct.pack("<I", 1) + bytes(body[8:]))


def test_code_constants_reads_move_wide_chains_and_page_addresses():
    def movz(rd, imm, hw, sf=1):
        return (sf << 31) | (2 << 29) | (0x25 << 23) | (hw << 21) | (imm << 5) | rd

    def movk(rd, imm, hw, sf=1):
        return (sf << 31) | (3 << 29) | (0x25 << 23) | (hw << 21) | (imm << 5) | rd

    def adrp(rd, pages):
        return (1 << 31) | ((pages & 3) << 29) | (0x10 << 24) | (((pages >> 2) & 0x7FFFF) << 5) | rd

    def add(rd, rn, imm):
        return (1 << 31) | (0x22 << 23) | (imm << 10) | (rn << 5) | rd

    words = [movz(12, 0x4444, 0), movk(12, 0x3333, 1), movk(12, 0x2222, 2), movk(12, 0x1111, 3),
             adrp(9, 3), add(9, 9, 0x123), add(9, 9, 0x10), movz(8, 0x21DF, 0)]  # fmt: skip
    img = b"".join(struct.pack("<I", w) for w in words)
    chains, targets, lone = cra.code_constants(img, 0, len(img))
    assert chains == [0x1111222233334444]
    assert targets == [0x3123]  # the second ADD is not an address: the page was consumed
    assert lone == [0x4444, 0x21DF]
