/* DigiRust for Multitone: the start-up loader. Copyright (c) 2026 w0ts, MIT licence (as DigiRust).
 * multitone/README.md; linked at the cave by multitone/gen_layer_code.py, placed by multitone/build_layer.py.
 *
 * Called once, by the start-up code at 0x4000053E, in place of its two calls `jsr data_init ; jsr bss_clear`
 * (build_layer.py writes `jsr drld_entry ; nop` there). It:
 *   1. runs stock's data init, as the first call did;
 *   2. reads the area build_layer.py appends at AREA_VA: "DNFW", total length, entry count, then one directory
 *      entry per chunk {id, offset from the area's start, length}; a "CODE" chunk is {load, image length, BSS
 *      length, init} followed by its image. For each CODE chunk: the image copied to `load`, its BSS zeroed right
 *      after it, its init called when not 0 (a C function: d2-d7/a2-a6 survive it). Another magic: nothing done;
 *   3. restores every register it used and jumps to stock's BSS clear (DigiRust's hook), which returns to the
 *      start-up code as the second call did.
 * The area is read before the BSS clear runs: DigiRust's clear, from its image end (AREA_VA), erases the area only
 * after the chunks are out. ColdFire ISA only (no scale-8 index, no 68020 modes): cbuild checks it. */

#define DATA_INIT 0x4000045C        /* stock 1.12's data init (the start-up code's first call) */
#define BSS_CLEAR 0x400004B2        /* stock 1.12's BSS clear (the second call; DigiRust's hook) */
#define MAGIC 0x444E4657            /* "DNFW" */
#define CODE 0x434F4445             /* "CODE" */

    .section .text.entry,"ax"
    .globl  drld_entry
drld_entry:
    jsr     DATA_INIT
    lea     -36(%sp),%sp
    movem.l %d0-%d3/%a0-%a4,(%sp)
    lea     AREA_VA,%a2             /* the area */
    move.l  (%a2),%d0
    cmpi.l  #MAGIC,%d0
    bne.s   9f
    move.l  8(%a2),%d2              /* entries left */
    lea     12(%a2),%a4             /* the next directory entry */
1:  subq.l  #1,%d2
    bmi.s   9f
    move.l  (%a4),%d0
    cmpi.l  #CODE,%d0
    bne.s   5f
    movea.l %a2,%a0
    adda.l  4(%a4),%a0              /* the chunk */
    movea.l (%a0),%a3               /* where it runs */
    move.l  4(%a0),%d0              /* image bytes */
    move.l  8(%a0),%d1              /* BSS bytes */
    move.l  12(%a0),%d3             /* init, or 0 */
    lea     16(%a0),%a0             /* its image */
2:  tst.l   %d0
    beq.s   3f
    move.b  (%a0)+,(%a3)+
    subq.l  #1,%d0
    bra.s   2b
3:  tst.l   %d1
    beq.s   4f
    clr.b   (%a3)+
    subq.l  #1,%d1
    bra.s   3b
4:  tst.l   %d3
    beq.s   5f
    movea.l %d3,%a0
    jsr     (%a0)
5:  lea     12(%a4),%a4
    bra.s   1b
9:  movem.l (%sp),%d0-%d3/%a0-%a4
    lea     36(%sp),%sp
    jmp     BSS_CLEAR
