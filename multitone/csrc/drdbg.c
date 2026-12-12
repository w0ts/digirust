/* DigiRust for Multitone: Wishes' test channel (vendor/csrc/devtest: devtest.c, whitelist.c; the SysEx commands 33..42
 * of dn2-wishes' docs/guides/tools/remote-ui-protocol.md), so a computer on USB can read the unit and, once armed, press
 * its keys: dn2-wishes' tools/dn2tools (TestChannel, dn2test, the screen) and scripts/remote_yes.py work unchanged.
 * Built as Multitone stage 1 builds it (csrc/multitone/s1dbg.c there, DT_STAGE1): BUILDINFO, SWITCH, PEEK (whitelist.c),
 * COUNTERS, TRACE, STATE, SCREEN (stock's frame buffers), ARM and KEY (SETTINGS and FUNC with a saving or clearing key
 * refused unless armed with the destructive flag). Not built: the profiler, the debug monitor (command 80) and the fault
 * records (status 2, CAPS says so), and the glass's inversion while armed (no edit of stock's glass sender).
 *
 * REMOTE CONTROL (drset.c, USB CONFIG) is the channel's set_remote: while OFF only the reads that show nothing of the
 * screen or memory answer (BUILDINFO, COUNTERS, TRACE, STATE, the switches' INFO and GET) and an armed channel disarms.
 * Nothing is armed at power-on; injection disarms after ARMTIME (300 s) without a command. Nothing here writes flash,
 * storage or the frame.
 *
 *   drmt_rx    the SysEx router's hook (drmt.S drmt_rx_hook, the MIDI task): the 7D 03 receiver (guestrx.c mt_rx),
 *              then F0 00 20 3C 7D 01 from USB, answered through stock's sender. Stock sees every message as before.
 *   dt_poll    from drmt_ui, every UI pass: the queued keys, their release, the auto-disarm.
 *
 * Whether DigiRust itself runs, from the Mac (the User, 2026-12-12: "you need to be able to debug alone"):
 *   - BUILDINFO's label: "digirust-mt" until the power-on check, then "digirust-on" (DigiRust installed itself) or
 *     "digirust-stock" (it fell back to plain stock 1.12: its hook at 0x40025BAA holds stock's bytes);
 *   - drmt_head, the chunk's first bytes (0x46740000, BUILDINFO's image start): 'DRST', version 1, then the addresses
 *     of drmt_mem (member, desc_ok, fallen, ...: drmt.h) and drmt_remote, for PEEK. */
#include "drmt.h"
#include "devtest.h"

#define SYSEX_SEND ((int (*)(const u8 *, u32, void *, u32))0x401236D2u)  /* stock's sender (buf, len, abort*, port) */
#define PORT_USB 2u
#define RQ_MAX 160u
#define SX_LEN 6u

struct drmt_head {
    u32 magic, version;
    struct drmt_mem *mem;
    u8 *remote;
};
const struct drmt_head drmt_head __attribute__((section(".text.entry"), used)) = {
    0x44525354u, 1u, &drmt_mem, &drmt_remote};   /* 'DRST' */

char dt_build_label[16] D_ = "digirust-mt";

/* drmt_boot (drmt.c), at the eMMC-ready point: what the label says from then on */
void drdbg_boot(u32 fallen)
{
    static const char on[] = "digirust-on", stock[] = "digirust-stock";
    const char *s = fallen ? stock : on;
    u32 k = 0;
    for (; s[k]; k++)
        dt_build_label[k] = s[k];
    for (; k < sizeof dt_build_label; k++)
        dt_build_label[k] = 0;
}

/* what devtest.c takes from Wishes, as stage 1 has it */
u8 ins_sel[16][2];                                /* no inserts: STATE's 32 bytes are zero (BSS) */

int smp_dsp_load(void)
{
    return 0;                                     /* (COUNTERS' DSP maximum stays 0: no sample link here) */
}

void put32(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v;
}

u32 get32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

void mon_poll(void)
{
}

u32 mon_rx(const u8 *rq, u32 n, u8 *rp, u32 r, u8 *st)
{
    (void)rq; (void)n; (void)rp;
    *st = 2;                                      /* no debug monitor */
    return r;
}

u32 prof_rx(const u8 *rq, u32 n, u8 *rp, u32 r, u8 *st)
{
    (void)rq; (void)n; (void)rp;
    *st = 2;                                      /* no profiler */
    return r;
}

extern u32 dt_rx(u32 cmd, const u8 *rq, u32 n, u8 *rp, u32 r, u8 *st);
extern int mt_rx(const u8 *msg, u32 len, u32 source);

static const u8 sx_hdr[SX_LEN] = {0xF0, 0x00, 0x20, 0x3C, 0x7D, 0x01};
static u8 rq[RQ_MAX];
static u8 rp[RQ_MAX];
static u8 tx[8u + RQ_MAX * 8u / 7u + 8u];

static u32 unpack7(const u8 *src, u32 n, u8 *dst, u32 room)   /* (Wishes' link.c) */
{
    u32 out = 0;
    while (n) {
        u8 top = *src++;
        n--;
        for (int k = 0; k < 7 && n; k++) {
            u8 b = *src++ & 0x7F;
            n--;
            if (top & (0x40 >> k))
                b |= 0x80;
            if (out < room)
                dst[out++] = b;
        }
    }
    return out;
}

static u32 pack7(const u8 *src, u32 n, u8 *dst)                 /* (Wishes' link.c) */
{
    u32 out = 0;
    while (n) {
        u8 *head = dst + out++;
        u8 top = 0;
        for (int k = 0; k < 7 && n; k++, n--) {
            u8 b = *src++;
            if (b & 0x80)
                top |= 0x40 >> k;
            dst[out++] = b & 0x7F;
        }
        *head = top;
    }
    return out;
}

__attribute__((optimize("no-jump-tables")))
static int is_ours(const u8 *msg)
{
    for (u32 k = 0; k < SX_LEN; k++)
        if (msg[k] != sx_hdr[k])
            return 0;
    return 1;
}

/* -> 1 when MSG was the test channel's (answered, or dropped as malformed), 0 when it is someone else's */
static int dbg_rx(const u8 *msg, u32 len, u32 source)
{
    if (source != 2u && source != 4u)
        return 0;                                 /* USB only (Wishes' link.c smp_rx) */
    if (len < SX_LEN + 1u || !is_ours(msg))
        return 0;
    if (len < 10u || len > 7u + (RQ_MAX * 8u) / 7u || msg[len - 1u] != 0xF7)
        return 1;
    u32 n = unpack7(msg + SX_LEN, len - 7u, rq, RQ_MAX);
    if (n < 3u)
        return 1;
    u8 cmd = rq[2];
    u32 r = 4;
    rp[0] = rq[0];
    rp[1] = rq[1];
    rp[2] = cmd | 0x80u;
    rp[3] = 0;
    if ((cmd >= 33u && cmd <= 43u && cmd != 39u) || cmd == 80u)
        r = dt_rx(cmd, rq, n, rp, r, &rp[3]);
    else
        rp[3] = 2;                                /* HELLO, TLM, the sample link's commands: not here */
    for (u32 k = 0; k < SX_LEN; k++)
        tx[k] = sx_hdr[k];
    u32 m = SX_LEN + pack7(rp, r, tx + SX_LEN);
    tx[m++] = 0xF7;
    SYSEX_SEND(tx, m, 0, PORT_USB);
    return 1;
}

/* the SysEx router's hook (drmt.S): the firmware receiver first, then the test channel */
void drmt_rx(const u8 *msg, u32 len, u32 source)
{
    if (!mt_rx(msg, len, source))
        dbg_rx(msg, len, source);
}
