/* DigiRust for Multitone: the layer's C (multitone/README.md). Linked at DRMT_LOAD by multitone/gen_layer_code.py.
 *
 * DigiRust itself is unchanged: its own loader (the BSS-clear hook at 0x400004B2) still installs it from the 2 MiB
 * block stock's allocator gives it at start-up. This layer is a second, separate CODE chunk, copied out by the
 * platform loader before that clear (multitone/build_layer.py), and it touches no DigiRust byte.
 *
 *   drmt_desc     the MTFW descriptor (the Multitone repository's spec/identity.md 3.4): registry line 6, w0ts .
 *                 DigiRust; the one copy in the build (the conformance kit finds it by its magic)
 *   drmt_ui       (drmt.S) stock 1.12's UI loop, its redraw test (0x4002E464 `jsr 0x4011D5D4`): drmt_poll, then
 *                 stock's own routine with the caller's arguments
 *   drmt_poll     every UI pass: after 30 s of UI, the healthy report, once
 *   drmt_healthy  booted by the Multitone kernel (its head at MT_LOAD, its state "booted"): the root's pending and
 *                 tries cleared, so stage 1 keeps booting this pick (spec/boot-rule.md 4). Booted directly (flashed
 *                 as the OS, or no stage 1), nothing is read or written.
 *
 * Only the root sector (0x4D8000) is ever written, only when it checks and is pending. Freestanding C for the
 * ColdFire (no libc); stock's block driver takes its own lock. */

typedef unsigned int u32;
typedef unsigned char u8;

#define D_ __attribute__((section(".data")))

#ifndef MT_FW_DESC
#error "MT_FW_DESC: the descriptor's bytes, passed by multitone/gen_layer_code.py"
#endif

const u8 drmt_desc[] __attribute__((aligned(4))) = MT_FW_DESC;

#define BLK_READ    ((int (*)(u32, u32, void *))0x4012C87Au)         /* stock 1.12: (sector, bytes, buf) -> 0 ok */
#define BLK_WRITE   ((int (*)(u32, u32, const void *))0x4012CA60u)
#define BLK_READY   (*(volatile u32 *)0x4461C68Cu)                   /* the +Drive is up */
#define BLK_SECTORS (*(volatile u32 *)0x4461C6B0u)                   /* its size, sectors */
#define PANEL_TICK  (*(volatile u32 *)0x466768B0u)                   /* the panel module's tick, 0..4095, wraps */
#define HEALTHY_TICKS 3630u                                          /* 30 s of UI */

#define MT_LOAD       0x47F00000u                                    /* the kernel (Multitone mt.h) */
#define MT_MARK       0x47F0FF00u
#define MT_MAGIC_HEAD 0x4D544B54u                                    /* 'MTKT' */
#define MT_WHY_BOOTED 1u
#define MT_ROOT       0x4D8000u                                      /* the root (format MTRO) */
#define MT_DRV_END    0x5D8000u
#define MT_MAGIC_ROOT 0x4D54524Fu                                    /* 'MTRO' */
#define MT_VERSION    1u

struct mt_state_head { volatile u32 why, base, slot; };             /* Multitone mt.h struct mt_state's first words */
struct mt_head { u32 magic, build; const struct mt_state_head *state; u32 spare; };
struct mt_root { u32 magic, version, pick, pending, tries, last_why, spare, crc; };
_Static_assert(sizeof(struct mt_root) == 32u, "Multitone s1.h struct mt1_root: 8 words");

/* what the report did, for the emulator's check: 0 not yet, 1 not booted by the kernel, 2 no +Drive, 3 the read
 * failed, 4 the root not valid or not pending, 5 written, 6 the write failed */
u32 drmt_state D_ = 0;
u32 drmt_calls D_ = 0;
static u32 drmt_mono D_ = 0, drmt_last D_ = 0, drmt_polls D_ = 0, drmt_done D_ = 0;
/* the root sector's buffer: in BSS (zeroed by the platform loader), never in the image: stock's +Drive read fills it
 * by DMA, and a DMA target inside the build's image is what the RAM guard forbids (2026-12-12, run GLK) */
static u8 drmt_sec[512] __attribute__((aligned(16)));

static u32 crc32(const u8 *b, u32 n)
{
    u32 c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *b++;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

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
    if (!BLK_READY || BLK_SECTORS < MT_DRV_END) {
        drmt_state = 2;
        return;
    }
    if (BLK_READ(MT_ROOT, 512u, drmt_sec)) {
        drmt_state = 3;
        return;
    }
    if (r->magic != MT_MAGIC_ROOT || r->version != MT_VERSION || r->crc != crc32(drmt_sec, 28u) || !r->pending) {
        drmt_state = 4;                          /* never a root of our own making: stage 1 owns it */
        return;
    }
    r->pending = 0;
    r->tries = 0;
    r->crc = crc32(drmt_sec, 28u);
    drmt_state = BLK_WRITE(MT_ROOT, 512u, drmt_sec) ? 6u : 5u;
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
