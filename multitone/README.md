# DigiRust for Multitone

An optional second build of the same DigiRust, made to run from a slot of
[Multitone](https://github.com/w0ts/multitone), next to stock OS 1.12 and other Digitone II firmwares. It is
registry line 6 (`w0ts . DigiRust`, id `DRST`).

**The standard DigiRust download does not change.** Both patchers still make the same
`Digitone_II_OS1.12_DigiRust.syx` (sha256 `161249fa…`), byte for byte. "DigiRust for Multitone" is a checkbox in the
macOS app and on the browser page (and `DigiRust --patch-multitone stock.syx out.syx` on the command line). It gives
`Digitone_II_OS1.12_DigiRust_Multitone.syx`, sha256
`71e38587bb451d4875583cacda47e76a20e917e65958fd7afc16091374f8c711`, and both patchers give the same bytes from the
same official file.

## How it is made

The patchers apply DigiRust's own recipe first, exactly as before. Then they apply a second COPY/ADD recipe
(`Resources/multitone-patch.json`, `Resources/multitone-additions.bin`): its COPY operations read DigiRust's
verified MAIN OS, and its ADD operations read the 903 bytes of additions. Every resource and the result are pinned
(`Sources/Pins.swift`, `web/core/patcher.mjs`), as for DigiRust itself.

The second recipe changes three things in DigiRust's MAIN OS and touches none of DigiRust's own bytes:

| where | stock / DigiRust bytes | becomes |
|---|---|---|
| 0x4000053E, the start-up calls `jsr data_init ; jsr bss_clear` | `4ebaff1c4ebaff6e` | `jsr` to the start-up loader + `nop` |
| 0x4028DFAE, a 138-byte cave (zeros in stock and in DigiRust) | zeros | the start-up loader (124 bytes, `multitone/csrc/drld.S`) |
| 0x4002E464, the UI loop's redraw test `jsr 0x4011D5D4` | `4eb94011d5d4` | `jsr drmt_ui` |
| after DigiRust's MAIN OS (0x403495A0) | – | a DNFW area with one CODE chunk (728 bytes + 512 bytes of BSS) |

The start-up loader (`multitone/csrc/drld.S`) runs stock's data init, reads the appended area, copies the CODE
chunk's image to 0x46740000 (above stock's BSS), zeroes its BSS, and restores the registers it used. Only after that
does it go on to the BSS clear, which is DigiRust's own hook. DigiRust's loader then runs as before: its clear starts at
its image end and erases the area only once the chunk has been copied out. It takes its 2 MiB block from stock's
allocator, or falls back to plain stock.

## The layer (`multitone/csrc`)

- `drmt_desc`: the MTFW descriptor (Multitone `spec/identity.md` 3.4): line 6, version 1.6.0, no machine types of its
  own (it runs stock's 0..4). It opens Elektron's projects from 1.0 to 1.12 and its own. There is exactly one copy in
  the build.
- `drmt_ui` / `drmt_poll`: called from the UI loop. After 30 s of UI it sends the healthy report, once.
- `drmt_healthy`: only when the Multitone kernel booted it, the report clears the root's pending and tries, so stage
  1 keeps this pick. Flashed as the OS (no stage 1), it reads and writes nothing.

RAM: the chunk 0x46740000..0x467404D8 (728 bytes of image, then 512 bytes of BSS: the root sector's buffer, which
stock's +Drive read fills by DMA). It is outside everything stock 1.12 writes (dn2-wishes' measured map and the +Drive bounce buffer). DigiRust's own 2 MiB block,
0x4464BBF0..0x4484BBF0, is stock heap.

## Not in this build yet

- **The 7D 03 receiver** (install into a slot, PICK, RESTART from the Multitone manager), with a REMOTE CONTROL row in
  DigiRust's SYSTEM menu and its own settings sector (`DRSS`, END-0xFFF..END-0x800). Without it, DigiRust for
  Multitone is installed and picked from stage 1 or from another member's manager, not from DigiRust itself.
- **The project stamps and the per-item cells** (Multitone `spec/data-rule.md`): DigiRust saves projects as stock
  does, so another member sees them as stock projects.

## Rebuilding the resources

```
python3 multitone/build_layer.py --stock OFFICIAL_OS1.12.syx --tool PATH/elektron-firmware-tool [--check]
```

This needs the standard library only, and it writes the two resources and the pins in both patchers. `--check`
writes nothing and fails if they are stale. To recompile the layer's C (`layer_code.json`), use
`gen_layer_code.py`, which needs an m68k GCC and dn2-wishes' `dnfw` build package. The patchers never run either
script.

## Licence

All of it is w0ts' own code, under the MIT licence like DigiRust: the layer (`multitone/csrc`: `drmt.c`, `drmt.S`
and the start-up loader `drld.S`), `layer_code.json` (what they compile to) and the two scripts.
