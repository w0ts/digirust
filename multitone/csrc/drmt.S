| DigiRust for Multitone: the UI-loop hook (multitone/csrc/drmt.c).
| Stock 1.12's UI loop calls its redraw test at 0x4002E464 (`jsr 0x4011D5D4`, 6 bytes, the screen pushed before it);
| build_layer.py makes it `jsr drmt_ui`. drmt_ui runs drmt_poll (C: d2-d7/a2-a6 kept; d0, d1, a0, a1 are scratch
| across a call, so the caller expects them changed), then jumps to stock's routine: its rts returns to the UI loop
| with the caller's arguments where they were.
        .text
        .globl  drmt_ui
drmt_ui:
        jsr     drmt_poll
        jmp     0x4011D5D4
