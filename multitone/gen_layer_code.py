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
DRMT_LOAD = 0x46740000          # the layer's CODE chunk (registry line 6's RAM: 0x46740000..0x46800000)
DRMT_TOP = 0x46800000
NUMBER = 6                      # registry line 6: w0ts . DigiRust
VERSION = "1.6.0"               # DigiRust's release this layer sits on
DATE = "2026-12-11"             # the build date in the descriptor (layout 2); fixed so the recipe is reproducible
OLDEST = "1.6.0"                # the first DigiRust whose projects carry its stamp
# Multitone's shared C: the Multitone kit, a git submodule pinned to a commit (third_party/multitone/kit/README.md;
# AGPL-3.0-or-later OR MIT, kit/LICENSE). A fresh checkout: git submodule update --init third_party/multitone
V = HERE.parent / "third_party" / "multitone" / "kit" / "csrc"
SOURCES = [SRC / "drmt.c", SRC / "drcell.c", SRC / "drset.c", SRC / "drmt.S", SRC / "drusb.S",
           V / "mtdata/record.c", V / "mtdata/stamp.c", V / "mtdata/boot.c", V / "mtdata/boot112.c",
           V / "mtdata/slotchk.c", V / "mtdata/slotchk112.c", V / "mtdata/boot112.S", V / "mtdata/slotchk112.S",
           V / "mtdata/svstub.c", V / "mtdata/svstub.S",
           V / "mtdata/sidecar.c",                  # SIDECAR (16): its own copy (MT_SV_OWN)
           V / "multitone/s1quest.c", V / "multitone/guestrx.c", V / "multitone/msg.c",
           # the test channel (2026-12-12, the User: "you need to be able to debug alone"): Wishes' csrc/devtest, built
           # as Multitone stage 1 builds it (DT_STAGE1: no profiler, monitor, fault records or glass edit), drdbg.c's glue
           SRC / "drdbg.c", V / "devtest/devtest.c", V / "devtest/whitelist.c"]
INCLUDE = [SRC, V / "mtdata", V / "multitone", V / "devtest"]
DEFINES = {"MT112_DMA": "({ extern unsigned char drmt_dma[]; drmt_dma; })",   # boot112.c: its sector (BSS)
           "MT_SEC_BSS": "1",                     # guestrx.c sec, slotchk112.c head/stamp: in BSS (stock's DMA fills them)
           "MT_SV_OWN": "1",                      # svstub.S: no forwarders; SIDECAR answered without stage 1
           "MT_RX_NUMBER": f"{NUMBER}u",          # guestrx.c: INFO's registry number
           "MT_RX_NO_PAUSE": "1",                 # no install box (DigiRust has no page of its own for it)
           "MT_RX_NO_HEALTHY": "1",               # INFO's healthy words are drmt.c's report:
           "mtg_state": "drmt_state", "mtg_calls": "drmt_calls",
           "MT_RX_REMOTE": "({ extern unsigned char drmt_remote; drmt_remote != 0u; })",   # RESTART: REMOTE CONTROL
           "DT_STAGE1": "1", "DT_LABEL_RUNTIME": "1",   # devtest.c: stage 1's build; its label set by drdbg.c
           "MOD_VERSION": '"' + VERSION + '"',          # BUILDINFO's version
           "set_remote": "drmt_remote"}                 # devtest.c: REMOTE CONTROL (drset.c) gates the channel
# (stock VA, stock 1.12's bytes there, also DigiRust's: the opcode, the symbol, what): a jsr / jmp over whole
# instructions, nops to their length (build_layer.py); the UI site's push before it and test after it are checked too
SITES = {
    "late": (0x400CF0F2, "23c04243989c", "4eb9", "drmt_late", "the boot routine's eMMC-ready store (before the working project)"),
    "ui": (0x4002E464, "4eb94011d5d4", "4eb9", "drmt_ui", "the UI loop's redraw test (stock's isDirty)"),
    "rx": (0x4012197A, "47f940207f9e", "4eb9", "drmt_rx_hook", "stock's SysEx router (the 7D 03 receiver)"),
    "ps_load": (0x400DF58C, "322b00ec7141", "4ef9", "drmt_ps_load_stub", "the project settings LOAD"),
    "ps_save": (0x400DF89E, "700224807001", "4ef9", "drmt_ps_save_stub", "the project settings SAVE (the stamp)"),
    "mram": (0x400BB4A0, "23c0405ce858", "4eb9", "mt112_mram_store", "the empty project's MRAM request (the hold)"),
    "next": (0x4002F170, "4eb9400f2008", "4eb9", "mt112_next", "the power-off write's bank pick (the hold)"),
    "slot_tail": (0x40040282, "4fef00344e75", "4ef9", "mt112_slot_tail", "the slot write's exit (the slot's stamp)"),
    "slot_load": (0x4009DD8C, "4e56ff5c48d73cfc", "4ef9", "mt_slotchk_load_hook", "ProjectManager's interactive load (5.3)"),
    "ro_wp": (0x4012D888, "4fefffe848d7003c", "4ef9", "mt_ro_wp_hook", "MmcFs::isWriteProtected (a slot opened read-only)"),
    "pj_loaded": (0x40042ED2, "2f052f034ebabc8a", "4ef9", "drmt_pj_loaded_stub", "a project LOAD that succeeded"),
    "pj_new": (0x40042AF0, "2eae000c2f0a4ebac06a", "4ef9", "drmt_pj_new_stub", "NEW sets its slot"),
    "usb": (0x40105220, "205242a72f06", "4ef9", "drs_rebuild", "USB CONFIG's rebuild (the REMOTE CONTROL row)"),
}
CONTEXT = [(0x4002E462, "2f0a"), (0x4002E46A, "588f4a00")]
ENTRIES = sorted({s[3] for s in SITES.values()} | {"drmt_desc", "drmt_healthy", "drmt_poll", "drmt_head"})
SYMBOLS = ENTRIES + ["drmt_state", "drmt_calls", "drmt_mem", "drmt_remote", "drs_reads", "drs_writes", "drs_items",
                     "drs_changes", "mt112_state", "mt112_armed", "mt112_asked", "mt_sc_state", "mt_sc_checks",
                     "mt_rx", "mt1_switches", "smp_er_lock", "drs_label", "drmt_boot", "drmt_ps_load", "drmt_ps_save",
                     "drmt_cells_poll", "drmt_set_poll", "mt112_slot_written", "mt112_slot_writes", "mt_sc_asks",
                     "mt_sc_line", "mt_sc_why", "mt_sc_no", "mt_sc_yes", "mt_sc_loads", "mt_ro_bits", "mt_ro_refusals",
                     "drmt_rx", "dt_rx", "dt_poll", "dt_sw", "dt_build_label", "drdbg_boot"]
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


def c_bytes(b: bytes) -> str:
    return "{" + ",".join(str(x) for x in b) + "}"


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
    stock = importlib.import_module("dnfw.multitone.mtfw").stock_descriptor().pack()
    if stock[:4] != b"MTFW":
        raise SystemExit("stock 1.12's descriptor has no MTFW magic")
    defines = dict(DEFINES, MT_FW_DESC=c_bytes(blob), MT_STOCK_TAIL=c_bytes(stock[4:]))
    code = cbuild.build(SOURCES, base=DRMT_LOAD, entries=ENTRIES, include=INCLUDE, defines=defines)
    end = DRMT_LOAD + len(code.image) + code.bss
    if end > DRMT_TOP:
        raise SystemExit(f"the chunk ends at 0x{end:08x}, over 0x{DRMT_TOP:08x}")
    image = bytes(code.image)
    at = code["drmt_desc"] - DRMT_LOAD
    I = importlib.import_module("dnfw.multitone.identity")
    good, _ = I.find(image)                     # (the shared C's magic compares are 'MTFW' too: they do not check)
    if image[at:at + len(blob)] != blob or [o for o, _ in good] != [at]:
        raise SystemExit("the chunk does not hold exactly one descriptor, at drmt_desc")
    if code["drmt_head"] != DRMT_LOAD or image[:8] != b"DRST\x00\x00\x00\x01" \
            or int.from_bytes(image[8:12], "big") != code["drmt_mem"]:
        raise SystemExit("drmt_head ('DRST', version 1, &drmt_mem) is not the chunk's first bytes (drdbg.c)")
    spec = {"what": "DigiRust for Multitone: the layer's CODE chunk (multitone/csrc), made by gen_layer_code.py",
            "number": NUMBER, "version": VERSION, "date": DATE, "load": DRMT_LOAD, "bss": code.bss, "init": 0,
            "text_end": code["__text_end"], "const_end": code["__data_start"], "end": end,
            "symbols": {k: code[k] for k in SYMBOLS},
            "sites": {k: {"va": va, "stock": old, "op": op, "to": to, "what": what}
                      for k, (va, old, op, to, what) in SITES.items()},
            "context": CONTEXT, "platform": platform(cbuild),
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
