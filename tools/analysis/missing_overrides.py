"""List the SDK functions the game imports that no HOST_OVERRIDE replaces yet, grouped by nn:: namespace.

Why: every console service the game reaches stops the run (tools/run/boot.py names the one it hit). Many of those calls
can be seen coming: this lists what main and the engine import from the SDK without a replacement, so a namespace can
be taken as one task (nn::hid, nn::account...). Not every entry needs one: plain library code (containers, math,
nn::util) runs fine as lifted SDK code; only what talks to a service does. The fix-sdk-call skill says how to tell.

--reach tells it for each listed function from the lifted SDK (build/generated-*/sdk, recomp/gen.py): it follows the
direct calls and the SDK's calls through its own PLT stubs (plt.py: to the symbol the stub's slot names), stops at the
functions a HOST_OVERRIDE replaces, and says whether an IPC SVC is reached (SendSyncRequest and its kin,
ConnectToNamedPort: a console service, which the run cannot answer) and by which path. Other indirect calls
(rt_dispatch: virtual calls, function pointers) are not followed: a function with some and no IPC is "library, unsure".
The other SVCs (waits, locks, memory) are the runtime kernel's and count as library. A call to a function that never
returns (nn::diag's aborts) ends its path: the lifter carries on after it into the next function's code (a tail call
to the return address), which is not a call the function makes.

Usage: uv run tools/analysis/missing_overrides.py [--modules build/modules-327680] [--ns hid] [--all] [--reach]
"""

import argparse
import collections
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "recomp"))

from nso import Nso  # noqa: E402

sys.path.insert(0, str(ROOT / "tools" / "analysis"))
from plt import stubs  # noqa: E402

# the name may be split into adjacent literals over several lines: HOST_OVERRIDE("_ZN...a" "b", fn)
OVERRIDE = re.compile(r'HOST_OVERRIDE\(\s*((?:"[^"]*"\s*)+),')
PIECE = re.compile(r'"([^"]*)"')
MACRO = re.compile(r"HOST_OVERRIDE\(\s*([A-Z_][A-Z0-9_]*)\s*,")
DEFINE = re.compile(r'#define\s+([A-Z_][A-Z0-9_]*)\s+"(_Z[^"]+)"')


def overridden() -> set[str]:
    names, defines, used = set(), {}, set()
    for p in [*(ROOT / "runtime").rglob("*.c"), *(ROOT / "runtime").rglob("*.h")]:
        text = p.read_text(errors="replace")
        names.update("".join(PIECE.findall(m)) for m in OVERRIDE.findall(text))
        used.update(MACRO.findall(text))  # HOST_OVERRIDE(S_OPEN_FILE, ...) with #define S_OPEN_FILE "_ZN..."
        defines.update(DEFINE.findall(text))
    return names | {defines[m] for m in used if m in defines}


def namespace(sym: str) -> str:
    s = sym.replace("_ZNK", "_ZN", 1)
    m = re.match(r"_ZN2nn(\d+)", s)
    if not m:
        return "(not nn::)"
    n = int(m.group(1))
    return "nn::" + s[m.end() : m.end() + n]


# The SVCs that send a message to a service or open one (Horizon's numbering, switchbrew's SVC page).
IPC_SVCS = {
    0x1F: "ConnectToNamedPort",
    0x21: "SendSyncRequest",
    0x22: "SendSyncRequestWithUserBuffer",
    0x23: "SendAsyncRequestWithUserBuffer",
}
FUNC = re.compile(r"^void f_([0-9a-f]+)\(Cpu \*c\) \{$", re.M)
CALL = re.compile(r"\bf_([0-9a-f]+)\(c\)")
SVC = re.compile(r"\brt_svc\(c, (\w+),")
RETURN_TO = re.compile(r"x30 = 0x([0-9a-f]+)ull;[^\n]*?\bf_([0-9a-f]+)\(c\);")
NORETURN = re.compile(r"^_ZN2nn4diag6detail\d*\w*Abort")


def call_graph(gen: Path) -> dict[int, tuple[set[int], set[int], int, dict[int, set[int]]]]:
    """Each lifted function of a module: its direct callees, the SVCs it makes, its indirect calls, and for each
    callee the return addresses its calls come back to (a tail call there only follows on if the callee returns)."""
    graph = {}
    for chunk in sorted(gen.glob("*.c")):
        text = chunk.read_text(errors="replace")
        starts = [(m.start(), int(m.group(1), 16)) for m in FUNC.finditer(text)]
        for k, (at, addr) in enumerate(starts):
            body = text[at : starts[k + 1][0] if k + 1 < len(starts) else len(text)]
            callees = {int(x, 16) for x in CALL.findall(body[body.index("{") :])} - {addr}
            back: dict[int, set[int]] = collections.defaultdict(set)
            for ret, callee in RETURN_TO.findall(body):
                back[int(callee, 16)].add(int(ret, 16))
            graph[addr] = (callees, {int(x, 0) for x in SVC.findall(body)}, body.count("rt_dispatch(c)"), back)
    return graph


def reach(graph, start: int, stops: set[int], noreturn: set[int]) -> tuple[list[int] | None, list[int], int]:
    """(the call path to an IPC SVC, [], its number) or (None, the functions with indirect calls met, 0), not going
    into the stops nor past a call that does not return."""
    parent, todo, indirect = {start: None}, [start], []
    while todo:
        f = todo.pop(0)
        callees, svcs, ind, back = graph.get(f, (set(), set(), 0, {}))
        dead = set().union(*(back[g] for g in back if g in noreturn))  # the code after an abort: not reached
        callees = callees - dead
        if ind:
            indirect.append(f)
        ipc = sorted(svcs & IPC_SVCS.keys())
        if ipc:
            path = [f]
            while parent[path[-1]] is not None:
                path.append(parent[path[-1]])
            return path[::-1], indirect, ipc[0]
        for g in sorted(callees):
            if g not in parent and g not in stops and g not in noreturn:
                parent[g] = f
                todo.append(g)
    return None, indirect, 0


def demangle(names: list[str]) -> list[str]:
    tool = shutil.which("c++filt") or shutil.which("llvm-cxxfilt")
    if not tool or not names:
        return names
    out = subprocess.run([tool], input="\n".join(names), capture_output=True, text=True).stdout.splitlines()
    return out if len(out) == len(names) else names


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--modules", type=Path, default=None, help="default: the newest build/modules-*")
    ap.add_argument("--ns", help="only this namespace, e.g. hid or account")
    ap.add_argument("--all", action="store_true", help="list every function, not only the counts")
    ap.add_argument("--reach", action="store_true", help="say for each listed function whether it reaches a service")
    args = ap.parse_args()
    mods = args.modules or max((ROOT / "build").glob("modules-*"), default=None)
    if not mods or not mods.is_dir():
        sys.exit("no build/modules-*: run `uv run tools/setup.py <your dump folder>` first")
    sdk = Nso(str(mods / "sdk"))
    sdk_exports = {s[0] for s in sdk.exports()}
    done = overridden()
    graph, at, stops, names_at, noreturn = {}, {}, set(), {}, set()
    if args.reach:
        gen = ROOT / "build" / f"generated-{mods.name.removeprefix('modules-')}" / "sdk"
        manifest = gen / "manifest.json"
        if not manifest.is_file():
            sys.exit(f"no {gen}: lift the modules first (uv run python recomp/gen.py --exefs {mods})")
        base = int(json.loads(manifest.read_text())["base"], 16)
        graph = call_graph(gen)
        for name, _info, _shndx, value, _size in sdk.exports():
            if value:
                at[name] = base + value
                names_at.setdefault(base + value, name)
        stops = {at[n] for n in done if n in at}
        for pc, name in stubs(sdk).items():  # the SDK's own PLT stubs: a call to the symbol, not an indirect call
            stub = base + pc
            if name in done:
                stops.add(stub)
            graph[stub] = ({at[name]} if name in at else set(), set(), 0, {})
            if NORETURN.match(name):
                noreturn.add(stub)
        noreturn |= {a for n, a in at.items() if NORETURN.match(n)}
    missing: dict[str, set[str]] = collections.defaultdict(set)
    total = collections.Counter()
    for m in ("main", "basic"):
        for s in Nso(str(mods / m)).imports():
            name = s[0]
            if name not in sdk_exports:
                continue
            ns = namespace(name)
            total[ns] += 1
            if name not in done:
                missing[ns].add(name)
    for ns in sorted(missing, key=lambda k: -len(missing[k])):
        if args.ns and ns != f"nn::{args.ns}":
            continue
        print(f"{ns:24} {len(missing[ns]):4} of {total[ns]:4} imports without a replacement")
        if args.all or args.ns:
            names = sorted(missing[ns])
            for mangled, nice in zip(names, demangle(names)):
                print(f"    {nice}\n        {mangled}")
                if args.reach and mangled in at:
                    path, indirect, svc = reach(graph, at[mangled], stops, noreturn)
                    if path:
                        hops = demangle([names_at.get(f, f"sdk+{f - base:#x}") for f in path])
                        print(
                            f"        SERVICE: reaches {IPC_SVCS[svc]} through "
                            + " -> ".join(re.sub(r"\(.*", "", h) for h in hops)
                        )
                    elif indirect:
                        where = demangle([names_at.get(f, f"sdk+{f - base:#x}") for f in indirect[:4]])
                        more = f" and {len(indirect) - 4} more" if len(indirect) > 4 else ""
                        print(
                            "        library, unsure: indirect calls in "
                            + ", ".join(re.sub(r"\(.*", "", w) for w in where)
                            + more
                        )
                    else:
                        print("        library")
    return 0


if __name__ == "__main__":
    sys.exit(main())
