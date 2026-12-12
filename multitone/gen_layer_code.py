"""Compile the DigiRust for Multitone layer (multitone/csrc) into multitone/layer_code.json.

    PYTHONPATH=<dn2-wishes>/src python3 multitone/gen_layer_code.py --registry DIR [--check]

Needs an m68k GCC (m68k-linux-gnu-gcc) and dn2-wishes' `dnfw` package (github.com/w0ts/dn2-wishes, src/dnfw: the C
build for the DN2's ColdFire, with its checks: no scale-8 addressing, no FPU instructions) and a copy of the
Multitone registry (github.com/w0ts/multitone, registry/) holding line 6. The patchers never run this: they read
the recipe build_layer.py makes from the committed layer_code.json. --check writes nothing and exits 0 only if the
committed file is what the sources compile to now.
"""
from __future__ import annotations

import argparse
import importlib
import json
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
SRC = HERE / "csrc"
OUT = HERE / "layer_code.json"
DRMT_LOAD = 0x46740000          # the layer's CODE chunk (registry line 6's RAM: 0x46710000..0x46800000)
DRMT_TOP = 0x46800000
NUMBER = 6                      # registry line 6: w0ts . DigiRust
VERSION = "1.6.0"               # DigiRust's release this layer sits on
DATE = "2026-12-11"             # the build date in the descriptor (layout 2); fixed so the recipe is reproducible
OLDEST = "1.6.0"                # the first DigiRust whose projects carry its stamp
ENTRIES = ["drmt_ui", "drmt_poll", "drmt_healthy", "drmt_desc"]
SYMBOLS = ENTRIES + ["drmt_state", "drmt_calls"]
SITES = {"ui": {"va": 0x4002E464, "stock": "4eb94011d5d4", "op": "4eb9", "to": "drmt_ui"}}
AREA_VA = 0x403495A0            # the layer's DNFW area: right after DigiRust 1.6.0's MAIN OS (3,445,152 B)
# the start-up loader (csrc/drld.S, w0ts' own): stock 1.12 facts build_layer.py checks before it writes anything
CALLS_VA = 0x4000053E           # the start-up code's `jsr data_init ; jsr bss_clear`
CALLS_STOCK = "4ebaff1c4ebaff6e"
CAVE_VA, CAVE_CAP = 0x4028DFAE, 138   # zeros in stock 1.12 and in DigiRust 1.6.0
LINK_VA = 0x4028DFB0            # the loader's start (longword-aligned, inside the cave)


def platform(cbuild) -> dict:
    """the start-up loader (csrc/drld.S) linked at LINK_VA, and the start-up calls' replacement: jsr drld_entry ; nop"""
    ld = cbuild.build([SRC / "drld.S"], base=LINK_VA, entries=["drld_entry"], defines={"AREA_VA": hex(AREA_VA)})
    if ld.symbols["drld_entry"] != LINK_VA or ld.bss:
        raise SystemExit("drld: its entry is not its first byte, or it has BSS")
    if LINK_VA + len(ld.image) > CAVE_VA + CAVE_CAP:
        raise SystemExit(f"drld: {len(ld.image)} B do not fit the cave")
    hook = bytes.fromhex("4eb9") + LINK_VA.to_bytes(4, "big") + bytes.fromhex("4e71")
    return {"calls_va": CALLS_VA, "calls_stock": CALLS_STOCK, "hook": hook.hex(), "cave_va": CAVE_VA,
            "cave_cap": CAVE_CAP, "link_va": LINK_VA, "area_va": AREA_VA, "loader": ld.image.hex()}


def descriptor(reg_dir: pathlib.Path):
    I = importlib.import_module("dnfw.multitone.identity")
    R = importlib.import_module("dnfw.multitone.registry")
    reg = R.load(reg_dir)
    line = reg.firmware(NUMBER)
    if line is None or line.id != "DRST":
        raise SystemExit(f"{reg_dir}: no line {NUMBER} DRST")
    v = I.pack_version(VERSION)
    names = [m.id for m in reg.formats if m.owner == NUMBER] + list(line.formats)
    ranges = tuple(I.DeclaredRange(r.lo.offset, r.hi.offset, r.lo.base, r.hi.base, name)
                   for name in names for r in reg.format(name).drive)
    opens = (I.Opens("Elektron", "DN2", I.pack_version("1.0"), I.pack_version("1.12")),
             I.Opens(line.brand, line.name, I.pack_version(OLDEST), v))
    own = line.types[0] if line.types else None
    return I.Descriptor(I.Identity(NUMBER, v, line.brand, line.name), own, frozenset(range(5)), opens, ranges, DATE)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--registry", type=pathlib.Path, required=True)
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    cbuild = importlib.import_module("dnfw.patch.cbuild")
    desc = descriptor(a.registry)
    blob = desc.pack()
    code = cbuild.build([SRC / "drmt.c", SRC / "drmt.S"], base=DRMT_LOAD, entries=ENTRIES, include=[SRC],
                        defines={"MT_FW_DESC": "{" + ",".join(str(b) for b in blob) + "}"})
    end = DRMT_LOAD + len(code.image) + code.bss
    if end > DRMT_TOP:
        raise SystemExit(f"the chunk ends at 0x{end:08x}, over 0x{DRMT_TOP:08x}")
    image = bytes(code.image)
    at = code["drmt_desc"] - DRMT_LOAD
    if image[at:at + len(blob)] != blob or image.count(b"MTFW") != 1:
        raise SystemExit("the descriptor is not in the chunk exactly once at drmt_desc")
    spec = {"what": "DigiRust for Multitone: the layer's CODE chunk (multitone/csrc), made by gen_layer_code.py",
            "number": NUMBER, "version": VERSION, "date": DATE, "load": DRMT_LOAD, "bss": code.bss, "init": 0,
            "text_end": code["__text_end"], "const_end": code["__data_start"], "end": end,
            "symbols": {k: code[k] for k in SYMBOLS}, "sites": SITES, "platform": platform(cbuild),
            "descriptor": blob.hex(), "code": image.hex()}
    text = (json.dumps(spec, indent=1) + "\n").encode()
    if a.check:
        same = OUT.exists() and OUT.read_bytes() == text
        print(f"{OUT.name} {'matches' if same else 'is STALE against'} multitone/csrc")
        return 0 if same else 1
    OUT.write_bytes(text)
    print(f"wrote {OUT.name}: {len(image):,} B + {code.bss} B BSS at 0x{DRMT_LOAD:08x}, ends 0x{end:08x}; "
          f"descriptor {len(blob)} B at 0x{code['drmt_desc']:08x}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
