# DigiRust for Multitone

An optional second build of the same DigiRust, made to run from a slot of
[Multitone](https://github.com/w0ts/multitone), next to stock OS 1.12 and other Digitone II firmwares. It is
registry line 6 (`w0ts . DigiRust`, id `DRST`).

**The standard DigiRust download does not change.** Both patchers still make the same
`Digitone_II_OS1.12_DigiRust.syx` (sha256 `161249fa…`), byte for byte. "DigiRust for Multitone" is a checkbox in the
macOS app and on the browser page (and `DigiRust --patch-multitone stock.syx out.syx` on the command line). It gives
`Digitone_II_OS1.12_DigiRust_Multitone.syx`, sha256
`6b84cf6e9f863ed5d2e55b9edc971b0b9191c0e8ea31eeb6815e6584ac24458d`, and both patchers give the same bytes from the
same official file.

## How it is made

The patchers apply DigiRust's own recipe first, exactly as before. Then they apply a second COPY/ADD recipe
(`Resources/multitone-patch.json`, `Resources/multitone-additions.bin`): its COPY operations read DigiRust's
verified MAIN OS, and its ADD operations read the layer's additions. Every resource and the result are pinned
(`Sources/Pins.swift`, `web/core/patcher.mjs`), as for DigiRust itself.

The second recipe touches none of DigiRust's own bytes and none of its ten sites. It writes:

| where | stock / DigiRust bytes | becomes |
|---|---|---|
| 0x4000053E, the start-up calls `jsr data_init ; jsr bss_clear` | `4ebaff1c4ebaff6e` | `jsr` to the start-up loader + `nop` |
| 0x4028DFAE, a 138-byte cave (zeros in stock and in DigiRust) | zeros | the start-up loader (124 bytes, `csrc/drld.S`) |
| 13 stock 1.12 sites that DigiRust leaves as stock (`gen_layer_code.py` SITES, each checked) | stock's | a `jsr` / `jmp` into the layer, `nop`s to the length |
| after DigiRust's MAIN OS (0x403495A0) | – | a DNFW area with one CODE chunk |

The 13 sites are stage 1's stock 1.12 member's (dn2-wishes `csrc/multitone/s1hook.S`) plus USB CONFIG's rebuild:
the boot routine's eMMC-ready store (0x400CF0F2), the UI loop's redraw test (0x4002E464), the SysEx router
(0x4012197A), the project settings LOAD and SAVE (0x400DF58C, 0x400DF89E), the hold's three (0x400BB4A0, 0x4002F170,
0x40040282), the slot load and isWriteProtected (0x4009DD8C, 0x4012D888), the project LOAD and NEW counts
(0x40042ED2, 0x40042AF0), and USB CONFIG's rebuild (0x40105220).

The start-up loader (`csrc/drld.S`) runs stock's data init, reads the appended area, copies the CODE chunk's image
to 0x46740000 (above stock's BSS), zeroes its BSS, and restores the registers it used. Only after that does it go on
to the BSS clear, which is DigiRust's own hook. DigiRust's loader then runs as before: its clear starts at its image
end and erases the area only once the chunk has been copied out. It takes its 2 MiB block from stock's allocator, or
falls back to plain stock (its sites put back).

## The layer: a full Multitone member

`csrc/` is the glue (w0ts, MIT). Multitone's shared C and Wishes' test channel come from the **Multitone kit**, a git
submodule at `third_party/multitone` pinned to a commit (its `kit/csrc/`, `kit/README.md`): the one copy every
Multitone firmware builds from, never a copy kept here. A fresh checkout needs `git submodule update --init
third_party/multitone` before `gen_layer_code.py` runs. The layer sets the kit's switches for a member (`kit/README.md`,
"Build switches"): `MT_RX_NUMBER` (6), `MT_RX_NO_PAUSE`, `MT_RX_NO_HEALTHY`, `MT_RX_REMOTE`, `MT_SEC_BSS` (three sector
buffers in BSS, below), `DT_STAGE1` with `DT_LABEL_RUNTIME` (the test channel's run-time label) and `MT_SV_OWN` (its
own copy of the sample sidecar code, below). Stage 1's stock 1.12 member (dn2-wishes `csrc/multitone/s1member.c`) is
the model.

- **Identity** (`drmt.c`): the MTFW descriptor (Multitone `spec/identity.md` 3.4): line 6, version 1.6.0, no machine
  types of its own (it runs stock's 0..4); it opens Elektron's projects from 1.0 to 1.12 and its own. There is exactly
  one descriptor in the build. **When DigiRust has fallen back** (its hook at 0x40025BAA holds stock's bytes, read at
  power-on), the build is plain stock, so it stamps and checks as stock 1.12 (registry line 0), as stage 1's own
  member does.
- **The data rule** (`drcell.c`, Multitone `spec/data-rule.md`): the project stamp at every settings SAVE (a 14-byte
  link in the settings' stored tail, the record in a DN2W cell), every other firmware's section kept byte for byte;
  the working project's check at power-on (`boot112.c`) and a slot's check before it loads (`slotchk112.c`), with
  stock's own YES / NO window. DigiRust keeps no state of its own in a project: what it generates is stock's own data
  (kits, sounds, patterns) saved by stock's savers, its values reset at restart, and it has no site in the settings'
  LOAD or SAVE; so nothing is remapped and its stamp lists stock's machine types.
- **The 7D 03 receiver** (the kit's `multitone/guestrx.c`): install into a slot, PICK, FORGET, ROUTE, NOTE and
  RESTART from the Multitone manager. RESTART only while REMOTE CONTROL is ON. A BEGIN2 is checked against the
  guest-size limits the booting stage 1 publishes (its services entry MT_SV_LIMITS, stage 1 1.1.0), else the compiled
  ones, so a later stage 1 can raise them without a new DigiRust build. **SIDECAR** (command 16, the sample sidecar,
  Multitone `spec/sample-sidecar.md` 6.1) is answered by the layer's own copy of the sidecar code (the kit's
  `mtdata/sidecar.c`, built with `MT_SV_OWN`: no forwarders to stage 1's services), so it works with or without
  stage 1, and INFO's capability bit 5 (SIDECAR) is always set.
- **REMOTE CONTROL** (`drset.c`, `drusb.S`): a fourth row in SETTINGS > SYSTEM > USB CONFIG, as in Wishes. ON by
  default; a FACTORY RESET turns it OFF. Kept in `DRSS`, DigiRust's own settings sector, the first sector of its
  +Drive range END-0xFFF..END-0x800 (registry line 6): `'DRSS'`, version 1, flags (bit 0: OFF), check.
- **The test channel** (`drdbg.c`, the kit's `devtest/devtest.c` and `whitelist.c`): Wishes' SysEx commands 33..42
  (F0 00 20 3C 7D 01, USB only), so dn2-wishes' `tools/dn2tools` and `scripts/remote_yes.py` read the unit and, once
  armed, press its keys: BUILDINFO, SWITCH, PEEK (the whitelist), COUNTERS, TRACE, STATE, SCREEN, ARM and KEY. Built
  as Multitone stage 1 builds it: no profiler, debug monitor, fault records or glass inversion. REMOTE CONTROL gates
  it as in Wishes: while OFF only BUILDINFO, COUNTERS, TRACE, STATE and the switches' reads answer, and an armed
  channel disarms. Nothing is armed at power-on; it disarms after 300 s without a command.
  **Is DigiRust running?** BUILDINFO's label says it: `digirust-on` (DigiRust installed itself), `digirust-stock`
  (it fell back to plain stock 1.12), `digirust-mt` (before the power-on check). The chunk's first bytes,
  `drmt_head` at 0x46740000, are `'DRST'`, version 1, then the addresses of `drmt_mem` (member, desc_ok, fallen, ...:
  `csrc/drmt.h`) and `drmt_remote`, for PEEK.
- **The healthy report** (`drmt.c`): after 30 s of UI, only when the Multitone kernel booted it, it clears the
  root's pending and tries, so stage 1 keeps this pick. Flashed as the OS (no stage 1), it reads and writes nothing.

RAM: the chunk 0x46740000..0x4674a53c (37,428 bytes of image, then 4,872 bytes of BSS: the sector buffers stock's
+Drive driver reads and writes by DMA live in BSS, never in the image: the layer's own, boot112.c's, and the three in
the kit's C, slotchk112.c `head` and `stamp` and guestrx.c `sec`, in BSS by `MT_SEC_BSS`; dn2-wishes keeps them elsewhere). It is outside everything stock 1.12 writes (dn2-wishes'
measured map and the +Drive bounce buffer), inside registry line 6's RAM 0x46740000..0x46800000. DigiRust's own 2 MiB
block, 0x4464BBF0..0x4484BBF0, is stock heap.

## Rebuilding the resources

```
python3 multitone/build_layer.py --stock OFFICIAL_OS1.12.syx --tool PATH/elektron-firmware-tool [--check]
```

This needs the standard library only, and it writes the two resources and the pins in both patchers. `--check`
writes nothing and fails if they are stale. To recompile the layer's C (`layer_code.json`), use
`gen_layer_code.py`, which needs an m68k GCC and dn2-wishes' `dnfw` build package. The patchers never run either
script.

## Licence

All of it is under the MIT licence like DigiRust. The layer (`multitone/csrc`), `layer_code.json` (what it compiles
to) and the two scripts are w0ts' own code. The Multitone kit (`third_party/multitone/kit`, Multitone's shared C) is
also w0ts' code, offered under AGPL-3.0-or-later OR MIT at your choice (`third_party/multitone/kit/LICENSE`); DigiRust
takes it under MIT. The rest of the Multitone repository the submodule checks out stays AGPL-3.0-or-later and is not
part of DigiRust's build.
