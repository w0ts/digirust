/* DigiRust for Multitone: REMOTE CONTROL in SETTINGS > SYSTEM > USB CONFIG and its sector DRSS (w0ts, MIT; the
 * pattern of dn2-wishes csrc/devtest/usbcfg.c, REMOTE CONTROL alone).
 *
 * The setting: Multitone's receiver (guestrx.c) answers RESTART only while it is ON, as in Wishes and RIFT. Default
 * ON (no DRSS yet); a FACTORY RESET from the start-up menu turns it OFF. It is kept in DRSS, DigiRust's own settings
 * sector (the Multitone registry's format line 25): the first sector of DigiRust's +Drive range END-0xFFF..END-0x800
 * (registry line 6), END the device's last sector, so DRSS = the device's sectors - 0x1000. Read once when the +Drive
 * is up, written from the UI loop after a change. A device too small for a top range above the library (0x700000 +
 * 1 GiB) has no DRSS: the setting then lives in RAM only.
 *   DRSS: u32 'DRSS', u32 version 1, u32 flags (bit 0: REMOTE CONTROL OFF), u32 check (~w0 ^ w1 ^ w2), zeros.
 *
 * Stock's view (measured in the OS 1.12 image, as usbcfg.c): UsbConfigMenuView::rebuild (0x40104F42) adds its three
 * choices, each a MenuItem (0x54 bytes, built by 0x401173B8 from four std::function and -1, 8) handed to the view's
 * vtable slot 8, then puts the cursor back (vtable slot 0x1C, at 0x40105220). The jmp there (drusb.S drs_rebuild)
 * adds this row first. The four functions, in the constructor's order:
 *   label  std::string(MenuItem&)                 drusb.S drs_label: "REMOTE CONTROL"
 *   yes    void(MenuItem&)                         drs_yes: toggles
 *   draw   void(MenuItem&, Bitmap&, int x, int y)  drs_draw: stock's box, filled while ON
 *   turn   void(MenuItem&, int)                    drs_turn: > 0 ON, < 0 OFF
 * Each std::function is {functor storage (8), manager, invoker}: a functor kept as a heap pointer to the view,
 * managed by stock's own managers (0x401048A8: clone and free; the label's, empty, by 0x40104856), so the item copies
 * and frees them as it does stock's. While Outbox 8 handles USB, stock's rebuild adds nothing, and neither does this. */

#include "drmt.h"

#define DRSS_MAGIC     0x44525353u               /* 'DRSS' */
#define DRSS_VERSION   1u
#define DRSS_FROM_END  0x1000u                   /* DRSS = the device's sectors - 0x1000 = END - 0xFFF */
#define DRSS_REMOTE_OFF 1u
#define DRSS_FLOOR     (0x700000u + 0x200000u)   /* the library's start + its ceiling (the registry's top 1 GiB) */

/* operator new returns its pointer in d0; the compiler reads a returned pointer from a0: declared u32, cast */
#define OP_NEW    ((u32 (*)(u32))0x40120544u)
#define FN_FREE   ((void (*)(void *))0x40188366u)                  /* std::function's destructor */
#define MENU_ITEM ((void (*)(void *, void *, void *, void *, void *, int, int))0x401173B8u)
#define MGR_EMPTY ((void *)0x40104856u)                            /* the label lambda's manager (1-byte functor) */
#define MGR_VIEW  ((void *)0x401048A8u)                            /* a choice's lambda's manager (the view) */
#define BLIT      ((void (*)(void *, const void *, int, int, int))0x40115ADCu)
#define BOX_ICONS (*(u8 *volatile *)0x44645D84u)                  /* the box: +0 empty, +28 filled */
#define BOX_STRIDE 28
#define REBUILD   ((void (*)(void *))0x40104F42u)                  /* UsbConfigMenuView::rebuild */
#define ITEM_BYTES 0x54u

u8 drmt_remote D_ = 1;                           /* REMOTE CONTROL: 1 ON, 0 OFF */
static u8 set_dirty D_ = 0, set_loaded D_ = 0, set_reset_seen D_ = 0;
u32 drs_reads D_ = 0, drs_writes D_ = 0;         /* DRSS sectors read / written (the emulator's checks) */
u32 drs_items D_ = 0, drs_changes D_ = 0;        /* rows added, changes from the menu */
static u32 drs_sec[128] __attribute__((aligned(16)));   /* BSS, never the image (DMA) */

static u32 drss_sector(void)
{
    return DRV_READY && DRV_SECTORS > DRSS_FLOOR ? DRV_SECTORS - DRSS_FROM_END : 0u;
}

static u32 drss_check(const u32 *s)
{
    return ~s[0] ^ s[1] ^ s[2];
}

static void drss_read(void)
{
    u8 touched = set_dirty, r0 = drmt_remote;
    u32 s = drss_sector();
    set_loaded = 1;
    if (DRV_READ(s, 512u, drs_sec) == 0) {
        drs_reads++;
        if (drs_sec[0] == DRSS_MAGIC && drs_sec[1] == DRSS_VERSION && drs_sec[3] == drss_check(drs_sec))
            drmt_remote = (drs_sec[2] & DRSS_REMOTE_OFF) == 0;
    }
    if (touched)                                 /* changed before the +Drive was up: the player's value wins */
        drmt_remote = r0;
}

static void drss_write(void)
{
    u32 s = drss_sector();
    set_dirty = 0;
    for (int k = 0; k < 128; k++)
        drs_sec[k] = 0;
    drs_sec[0] = DRSS_MAGIC;
    drs_sec[1] = DRSS_VERSION;
    drs_sec[2] = drmt_remote ? 0u : DRSS_REMOTE_OFF;
    drs_sec[3] = drss_check(drs_sec);
    if (DRV_WRITE(s, 512u, drs_sec) == 0)
        drs_writes++;
}

/* from the UI loop, every pass */
void drmt_set_poll(void)
{
    if ((BOOT_FLAGS & BOOT_FACTORY_RESET) && !set_reset_seen) {
        set_reset_seen = 1;
        drmt_remote = 0;
        set_dirty = 1;
    }
    if (!drss_sector())
        return;
    if (!set_loaded)
        drss_read();
    if (set_dirty)
        drss_write();
}

/* -- the USB CONFIG row ---------------------------------------------------------------------------------------- */

struct fn { void *store, *pad, *manager, *invoker; };           /* std::function, 16 bytes */
extern void drs_label(void);                                    /* drusb.S: the label (a std::string by %a0) */

static void *view_of(void **store)                              /* the functor: a heap pointer to the view */
{
    return **(void ***)store;
}

/* a change: written by drmt_set_poll from the UI loop, and the view rebuilt as stock's choices do after theirs
 * (0x40105256), which draws it again with the cursor where it was. Rebuild frees the items, this one too: nothing of
 * the item or its functor is touched after it */
static void set(void *view, int on)
{
    if ((u8)on == drmt_remote)
        return;
    drmt_remote = (u8)on;
    set_dirty = 1;
    drs_changes++;
    REBUILD(view);
}

void drs_yes(void **store, void *item)
{
    (void)item;
    set(view_of(store), !drmt_remote);
}

void drs_turn(void **store, void *item, int delta)
{
    (void)item;
    if (delta)
        set(view_of(store), delta > 0);
}

void drs_draw(void **store, void *item, void *bitmap, int x, int y)
{
    (void)store;
    (void)item;
    BLIT(bitmap, BOX_ICONS + (drmt_remote ? BOX_STRIDE : 0), x + 11, y, 0);
}

static void make(struct fn *f, void *view, void *manager, void *invoker)
{
    f->pad = 0;
    f->manager = manager;
    f->invoker = invoker;
    if (view) {
        void **p = (void **)OP_NEW(4);
        *p = view;
        f->store = p;
    } else {
        f->store = (void *)OP_NEW(1);
    }
}

/* drusb.S drs_rebuild, from UsbConfigMenuView::rebuild after its three choices */
void drs_item(void *view)
{
    struct fn f[4];
    make(&f[0], 0, MGR_EMPTY, (void *)drs_label);
    make(&f[1], view, MGR_VIEW, (void *)drs_yes);
    make(&f[2], view, MGR_VIEW, (void *)drs_draw);
    make(&f[3], view, MGR_VIEW, (void *)drs_turn);
    void *item = (void *)OP_NEW(ITEM_BYTES);
    MENU_ITEM(item, &f[0], &f[1], &f[2], &f[3], -1, 8);
    void (*add)(void *, void *) = (*(void (***)(void *, void *))view)[2];   /* vtable slot 8 */
    add(view, item);
    for (int k = 3; k >= 0; k--)
        FN_FREE(&f[k]);
    drs_items++;
}
