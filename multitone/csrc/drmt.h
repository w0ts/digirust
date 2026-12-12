/* DigiRust for Multitone: what the layer's C files share (multitone/README.md). w0ts, MIT. */
#ifndef DRMT_H
#define DRMT_H

#include "mtdata.h"

typedef mt_u32 u32;
typedef mt_u16 u16;
typedef mt_u8 u8;

#define D_ __attribute__((section(".data")))

/* stock 1.12 */
#define DRV_READ    ((int (*)(u32, u32, void *))0x4012C87Au)       /* (sector, bytes, buf) -> 0 ok; its own lock */
#define DRV_WRITE   ((int (*)(u32, u32, const void *))0x4012CA60u)
#define DRV_READY   (*(volatile u32 *)0x4461C68Cu)                  /* the +Drive is up */
#define DRV_SECTORS (*(volatile u32 *)0x4461C6B0u)                  /* its size, sectors */
#define FRAMES      (*(volatile u32 *)0x4058F8D4u)                  /* the frame clock, 1,500 a second */
#define BOOT_FLAGS  (*(volatile u32 *)0x40287A60u)                  /* the boot flags */
#define BOOT_FACTORY_RESET 2u

enum { R_NONE = 0, R_WANT = 1, R_HAVE = 2, R_BAD = 3 };

/* the layer's state; the emulator's checks read it (gen_layer_code.py's symbols) */
struct drmt_mem {
    volatile u32 member;                         /* 1: the descriptor checks: the member's work runs */
    volatile u32 desc_ok;
    volatile u32 fallen;                         /* 1: DigiRust fell back to plain stock at start-up (stamps as stock) */
    volatile u32 loads, saves, stamps, kept, skips;
    volatile u32 rec_state, rec_len, rec_ver, gen, pend_seq, done_seq;
    volatile u32 cells_read, cells_written, cells_found, io_fails, lost;
    volatile u32 stock_stamps;                   /* stamps made as stock 1.12 (DigiRust fallen back) */
};
extern struct drmt_mem drmt_mem;

int drmt_self(struct mt_self *s);                /* the identity the stamps and checks use (drmt.c) */
int drmt_drive_ok(void);
u32 drmt_mask(void);
void drmt_unmask(u32 sr);
void drmt_copy(u8 *d, const u8 *s, u32 n);

void drmt_cells_poll(void);                      /* drcell.c: the UI loop's cell read or write */
void drmt_set_poll(void);                        /* drset.c: DRSS read once, written after a change */
void drdbg_boot(u32 fallen);                    /* drdbg.c: the test channel's label */
int dt_poll(void);                              /* vendor devtest.c: once a UI pass */
extern u8 drmt_remote;                           /* drset.c: REMOTE CONTROL, 1 ON (the receiver's RESTART), 0 OFF */

#endif
