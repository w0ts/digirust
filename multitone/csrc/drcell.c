/* DigiRust for Multitone: the project settings' record (w0ts, MIT; dn2-wishes csrc/multitone/s1member.c's rule).
 *
 * A 14-byte link in the settings' stored tail (stored + 544: bytes stock's saver zeroes and its loader never reads),
 * the record in a cell DN2W (0x5D8000.., the kernel's format):
 *   LOAD (0x400DF58C, drmt.S drmt_ps_load_stub): the link remembered; the UI loop reads its cell;
 *   SAVE (0x400DF89E, drmt_ps_save_stub): the kernel's section brought up to date (mt_stamp: PID and MADE at the
 *   first stamped save, LAST = drmt_self's identity, USES = the live kits' sounds' machine types and the record's
 *   sections), the link written into the stored settings, the cell queued for the UI loop. Every other section is
 *   kept byte for byte. A record not read yet is never guessed: the link is written back as it was loaded.
 * DigiRust keeps no state of its own in a project: what it generates is stock's own data (kits, sounds, patterns)
 * saved by stock's savers, and it has no site in the settings' LOAD or SAVE; so its machine types are stock's
 * (0..4) and nothing is remapped. Stock's tasks run LOAD and SAVE: RAM only, interrupts masked for the hand-over.
 * The +Drive is read and written by the UI loop alone (drmt_cells_poll). */

#include "drmt.h"
#include "boot.h"

#define PS_LANE     544u                         /* the settings' link */
#define KIT0        0x4210D08Cu                  /* the live kits */
#define KIT_BYTES   23921u
#define KITS        129u
#define KIT_SOUND0  52u
#define SOUND_BYTES 1163u
#define SOUND_TYPE  0xDEu                        /* the live sound's machine type */

#define CELL0       0x5D8000u                    /* the cells (DN2W, the kernel's format) */
#define CELLS       92160u
#define CELL_MAGIC  0x444E3257u                  /* 'DN2W' */
#define CELL_VER    1u
#define KIND_PROJECT 5u
#define CHECK_XOR   0x57495348u
#define HEAD        20u
#define AT_CHECK    508u
#define PROBE       64u

static u8 rec[MT_REC_MAX] D_ __attribute__((aligned(4))) = {0};      /* the record (HAVE) */
static u8 link_in[MT_LINK_BYTES] D_ = {0};                           /* as LOADed or last SAVEd */
static struct mt_link want D_ __attribute__((aligned(4))) = {0};     /* the link to read (WANT) */
static u8 pend[MT_REC_MAX] D_ __attribute__((aligned(4))) = {0};     /* the record to file */
static u32 pend_len D_ = 0, pend_ver D_ = 0, pid_count D_ = 0;
/* the sectors stock's +Drive driver fills by DMA: BSS, outside the image (the RAM guard) */
static u8 csec[512] __attribute__((aligned(16)));
static u8 cwork[512] __attribute__((aligned(16)));

static u32 get32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static void put32(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
}

static u32 check(const u8 *p)
{
    u32 a = 1, b = 0, k;
    for (k = 0; k < AT_CHECK; k++) {
        a += p[k];
        b += a;
    }
    return (b << 16 ^ a) ^ CHECK_XOR;
}

static int cell_valid(const u8 *p)
{
    return get32(p) == CELL_MAGIC && p[4] == CELL_VER && (u32)(p[6] << 8 | p[7]) <= MT_REC_MAX
           && get32(p + AT_CHECK) == check(p);
}

static u32 cell_of(u32 h0, u32 i)
{
    return CELL0 + (h0 % CELLS + i) % CELLS;
}

/* -- what the live project uses -------------------------------------------------------------------------------- */

static void project_uses(struct mt_uses *u, const u8 *r, u32 len, u32 ver)
{
    mt_uses_clear(u);
    for (u32 n = 0; n < KITS; n++)
        for (u32 t = 0; t < 16u; t++) {
            u32 ty = *(volatile const u8 *)(KIT0 + KIT_BYTES * n + KIT_SOUND0 + SOUND_BYTES * t + SOUND_TYPE);
            if (ty < 0x80u)
                mt_uses_type(u, ty);             /* (a negative type is none) */
        }
    mt_uses_record(u, r, len, ver);
}

void mt112_uses(struct mt_uses *u)               /* boot112.c's view */
{
    static u8 copy_rec[MT_REC_MAX] D_ __attribute__((aligned(4)));
    u32 sr = drmt_mask(), len = 0, ver = 1;
    if (drmt_mem.rec_state == R_HAVE) {
        len = drmt_mem.rec_len;
        ver = drmt_mem.rec_ver;
        drmt_copy(copy_rec, rec, len);
    }
    drmt_unmask(sr);
    project_uses(u, copy_rec, len, ver);
}

/* -- the settings' LOAD and SAVE (stock's tasks: RAM only) ----------------------------------------------------- */

void drmt_ps_load(u32 live, const u8 *stored)
{
    struct mt_link k;
    (void)live;
    if (!drmt_mem.member)
        return;
    drmt_mem.loads++;
    u32 sr = drmt_mask();
    drmt_mem.gen++;
    drmt_copy(link_in, stored + PS_LANE, MT_LINK_BYTES);
    if (mt_link_decode(link_in, &k)) {
        want.h0 = k.h0;
        want.h1 = k.h1;
        want.len = k.len;
        want.version = k.version;
        drmt_mem.rec_state = R_WANT;
    } else {
        drmt_mem.rec_state = R_NONE;
        drmt_mem.rec_len = 0;
        drmt_mem.rec_ver = 1;
    }
    drmt_unmask(sr);
}

static void new_pid(u8 *pid, u32 live)
{
    u8 s[64];
    for (u32 k = 0; k < sizeof s; k++)
        s[k] = *(volatile const u8 *)(live + k);
    u32 a = mt_xxh32(s, sizeof s, FRAMES ^ ++pid_count);
    u32 b = mt_xxh32(s, sizeof s, a ^ 0x9E3779B9u ^ FRAMES);
    put32(pid, a);
    put32(pid + 4, b);
}

/* the new record handed to the UI loop (interrupts masked by the caller) */
static void publish(const u8 *work, u32 r, u32 ver, const u8 *link, u32 state, u32 len)
{
    int changed = state != R_HAVE || r != len || drmt_mem.rec_ver != ver;
    for (u32 i = 0; !changed && i < r; i++)
        changed = rec[i] != work[i];
    drmt_copy(rec, work, r);
    drmt_mem.rec_len = r;
    drmt_mem.rec_ver = ver;
    drmt_mem.rec_state = R_HAVE;
    drmt_copy(link_in, link, MT_LINK_BYTES);
    if (changed) {
        drmt_copy(pend, work, r);
        pend_len = r;
        pend_ver = ver;
        drmt_mem.pend_seq++;
    }
}

void drmt_ps_save(u8 *stored, u32 live)
{
    static u8 work[MT_REC_MAX] D_ __attribute__((aligned(4)));
    struct mt_self me;
    struct mt_uses u;
    struct mt_link k;
    u8 pid[8], link[MT_LINK_BYTES];

    if (!drmt_mem.member)
        return;
    drmt_mem.saves++;
    u32 sr = drmt_mask();
    u32 state = drmt_mem.rec_state, len = drmt_mem.rec_len, ver = drmt_mem.rec_ver;
    if (state == R_HAVE)
        drmt_copy(work, rec, len);
    drmt_copy(link, link_in, MT_LINK_BYTES);
    drmt_unmask(sr);
    if (state == R_WANT || state == R_BAD) {
        drmt_copy(stored + PS_LANE, link, MT_LINK_BYTES);   /* not read: kept as loaded */
        drmt_mem.kept++;
        return;
    }
    if (state == R_NONE) {
        len = 0;
        ver = 1;
    }
    if (drmt_self(&me)) {
        drmt_mem.skips++;
        return;
    }
    project_uses(&u, work, len, ver);
    new_pid(pid, live);
    int r = mt_stamp(work, len, &ver, MT_REC_MAX, me.id, &u, pid);
    if (r <= 0) {
        if (state == R_HAVE)
            drmt_copy(stored + PS_LANE, link, MT_LINK_BYTES);
        drmt_mem.skips++;
        return;
    }
    mt_hash(work, (u32)r, &k.h0, &k.h1);
    k.len = (u32)r;
    k.version = ver;
    mt_link_encode(link, &k);
    drmt_copy(stored + PS_LANE, link, MT_LINK_BYTES);
    drmt_mem.stamps++;
    if (drmt_mem.fallen)
        drmt_mem.stock_stamps++;
    sr = drmt_mask();
    publish(work, (u32)r, ver, link, state, len);
    drmt_unmask(sr);
}

/* -- the UI loop: the cells ------------------------------------------------------------------------------------ */

static int cell_matches(const struct mt_link *k)
{
    u32 n = (u32)(csec[6] << 8 | csec[7]), h0, h1;
    if (get32(csec + 8) != k->h0 || get32(csec + 12) != k->h1 || n != k->len)
        return 0;
    mt_hash(csec + HEAD, n, &h0, &h1);
    return h0 == k->h0 && h1 == k->h1 && mt_rec_valid(csec + HEAD, n, k->version);
}

static void read_want(void)
{
    u32 sr = drmt_mask();
    struct mt_link k;
    k.h0 = want.h0;
    k.h1 = want.h1;
    k.len = want.len;
    k.version = want.version;
    u32 gen = drmt_mem.gen;
    drmt_unmask(sr);
    u32 found = 0;
    for (u32 i = 0; i < PROBE; i++) {
        if (DRV_READ(cell_of(k.h0, i), 512u, csec)) {
            drmt_mem.io_fails++;
            return;
        }
        drmt_mem.cells_read++;
        if (!cell_valid(csec))
            break;
        if (cell_matches(&k)) {
            found = 1;
            break;
        }
    }
    sr = drmt_mask();
    if (gen == drmt_mem.gen && drmt_mem.rec_state == R_WANT) {
        if (found) {
            drmt_copy(rec, csec + HEAD, k.len);
            drmt_mem.rec_len = k.len;
            drmt_mem.rec_ver = k.version;
            drmt_mem.rec_state = R_HAVE;
        } else {
            drmt_mem.rec_state = R_BAD;
        }
    }
    drmt_unmask(sr);
}

static void cell_make(u32 *seq, u32 *h0, u32 *h1)
{
    u32 sr = drmt_mask();
    u32 len = pend_len, ver = pend_ver;
    *seq = drmt_mem.pend_seq;
    for (u32 k = 0; k < 512u; k++)
        cwork[k] = 0;
    drmt_copy(cwork + HEAD, pend, len);
    drmt_unmask(sr);
    mt_hash(cwork + HEAD, len, h0, h1);
    put32(cwork, CELL_MAGIC);
    cwork[4] = CELL_VER;
    cwork[5] = KIND_PROJECT;
    cwork[6] = (u8)(len >> 8);
    cwork[7] = (u8)len;
    put32(cwork + 8, *h0);
    put32(cwork + 12, *h1);
    cwork[19] = ver == 2u ? 2u : 0u;
    put32(cwork + AT_CHECK, check(cwork));
}

static void write_pend(void)
{
    u32 seq, h0, h1;
    cell_make(&seq, &h0, &h1);
    for (u32 i = 0; i < PROBE; i++) {
        u32 s = cell_of(h0, i);
        if (DRV_READ(s, 512u, csec)) {
            drmt_mem.io_fails++;
            return;
        }
        drmt_mem.cells_read++;
        if (cell_valid(csec)) {
            if (get32(csec + 8) == h0 && get32(csec + 12) == h1) {
                drmt_mem.cells_found++;
                drmt_mem.done_seq = seq;
                return;
            }
            continue;
        }
        if (DRV_WRITE(s, 512u, cwork)) {
            drmt_mem.io_fails++;
            return;
        }
        drmt_mem.cells_written++;
        drmt_mem.done_seq = seq;
        return;
    }
    drmt_mem.lost++;
    drmt_mem.done_seq = seq;
}

void drmt_cells_poll(void)
{
    if (!drmt_drive_ok())
        return;
    if (drmt_mem.rec_state == R_WANT)
        read_want();
    else if (drmt_mem.pend_seq != drmt_mem.done_seq)
        write_pend();
}
