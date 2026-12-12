| DigiRust for Multitone: the detours (drmt.c, drcell.c). w0ts, MIT.
| Each is entered by a jsr or jmp that build_layer.py writes over stock 1.12's bytes (DigiRust leaves every one of these
| sites as stock has it; build_layer.py checks), and each replays what it replaced. The sites and their replays are
| stage 1's stock 1.12 member's (dn2-wishes csrc/multitone/s1hook.S). The UI loop's site calls drmt_ui (C) directly;
| the slot load's jumps to slotchk112.S's own entry; the hold's three sites call boot112.S's.

        .text

| 0x400CF0F2 `move.l %d0,0x4243989c` (the block driver's result, where the boot routine's paths meet; 6 bytes) ->
| `jsr drmt_late`: the store replayed, then the working project's check before stock reads it. Stock reads none of
| d0, d1, a0 or a1 there before writing them (0x400CF0F8 moveq #64,%d0); drmt_boot is C and keeps the others.
        .globl  drmt_late
drmt_late:
        move.l  %d0, 0x4243989c
        jsr     drmt_boot
        rts

| 0x4012197A `lea 0x40207f9e,%a3` (stock's SysEx router, the MIDI task; a0 = a1 = the message, d1 its length, d2 its
| source: kept) -> `jsr drmt_rx_hook`: the 7D 03 receiver (guestrx.c mt_rx) and the test channel's 7D 01 (drdbg.c drmt_rx;
| both only read the message), then the lea.
        .globl  drmt_rx_hook
drmt_rx_hook:
        lea     -20(%sp), %sp
        movem.l %d0-%d2/%a0-%a1, (%sp)
        move.l  %d2, -(%sp)
        move.l  %d1, -(%sp)
        move.l  %a0, -(%sp)
        jsr     drmt_rx                 | (drdbg.c: the receiver, then the test channel)
        lea     12(%sp), %sp
        movem.l (%sp), %d0-%d2/%a0-%a1
        lea     20(%sp), %sp
        lea     0x40207f9e, %a3
        rts

| The project settings' LOAD and SAVE (a jmp each; d0-d1/a0-a1 kept):
|   0x400DF58C  move.w 236(%a3),%d1 ; mvs.w %d1,%d0      a2 live, a3 stored (a branch target: the jmp replaces it)
|   0x400DF89E  moveq #2,%d0 ; move.l %d0,(%a2) ; moveq #1,%d0   a2 stored, a3 live (after stock zeroed the tail)
        .globl  drmt_ps_load_stub
drmt_ps_load_stub:
        lea     -16(%sp), %sp
        movem.l %d0-%d1/%a0-%a1, (%sp)
        move.l  %a3, -(%sp)
        move.l  %a2, -(%sp)
        jsr     drmt_ps_load
        addq.l  #8, %sp
        movem.l (%sp), %d0-%d1/%a0-%a1
        lea     16(%sp), %sp
        move.w  236(%a3), %d1
        mvs.w   %d1, %d0
        jmp     0x400df592

        .globl  drmt_ps_save_stub
drmt_ps_save_stub:
        lea     -16(%sp), %sp
        movem.l %d0-%d1/%a0-%a1, (%sp)
        move.l  %a3, -(%sp)
        move.l  %a2, -(%sp)
        jsr     drmt_ps_save
        addq.l  #8, %sp
        movem.l (%sp), %d0-%d1/%a0-%a1
        lea     16(%sp), %sp
        moveq   #2, %d0
        move.l  %d0, (%a2)
        moveq   #1, %d0
        jmp     0x400df8a4

| Stock's project switches, counted for the hold (boot112.c mt112_switched):
|   0x40042ED2  move.l %d5,-(%sp) ; move.l %d3,-(%sp) ; jsr 0x4003EB62     (a LOAD and its temp slot's write succeeded)
|   0x40042AF0  move.l 12(%fp),(%sp) ; move.l %a2,-(%sp) ; jsr 0x4003EB62  (NEW sets its slot)
| d0 is dead after both; the pushes stay for stock's own pops.
        .globl  drmt_pj_loaded_stub
drmt_pj_loaded_stub:
        move.l  %d5, -(%sp)
        move.l  %d3, -(%sp)
        jsr     0x4003EB62
        addq.l  #1, mt1_switches
        jmp     0x40042EDA

        .globl  drmt_pj_new_stub
drmt_pj_new_stub:
        move.l  12(%fp), (%sp)
        move.l  %a2, -(%sp)
        jsr     0x4003EB62
        addq.l  #1, mt1_switches
        jmp     0x40042AFA
