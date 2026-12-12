"""Make the DigiRust for Multitone recipe: Resources/multitone-patch.json and Resources/multitone-additions.bin.

    python3 multitone/build_layer.py --stock OFFICIAL_OS1.12.syx --tool PATH/elektron-firmware-tool [--check]

Standard library only. From the official OS 1.12 file: its MAIN OS (the bundled firmware tool unpacks it), DigiRust's
own recipe applied (Resources/firmware-patch.json, verified as the patchers verify it), then the layer from
multitone/layer_code.json:

  - the start-up calls at 0x4000053E (`jsr data_init ; jsr bss_clear`) become one call of the layer's start-up loader
    (multitone/csrc/drld.S, w0ts' own, MIT) in the clean cave at 0x4028DFAE;
  - the layer's DNFW area (one CODE chunk) appended after DigiRust's MAIN OS;
  - one site per hook in layer_code.json "sites": a jsr or jmp over whole stock instructions, nops to their length
    (stock bytes checked first, and the "context" bytes around them).

The loader copies the CODE chunk to its RAM (above stock's BSS) and only then calls the BSS clear, which DigiRust's
hook runs: DigiRust installs itself as before, and its clear (it starts at its own image end) erases the area only
after the chunk is out. No DigiRust byte changes. The second recipe is applied after DigiRust's: its COPY operations
read DigiRust's MAIN OS, its ADD operations the layer's additions. --check writes nothing: exit 0 only if the
committed resources are what this makes now.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import struct
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
RES = ROOT / "Resources"
BASE = 0x40000400                       # MAIN OS's load address
DIGIRUST_MAIN = 3445152                 # DigiRust 1.6.0's MAIN OS, unpacked
DIGIRUST_SITES = (0x400004B2, 0x40025BAA, 0x4002C5C8, 0x40051D04, 0x400577E6, 0x40057EA0, 0x40063E9E, 0x40067470,
                  0x4009FF98, 0x40113594)   # DigiRust's own edits (each up to 10 B): no layer byte may touch them


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def apply(main: bytes, additions: bytes, recipe: dict) -> bytes:
    out = bytearray()
    for kind, off, n in recipe["operations"]:
        src = main if kind == 0 else additions
        if kind not in (0, 1) or off < 0 or n <= 0 or off + n > len(src):
            raise SystemExit("invalid recipe operation")
        out += src[off:off + n]
    return bytes(out)


def edit(img: bytearray, va: int, old: bytes, new: bytes, what: str) -> None:
    at = va - BASE
    if bytes(img[at:at + len(old)]) != old:
        raise SystemExit(f"{what} at 0x{va:08x}: {img[at:at + len(old)].hex()}, not {old.hex()}")
    for s in DIGIRUST_SITES:
        if va < s + 10 and s < va + len(new):
            raise SystemExit(f"{what} at 0x{va:08x} touches DigiRust's site 0x{s:08x}")
    img[at:at + len(new)] = new


def area(spec: dict) -> bytes:
    code = bytes.fromhex(spec["code"])
    code += bytes(-len(code) % 4)
    bss = spec["bss"] + (-spec["bss"] % 4)
    chunk = struct.pack(">4I", spec["load"], len(code), bss, spec["init"]) + code
    head = 12 + 12
    return b"DNFW" + struct.pack(">II", head + len(chunk), 1) + b"CODE" + struct.pack(">II", head, len(chunk)) + chunk


def layer(dr_main: bytes, spec: dict) -> bytes:
    if len(dr_main) != DIGIRUST_MAIN:
        raise SystemExit(f"DigiRust's MAIN OS is {len(dr_main):,} B, not {DIGIRUST_MAIN:,}")
    p = spec["platform"]
    if p["area_va"] != BASE + len(dr_main):
        raise SystemExit("the layer's area address is not DigiRust's image end")
    img = bytearray(dr_main)
    loader = bytes.fromhex(p["loader"])
    if p["link_va"] + len(loader) > p["cave_va"] + p["cave_cap"]:
        raise SystemExit("the loader does not fit its cave")
    edit(img, p["cave_va"], bytes(p["cave_cap"]), bytes(p["link_va"] - p["cave_va"]) + loader
         + bytes(p["cave_va"] + p["cave_cap"] - p["link_va"] - len(loader)), "the loader's cave")
    edit(img, p["calls_va"], bytes.fromhex(p["calls_stock"]), bytes.fromhex(p["hook"]), "the start-up calls")
    for va, want in spec.get("context", []):
        at = va - BASE
        if img[at:at + len(want) // 2].hex() != want:
            raise SystemExit(f"0x{va:08x}: not stock 1.12's bytes around a site ({want})")
    for name, s in spec["sites"].items():
        old = bytes.fromhex(s["stock"])
        new = bytes.fromhex(s["op"]) + spec["symbols"][s["to"]].to_bytes(4, "big")
        if len(old) < len(new) or (len(old) - len(new)) % 2:
            raise SystemExit(f"site {name}: {len(old)} B cannot hold a {len(new)} B jsr / jmp")
        edit(img, s["va"], old, new + bytes.fromhex("4e71") * ((len(old) - len(new)) // 2), f"site {name}")
    return bytes(img) + area(spec)


def recipe_ops(base: bytes, new: bytes) -> tuple[list[list[int]], bytes]:
    """COPY runs from base where the bytes are the same at the same place, ADD runs from the additions elsewhere"""
    ops, adds, i, n = [], bytearray(), 0, len(new)
    while i < n:
        same = i < len(base) and base[i] == new[i]
        j = i
        while j < n and (j < len(base) and base[j] == new[j]) == same:
            j += 1
        if same and j - i < 8 and ops and ops[-1][0] == 1:   # a short equal run between two ADDs: keep it an ADD
            ops[-1][2] += j - i
            adds += new[i:j]
        elif same:
            ops.append([0, i, j - i])
        elif ops and ops[-1][0] == 1:
            ops[-1][2] += j - i
            adds += new[i:j]
        else:
            ops.append([1, len(adds), j - i])
            adds += new[i:j]
        i = j
    return ops, bytes(adds)


PIN_FILES = {"Sources/Pins.swift": ('let multitone{} = "', '"'), "web/core/patcher.mjs": ("multitone{}: '", "'")}


def pinned(pins: dict[str, str]) -> dict[pathlib.Path, bytes]:
    """the two patchers' pin files with the Multitone pins set (the same three values in both)"""
    import re
    out = {}
    for rel, (head, tail) in PIN_FILES.items():
        text = (ROOT / rel).read_text()
        for name, value in pins.items():
            key = name if rel.endswith(".mjs") else name + "Pin"
            pat = re.escape(head.format(key)) + r"[^\n" + re.escape(tail) + r"]*" + re.escape(tail)
            text, n = re.subn(pat, head.format(key) + value + tail, text)
            if n != 1:
                raise SystemExit(f"{rel}: the pin {key} is not there once")
        out[ROOT / rel] = text.encode()
    return out


def tool(path: str, args: list[str], cwd: str) -> None:
    r = subprocess.run([str(pathlib.Path(path).resolve())] + args, cwd=cwd, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"the firmware tool failed: {r.stdout[-400:]} {r.stderr[-400:]}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--stock", required=True, help="the official Digitone II OS 1.12 .syx")
    ap.add_argument("--tool", required=True, help="the bundled elektron-firmware-tool, built (build.sh)")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    spec = json.loads((HERE / "layer_code.json").read_text())
    base_recipe = json.loads((RES / "firmware-patch.json").read_text())
    base_add = (RES / "additions.bin").read_bytes()
    stock = pathlib.Path(a.stock).read_bytes()
    if sha(stock) != base_recipe["stockSHA256"]:
        raise SystemExit("not the official Digitone II OS 1.12 file")
    with tempfile.TemporaryDirectory() as t:
        pathlib.Path(t, "stock.syx").write_bytes(stock)
        tool(a.tool, ["-i", "stock.syx", "-d", "3", "-o", "."], t)
        main_in = pathlib.Path(t, "section_3_MAIN_OS.bin").read_bytes()
        if sha(main_in) != base_recipe["mainInputSHA256"]:
            raise SystemExit("the stock MAIN OS failed verification")
        dr = apply(main_in, base_add, base_recipe)
        if sha(dr) != base_recipe["mainOutputSHA256"]:
            raise SystemExit("DigiRust's MAIN OS failed verification")
        new = layer(dr, spec)
        ops, adds = recipe_ops(dr, new)
        if apply(dr, adds, {"operations": ops}) != new:
            raise SystemExit("the recipe does not rebuild the layer's MAIN OS")
        pathlib.Path(t, "mt-main.bin").write_bytes(new)
        tool(a.tool, ["-i", "stock.syx", "-c", "3", "mt-main.bin", "-l", "0", "-o", "out.syx"], t)
        out = pathlib.Path(t, "out.syx").read_bytes()
        tool(a.tool, ["-i", "out.syx"], t)
    recipe = {"format": 1, "release": base_recipe["release"] + "+MT", "stockOS": base_recipe["stockOS"],
              "stockSHA256": base_recipe["stockSHA256"], "baseRecipeSHA256": sha((RES / "firmware-patch.json").read_bytes()),
              "mainInputSHA256": sha(dr), "mainOutputSHA256": sha(new), "outputSHA256": sha(out),
              "outputSize": len(new), "operations": ops}
    text = (json.dumps(recipe, separators=(",", ":")) + "\n").encode()
    files = {RES / "multitone-patch.json": text, RES / "multitone-additions.bin": adds}
    files.update(pinned({"Recipe": sha(text), "Additions": sha(adds), "Output": sha(out)}))
    if a.check:
        bad = [p.name for p, b in files.items() if not p.exists() or p.read_bytes() != b]
        print("multitone resources and pins", "STALE: " + ", ".join(bad) if bad else "match")
        return 1 if bad else 0
    for p, b in files.items():
        p.write_bytes(b)
    print(f"{len(ops)} operations, {len(adds):,} B of additions; MAIN OS {len(new):,} B {sha(new)}")
    print(f"output {len(out):,} B sha256 {sha(out)}")
    print(f"pins: recipe {sha(text)} additions {sha(adds)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
