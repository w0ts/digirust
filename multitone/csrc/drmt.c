/* DigiRust for Multitone: the layer's C (multitone/README.md). Linked at DRMT_LOAD by multitone/gen_layer_code.py.
 * w0ts, MIT.
 *
 * DigiRust itself is unchanged: its own loader (the BSS-clear hook at 0x400004B2) still installs it from the 2 MiB
 * block stock's allocator gives it at start-up, or falls back to plain stock (its sites put back). This layer is a
 * separate CODE chunk, copied out by the layer's start-up loader (drld.S) before that, and it touches no DigiRust
 * byte. Stage 1's stock 1.12 member (dn2-wishes csrc/multitone/s1member.c, the reference implementation) is the
 * model; Multitone's shared C (multitone/vendor/csrc, its DMA sectors in BSS) is built beside it.
 *
 *   drmt_desc     the MTFW descriptor (the Multitone repository's spec/identity.md 3.4): registry line 6, w0ts .
 *                 DigiRust; the one descriptor in the build (the conformance kit finds it by its magic)
 *   drmt_self     the identity the stamps and the checks use: DigiRust's descriptor while DigiRust runs; stock
 *                 1.12's (registry line 0, as stage 1's own member) when DigiRust fell back, since the build then
 *                 is plain stock. Which one: the bytes at DigiRust's hook site 0x40025BAA (its jmp when installed,
 *                 stock's bytes after a fallback, measured in the emulator)
 *   drmt_boot     (drmt.S drmt_late, 0x400CF0F2) the working project's check before stock reads it (boot112.c)
 *   drmt_ui       the UI loop's redraw test (0x4002E464, `jsr 0x4011D5D4` -> `jsr drmt_ui`): stock's isDirty, then
 *                 the healthy report, the receiver (guestrx.c), the LOAD / NEW question (s1quest.c), the slot check
 *                 (slotchk112.c), the cells (drcell.c), DRSS (drset.c) and the test channel's poll (drdbg.c)
 *   drmt_healthy  booted by the Multitone kernel: the root's pending and tries cleared after 30 s of UI, so stage 1
 *                 keeps booting this pick (spec/boot-rule.md 4). Booted directly, nothing is read or written. */

#include "drmt.h"
#include "boot.h"
#include "slotchk.h"

#ifndef MT_FW_DESC
#error "MT_FW_DESC: the descriptor's bytes, passed by multitone/gen_layer_code.py"
#endif
#ifndef MT_STOCK_TAIL
#error "MT_STOCK_TAIL: stock 1.12's descriptor without its magic, passed by multitone/gen_layer_code.py"
#endif

#define ISDIRTY     ((int (*)(void *))0x4011D5D4u)  /* stock's isDirty, the call 0x4002E464 replaces */
#define PANEL_TICK  (*(volatile u32 *)0x466768B0u)  /* the panel module's tick, 0..4095, wraps */
#define HEALTHY_TICKS 3630u                         /* 30 s of UI */
#define DR_SITE     0x40025BAAu                     /* DigiRust's hook: `jmp 0x4464C202` while it runs */

const u8 drmt_desc[] __attribute__((aligned(4))) = MT_FW_DESC;
/* stock 1.12's descriptor without its magic: never a second MTFW in the build; made whole in BSS when used */
static const u8 stock_tail[] = MT_STOCK_TAIL;
static u8 stock_desc[sizeof stock_tail + 4u] __attribute__((aligned(4)));

struct drmt_mem drmt_mem D_ __attribute__((aligned(4))) = {0};
u8 drmt_dma[512] __attribute__((aligned(16)));    /* boot112.c's sector (MT112_DMA): BSS, never the image (DMA) */
u32 mt1_switches D_ = 0;                           /* stock's project LOADs and NEWs (drmt.S) */
/* guestrx.c's ERASE MOD DATA / REMOVE FIRMWARE state: DigiRust has neither (never held for them) */
int smp_er_lock D_ = 0, smp_er_req D_ = 0, smp_er_mode D_ = 0, smp_er_state D_ = 0;

u32 drmt_mask(void)
{
    u32 sr;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) :: "memory");
    return sr;
}

void drmt_unmask(u32 sr)
{
    __asm__ volatile("move.w %0,%%sr" :: "d"(sr) : "memory");
}

void drmt_copy(u8 *d, const u8 *s, u32 n)
{
    while (n--)
        *d++ = *s++;
}

int drmt_drive_ok(void)
{
    return DRV_READY && DRV_SECTORS >= 0x5D8000u + 92160u;  /* the cells' end (drcell.c) */
}

/* -- the identity ---------------------------------------------------------------------------------------------- */

static int digirust_runs(void)
{
    const volatile u16 *p = (const volatile u16 *)DR_SITE;
    return p[0] == 0x4EF9u && p[1] == 0x4464u && p[2] == 0xC202u;
}

/* the magic, inverted: read through a volatile so the compiler never writes 'MTFW' into the image */
static volatile u32 magic_inv D_ = ~MT_FW_MAGIC;

static int stock_self(struct mt_self *s)
{
    if (!stock_desc[0]) {
        u32 m = ~magic_inv;
        drmt_copy(stock_desc + 4, stock_tail, sizeof stock_tail);
        stock_desc[1] = (u8)(m >> 16);
        stock_desc[2] = (u8)(m >> 8);
        stock_desc[3] = (u8)m;
        stock_desc[0] = (u8)(m >> 24);
    }
    return mt_desc_self(stock_desc, sizeof stock_desc, s);
}

int drmt_self(struct mt_self *s)
{
    if (!drmt_mem.member)
        return -1;
    if (drmt_mem.fallen)
        return stock_self(s);
    return mt_desc_self(drmt_desc, sizeof drmt_desc, s);
}

int mt112_self(struct mt_self *s)                /* boot112.c's name for it */
{
    return drmt_self(s);
}

int mt_me(struct mt_self *s)                     /* slotchk112.c's */
{
    return drmt_self(s);
}

u32 mt112_switched(void)
{
    return mt1_switches;
}

/* -- power-on -------------------------------------------------------------------------------------------------- */

/* at 0x400CF0F2 (drmt.S drmt_late), before stock reads the working project; DigiRust's loader ran long before */
void drmt_boot(void)
{
    struct mt_self me;
    drmt_mem.desc_ok = mt_desc_self(drmt_desc, sizeof drmt_desc, &me) == 0;
    drmt_mem.fallen = !digirust_runs();
    drdbg_boot(drmt_mem.fallen);                  /* the test channel's label says it (drdbg.c) */
    drmt_mem.member = drmt_mem.desc_ok;
    if (drmt_mem.member)
        mt112_boot();
}

/* -- the healthy report ------------------------------------------------------------------------------------------ */

#define MT_LOAD       0x47F00000u                /* the kernel (Multitone mt.h) */
#define MT_MARK       0x47F0FF00u
#define MT_MAGIC_HEAD 0x4D544B54u                /* 'MTKT' */
#define MT_WHY_BOOTED 1u
#define MT_ROOT       0x4D8000u                  /* the root (format MTRO) */
#define MT_DRV_END    0x5D8000u
#define MT_MAGIC_ROOT 0x4D54524Fu                /* 'MTRO' */
#define MT_VERSION    1u

struct mt_state_head { volatile u32 why, base, slot; };   /* Multitone mt.h struct mt_state's first words */
struct mt_head { u32 magic, build; const struct mt_state_head *state; u32 spare; };
struct mt_root { u32 magic, version, pick, pending, tries, last_why, spare, crc; };
_Static_assert(sizeof(struct mt_root) == 32u, "Multitone s1.h struct mt1_root: 8 words");

/* what the report did (also INFO's healthy words, guestrx.c MT_RX_NO_HEALTHY): 0 not yet, 1 not booted by the
 * kernel, 2 no +Drive, 3 the read failed, 4 the root not valid or not pending, 5 written, 6 the write failed */
u32 drmt_state D_ = 0;
u32 drmt_calls D_ = 0;
static u32 drmt_mono D_ = 0, drmt_last D_ = 0, drmt_polls D_ = 0, drmt_done D_ = 0;
/* the root sector's buffer: BSS, never the image (stock's +Drive read fills it by DMA; the RAM guard) */
static u8 drmt_sec[512] __attribute__((aligned(16)));

static int booted_by_kernel(void)
{
    const volatile struct mt_head *hd = (const volatile struct mt_head *)MT_LOAD;
    u32 st = (u32)hd->state;
    return hd->magic == MT_MAGIC_HEAD && st >= MT_LOAD && st < MT_MARK
        && ((const volatile struct mt_state_head *)st)->why == MT_WHY_BOOTED;
}

void drmt_healthy(void)
{
    struct mt_root *r = (struct mt_root *)drmt_sec;
    drmt_calls++;
    if (!booted_by_kernel()) {
        drmt_state = 1;
        return;
    }
    if (!DRV_READY || DRV_SECTORS < MT_DRV_END) {
        drmt_state = 2;
        return;
    }
    if (DRV_READ(MT_ROOT, 512u, drmt_sec)) {
        drmt_state = 3;
        return;
    }
    if (r->magic != MT_MAGIC_ROOT || r->version != MT_VERSION || r->crc != mt_crc32(drmt_sec, 28u) || !r->pending) {
        drmt_state = 4;                          /* never a root of our own making: stage 1 owns it */
        return;
    }
    r->pending = 0;
    r->tries = 0;
    r->crc = mt_crc32(drmt_sec, 28u);
    drmt_state = DRV_WRITE(MT_ROOT, 512u, drmt_sec) ? 6u : 5u;
}

void drmt_poll(void)
{
    if (drmt_done)
        return;
    u32 t = PANEL_TICK & 4095u;
    if (drmt_polls++)
        drmt_mono += (t - drmt_last) & 4095u;
    drmt_last = t;
    if (drmt_mono >= HEALTHY_TICKS) {
        drmt_done = 1;
        drmt_healthy();
    }
}

/* -- the UI loop ----------------------------------------------------------------------------------------------- */

int mt1_quest_poll(void *screen, int r);         /* s1quest.c: the LOAD / NEW question on a quiet main page */
void mt_slotchk_poll(void);                      /* slotchk112.c */
void mt_rx_poll(void);                           /* guestrx.c: RESTART */

/* the redraw test (0x4002E464, the screen its argument, its answer in d0 as stock's isDirty's) */
int drmt_ui(void *screen)
{
    int r = ISDIRTY(screen);
    drmt_poll();
    r |= dt_poll();                               /* the test channel (drdbg.c): its keys, the auto-disarm */
    mt_rx_poll();
    drmt_set_poll();
    if (!drmt_mem.member)
        return r;
    r = mt1_quest_poll(screen, r);
    if (mt112_armed)
        return r;
    mt_slotchk_poll();
    drmt_cells_poll();
    return r;
}
