/*
 * TH-D74 ARM-side DMR caller-ID display (Thumb, ARM926EJ-S), placed in the
 * unused 0xFF padding of the FIRMWARE image (copied to RAM at boot).
 *
 * Installed by replacing state-machine handler-table entry 92 (0xc011a058),
 * the DSP-message handler 0xc00c2cc9, with dmr_dsp_handler(). Stock code only
 * acts on DSP message commands >= 0x80; the DSP patch sends class 0 / cmd 0x5A
 * carrying the decoded DMR Link Control, which we turn into a pop-up using the
 * firmware's own widget API (as used for "<< Tuned >>"). Every call then
 * continues into the original handler, so stock behaviour is unchanged.
 *
 * cmd 0x5A (DMR) payload: src[3] dst[3] (big-endian), flco, band, fid, dt, phase, 0
 * cmd 0x5B (YSF) payload: source callsign[10] (space padded), band, DG-ID
 * cmd 0x5D (NXDN) payload: src[2] dst[2] (big-endian), group, band, RAN, kind
 * cmd 0x59 (P25) payload: src[3] dst[3] (big-endian), LCF, band, NAC[2]
 * cmd 0x5F (M17) payload: src[6] dst[6] (base-40 callsigns, big-endian), band, type[2], kind
 * cmd 0x5E (POCSAG page chunk, 16 B) see dmr/dsp/hook.c pg_send
 * cmd 0x5C (call ended) payload: band; erases our pop-up the way stock erases
 *   "<< Tuned >>" (0xc0034678: post type 1 with spaces, clear the pop-up flag)
 */
#include <stdint.h>

#ifdef D75                                 /* TH-D75 V1.03 addresses: re/d75_arm_notes.md */
#define DSP_MSG_HDR   (*(volatile uint32_t *)0xC23E457Cu)   /* 0xc23e4558 + 0x24 */
#define DSP_MSG_DATA  ((volatile uint8_t *)0xC23E4580u)
#else
#define DSP_MSG_HDR   (*(volatile uint32_t *)0xC235CB34u)   /* 0xc235cb10 + 0x24 */
#define DSP_MSG_DATA  ((volatile uint8_t *)0xC235CB38u)
#endif

typedef uint64_t (*handler_t)(uint32_t, uint32_t, uint32_t, uint32_t);
typedef void (*widget_init_t)(uint8_t *w, int type, const char *text);
typedef int  (*widget_post_t)(uint8_t *w);

typedef uint32_t (*getter_t)(void);
typedef void (*setter_t)(uint32_t);
#ifdef D75
#define ORIG_HANDLER ((handler_t)0xc00d37e1u)
#define POPUP_FLAG_SET ((setter_t)0xc0037f23u)
#define POPUP_FLAG_GET ((getter_t)0xc0037f1du)
typedef void (*lamp3_t)(uint32_t, uint32_t, uint32_t);       /* third argument is new on the D75; 0 = ask the stock state */
#define LAMP_REQUEST(a, b) ((lamp3_t)0xc003db73u)(a, b, 0)
#define SCREEN_A      ((getter_t)0xc0033c03u)
#define SCREEN_B      ((getter_t)0xc0033c1bu)
#define SCREEN_C      ((getter_t)0xc0033821u)
#define SCREEN_D      ((getter_t)0xc003382du)
#define DISP_GATE     (*(volatile uint8_t *)0xC23E5E80u)
#define TASK_STATE    (*(volatile uint8_t *)0xC23E456Du)
#define DISP_REFRESH ((void (*)(void))0xc003c181u)
#define WIDGET_INIT  ((widget_init_t)0xc0034321u)
#define WIDGET_POST  ((widget_post_t)0xc003c695u)
#define REGION_FN     0xc00844a9u
#define LAYOUT_A      (*(volatile uint8_t *)0xC23E5D40u)
#define LAYOUT_B      (*(volatile uint8_t *)0xC23E5D41u)
#define DISP_MODE     (*(volatile uint8_t *)0xC23E5E82u)
#define DISP_SEL      (*(volatile uint8_t *)0xC23E5E7Eu)
#define FREQ_GLYPHS   ((const uint32_t *)0xc015f534u)
#define NORM_GLYPHS   ((const uint32_t *)0xc015a5a0u)
#define SMALL_GLYPHS  ((const uint32_t *)0xc015fa10u)
#else
#define ORIG_HANDLER ((handler_t)0xc00c2cc9u)
#define POPUP_FLAG_SET ((setter_t)0xc0033cefu)    /* stock: set after posting "<< Tuned >>" */
#define POPUP_FLAG_GET ((getter_t)0xc0033ce9u)
/* stock backlight request (as used by key handlers): (0, 0) = light up per the
 * Backlight Control setting and (re)start the auto-off timer (timer 0x8f, owned
 * by the UI task). Low level: 0xc003975c -> ... -> 0xc00a8790 -> GPIO logical
 * pin 44 = GP7[6] (found by GPIO snapshot while pressing a key). */
typedef void (*lamp_t)(uint32_t, uint32_t);
#define LAMP_REQUEST  ((lamp_t)0xc003975du)
#define SCREEN_A      ((getter_t)0xc002fdcfu)     /* stock screen-id getters (0x5f compared) */
#define SCREEN_B      ((getter_t)0xc002fde7u)
#define SCREEN_C      ((getter_t)0xc002fa29u)
#define SCREEN_D      ((getter_t)0xc002fa35u)
#define DISP_GATE     (*(volatile uint8_t *)0xC235E2FAu)  /* display msg dropped when == 2 */
#define TASK_STATE    (*(volatile uint8_t *)0xC235CB25u)  /* DSP-msg task state */
#endif

/* debug record in free shared RAM (uncached on ARM), reported by the DSP over USB
 * (DSP debug build, status type 0). Build with CALLERID_DEBUG=1 to enable. */
#ifndef CALLERID_DEBUG
#define CALLERID_DEBUG 0
#endif
#define DBG ((volatile uint32_t *)0x80001F00u)
#define DBG_MAGIC 0xC1D0DB60u
/* stock "refresh display" request (0xc0037d4c): sends display-task event 0x600021, which
 * copies regions drawn by widget events (0x6000f1) to the LCD; stock calls it after drawing */
#ifndef D75
#define DISP_REFRESH ((void (*)(void))0xc0037d4du)
#define WIDGET_INIT  ((widget_init_t)0xc00304edu)
#define WIDGET_POST  ((widget_post_t)0xc0038265u)
#endif

/* text must stay valid after posting (the widget message carries the pointer) */
static char text[2][24];
static int which;

/* display region lookup (display task's FUN_c00789c8): returns descriptor
 * {x16, y16, rows, cols, ...} for a widget type in the current layout, or 0.
 * Types 0-2 = side A (band A), 3-5 = side B; the posted widget is silently
 * dropped by the display task unless the region exists and the text fits. */
typedef const uint8_t *(*region_t)(uint32_t);
#ifndef D75
#define REGION_FN     0xc00789c9u
#define LAYOUT_A      (*(volatile uint8_t *)0xC235E1C0u)
#define LAYOUT_B      (*(volatile uint8_t *)0xC235E1C1u)
#define DISP_MODE     (*(volatile uint8_t *)0xC235E2FCu)
#define DISP_SEL      (*(volatile uint8_t *)0xC235E2F8u)
#endif
#define REGION        ((region_t)REGION_FN)

#ifdef D75
/* Per-band receive mode for the DSP (rxmode_read() in dmr/dsp/hook.c), the D74 rule from ui.c without the UR
 * rule from ui.c: DV/DR channel -> the UR call's mode (DMR / YSF / NXDN / M17 / P25 target), else D-STAR only;
 * memory name starting DMR / YSF / NXDN / M17 / P25 -> that mode only; else FM + pager. Runs on every DSP message; the DSP sends an idle tick (cmd 0x6F) so it also runs between calls.
 * Addresses confirmed on the radio (re/d75_arm_notes.md). Writing "RXOF" to RXEN (tools/thd75mem.py poke
 * 80001F78 52584f46) stops the publishing until the next power-on, so RXCFG can be set by hand for tests. */
#define RXCFG         ((volatile uint32_t *)0x80001FC0u)
#define RXCFG_MAGIC   0x444D5852u       /* "RXMD" */
#define RXEN          (*(volatile uint32_t *)0x80001F78u)
#define RXOFF_MAGIC   0x464F5852u       /* "RXOF" */
enum { RXM_DMR = 1, RXM_YSF, RXM_NXDN, RXM_M17, RXM_DSTAR, RXM_FM, RXM_P25 };
#define BAND_CLASS(b) (*(volatile uint8_t *)(0xC23E4D9Cu + (b) * 0x14u + 2u))    /* 0 FM, 3 DV (live read) */
#define VM_STATE(b)   (*(volatile uint8_t *)(0xC23E2043u + (b) * 0x10u))         /* 0 VFO, 1 memory (live read) */
#define MEM_CH(b)     (*(volatile uint16_t *)(0xC23E4D30u + (b) * 2u))           /* memory channel (live read) */
#define MEM_COUNT     1000u
#define MEM_NAME(i)   ((const volatile uint8_t *)(0xC0C10000u + (i) * 16u))      /* as on the D74 (live read) */
#define UR_CALL(b)    ((const volatile uint8_t *)(0xC23E370Fu + (b) * 0x28u))    /* see the transmit block below */
#include "urparse.h"
#define SINGLE_FLAG   (*(volatile uint8_t *)0xC23E2086u)                         /* 1 = single-band display (D74 0xC235ABB6) */
static int name_has(const volatile uint8_t *n, const char *p)
{
    for (; *p; p++, n++) { uint8_t c = *n; if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 32); if (c != (uint8_t)*p) return 0; }
    return 1;
}
static uint32_t rx_mode(uint32_t band)
{
    uint8_t cls = BAND_CLASS(band);
    int dv = cls == 2 || cls == 3;
    /* Dual-band display: band A stays stock (two bands decoding at once overran the DSP and reset the radio).
       Single band: the band on screen follows the full rule, so band A can receive what it transmits. */
    if (band == 0 && !SINGLE_FLAG) return dv ? RXM_DSTAR : RXM_FM;
    if (dv) {                                       /* DV/DR: the UR call picks the mode, as for transmit */
        urmode_t m;
        parse_ur(band, &m);
        return m.kind == 5 ? RXM_P25 : m.kind >= 1 && m.kind <= 4 ? (uint32_t)m.kind : RXM_DSTAR;
    }
    if (VM_STATE(band) == 1) {
        uint32_t i = MEM_CH(band);
        if (i < MEM_COUNT) {
            const volatile uint8_t *n = MEM_NAME(i);
            if (name_has(n, "DMR")) return RXM_DMR;
            if (name_has(n, "YSF")) return RXM_YSF;
            if (name_has(n, "NXDN")) return RXM_NXDN;
            if (name_has(n, "M17")) return RXM_M17;
            if (name_has(n, "P25")) return RXM_P25;
        }
    }
    return RXM_FM;
}
static void publish_rxcfg(void)
{
    uint32_t a = rx_mode(0), b = rx_mode(1);
    if (RXCFG[0] == RXCFG_MAGIC && RXCFG[1] == a && RXCFG[2] == b) return;
    RXCFG[1] = a; RXCFG[2] = b;
    RXCFG[0] = RXCFG_MAGIC;
}
#endif

#ifdef D75
/* ---- transmit target and own settings without the menus (ui.c / menu.c / trim.c are not ported yet) ----
 * UR call of a band: +0xF in its channel record 0xC23E3700 + band*0x28 (same layout as the D74's 0xC235C1A0;
 * live read shows "CQCQCQ" there). Settings 0x10E4..0x10FF are unused on the D75 too (0xFF in the mirror), so
 * the D74 formats are kept: 0x10F0 DMR ID {id, ~id}, 0x10EC {sel, ~sel, s16 learned Hz} with sel bit 7 = simplex
 * hotspot, sel bits 0..5 = manual trim (0 = use the learned value). */
#define SET_RD   ((int (*)(uint32_t, uint32_t, void *))0xc0011611u)
#define SET_WR   ((int (*)(uint32_t, uint32_t, const void *))0xc00116c7u)
#define TXCFG    ((volatile uint32_t *)0x80001F80u)
#define TXCAL    ((volatile uint32_t *)0x80001FB0u)
typedef struct { uint8_t sel, nsel; int16_t learned; } trim_set_t;
static void trim_read(trim_set_t *t)
{
    SET_RD(0x10ECu, 4, t);
    if ((uint8_t)~t->nsel != t->sel || (t->sel & 0x40u) || (t->sel & 0x3Fu) >= 42) { t->sel = 0; t->learned = 0x7FFF; }
    if (t->learned != 0x7FFF && (t->learned < -2000 || t->learned > 2000)) t->learned = 0x7FFF;
}
static uint32_t dmr_my_id(void)
{
    uint32_t v[2];
    SET_RD(0x10F0u, 8, v);
    return (v[1] == ~v[0] && v[0] - 1u < 16777215u) ? v[0] : 0;
}
/* as ui.c publish_txcfg, without M17 (not in the D75 DSP image) */
#define MY_SEL        (*(volatile uint8_t *)0xC0C002B0u)                 /* D-STAR MY callsign: the YSF source */
#define MY_CALL(i)    ((const volatile uint8_t *)(0xC0C002B1u + (uint32_t)(i) * 12u))
uint32_t nxdn_my_id(void);                      /* menu.c */
uint32_t p25_tx_nac(void);
static void publish_txcfg(void)
{
    urmode_t m;
    trim_set_t t;
    uint32_t mode, id, c[3];
    const volatile uint8_t *my = MY_CALL(MY_SEL < 6 ? MY_SEL : 0);
    int i;
    parse_ur(DISP_SEL & 1u, &m);
    trim_read(&t);
    mode = m.kind == 3 ? 3u | (uint32_t)m.flco << 8 | (uint32_t)m.slot << 24                    /* NXDN: RAN */
         : m.kind == 5 ? 5u | p25_tx_nac() << 8 | (uint32_t)m.flco << 20 | 1u << 21             /* P25: NAC, unit call */
                       : (uint32_t)m.kind | (uint32_t)m.flco << 8 | (uint32_t)m.slot << 16 | 1u << 24;   /* CC 1 */
    if (m.kind == 4) mode = 0;                    /* M17 target: the key-up stays D-STAR */
    if (m.kind == 1 && VM_STATE(DISP_SEL & 1u) == 1 && MEM_CH(DISP_SEL & 1u) < MEM_COUNT) {   /* "CC3" in the memory name */
        int cc = name_cc(MEM_NAME((uint32_t)MEM_CH(DISP_SEL & 1u)));
        if (cc >= 0) mode = (mode & ~(0xFFu << 24)) | (uint32_t)cc << 24 | 1u << 28;   /* bit 28: explicit (hook.c) */
    }
    for (i = 0; i < 12; i++) {
        uint8_t ch = i < 8 ? my[i] : ' ';
        if (ch < 0x21 || ch > 0x7E) ch = ' ';
        ((uint8_t *)c)[i] = ch;
    }
    if (t.sel & 0x80u) mode |= 1u << 31;
    id = m.kind == 3 ? nxdn_my_id() : dmr_my_id();
    if (TXCFG[0] == 0x54524D44u && TXCFG[1] == mode && TXCFG[2] == m.dst && TXCFG[3] == id
        && TXCFG[5] == c[0] && TXCFG[6] == c[1] && TXCFG[7] == c[2]) return;
    TXCFG[1] = mode; TXCFG[2] = m.dst; TXCFG[3] = id; TXCFG[4]++;
    TXCFG[5] = c[0]; TXCFG[6] = c[1]; TXCFG[7] = c[2];
    TXCFG[0] = 0x54524D44u;
}
/* settings write requested from the PC (tools/thd75mem.py setw): {"SETW", addr, len, data[16]}; only the free
 * bytes above are writable. Cleared when done. */
#define SETW     ((volatile uint32_t *)0x80001F40u)
static void setw_poll(void)
{
    uint8_t buf[16];
    uint32_t a, n, i;
    if (SETW[0] == 0x50454542u) {              /* "BEEP", id: development probe, stock beep by id (walk.c) */
        void walk_test_beep(uint32_t id);
        uint32_t id = SETW[1];
        SETW[0] = 0;
        walk_test_beep(id);
        return;
    }
    if (SETW[0] != 0x57544553u) return;
    a = SETW[1]; n = SETW[2];
    if (a >= 0x10E4u && n <= 16u && a + n <= 0x1100u) {
        for (i = 0; i < n; i++) buf[i] = ((const volatile uint8_t *)(SETW + 3))[i];
        SET_WR(a, n, buf);
    }
    SETW[0] = 0;
}

/* Digital TX frequency trim, the D74's trim.c tx_freq without the menu: TX on (0xC00D651C) passes the TX frequency
 * to 0xC006DDA4(hz, band); the BL at 0xC00D6540 comes here. A digital key-up (TXCFG kind 1..4 on a DV/DR PTT
 * band) is moved by TXCAL[3] Hz (tools/thd75mem.py poke; the DSP reads the same block for deviation). A DC
 * offset in the modulator cannot do this: the path is AC-coupled and the shift decays in about a second. */
#define TX_SET   ((void (*)(uint32_t, uint32_t))0xc006dda5u)
void tx_freq(uint32_t hz, uint32_t band)
{
    uint32_t kind = TXCFG[1] & 0xFFu, cls = BAND_CLASS(DISP_SEL & 1u);
    int32_t t = 0;
    if (TXCFG[0] == 0x54524D44u && kind >= 1 && kind <= 5 && (cls == 2 || cls == 3)) {   /* as trim.c: P25 too */
        trim_set_t s;
        trim_read(&s);
        if (TXCAL[0] == 0x4C435854u) t = (int32_t)TXCAL[3];                    /* calibration override */
        else if (s.sel & 0x3Fu) t = -1000 + (int32_t)((s.sel & 0x3Fu) - 1) * 50;
        else if (s.learned != 0x7FFF) t = s.learned;
    }
    if (t < -2000 || t > 2000) t = 0;
    TX_SET((uint32_t)((int32_t)hz + t), band);
}
#endif

static char *put_dec(char *p, uint32_t v)
{
    char t[10];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < 10);
    while (n) *p++ = t[--n];
    return p;
}


/* ---- glyph availability, mirroring the display task's renderer ----
 * FUN_c0077924(mode, type): widgets of type 0/2/3/5 in display modes 0/6 (and
 * type 5 in mode 4) are drawn with the "frequency" glyph set, table 0xc012dcfc
 * (per char 0x1f..0x7f: 12x24, 16x32, 24x48 bitmap pointers; NULL = no glyph;
 * 16x32 has only " #*-.0-9:ABCDEFHLMPRTUirz"). Other widgets use table
 * 0xc0128e1c (per char 0x20..0xdf: 8x16, 12x24; full ASCII); 16x32/24x48 are
 * blank there. Region byte 11 = font: 0 8x16, 1 12x24, 2 16x32, 3 24x48, 4 6x12. */
#ifndef D75
#define FREQ_GLYPHS   ((const uint32_t *)0xc012dcfcu)
#define NORM_GLYPHS   ((const uint32_t *)0xc0128e1cu)
#define SMALL_GLYPHS  ((const uint32_t *)0xc012e1d8u)
#endif

static int freq_set(int type)
{
    int m = DISP_MODE;
    if ((m == 0 || m == 6) && (type == 0 || type == 2 || type == 3 || type == 5)) return 1;
    return m == 4 && type == 5;
}

static int glyph_ok(int type, int font, char ch)
{
    unsigned u = (unsigned char)ch;
    if (u < 0x20 || u > 0x7e) return 0;
    if (freq_set(type))
        return font >= 1 && font <= 3 && FREQ_GLYPHS[(u - 0x1f) * 3 + (unsigned)(font - 1)] != 0;
    if (font == 0 || font == 1) return NORM_GLYPHS[(u - 0x20) * 2 + (unsigned)font] != 0;
    if (font == 4) return u - 0x20 < 0x3b && SMALL_GLYPHS[u - 0x20] != 0;
    return 0;
}

static int usable_cols(const uint8_t *r)
{
    int c = r[5];
    return c > 1 ? c - 1 : c;                     /* last column is not rendered (seen on HW) */
}

/* widest region among the side's widget types that can draw all of s; -1 if none */
static const uint8_t side_types[2][3] = { { 1, 0, 2 }, { 4, 3, 5 } };
static int pick(int side, const char *s, int need_glyphs)
{
    int i, best = -1, bc = 0;
    for (i = 0; i < 3; i++) {
        int t = side_types[side][i], n, ok = 1;
        const uint8_t *r = REGION((uint32_t)t);
        if (!r || !r[4]) continue;
        for (n = 0; s[n]; n++) if (need_glyphs && !glyph_ok(t, r[11], s[n])) { ok = 0; break; }
        if (ok && n <= usable_cols(r) && r[5] > bc) { bc = r[5]; best = t; }
    }
    return best;
}

static char *put_str(char *p, const char *q) { while (*q) *p++ = *q++; return p; }

static int last_type = -1;
static int popup_len;                             /* chars of our pop-up on screen (type 1), 0 = none */
static void post(int type, char *s)
{
    uint8_t w[24];
    int i, ret, n;
#ifdef D75
    if (DISP_MODE != 0 && DISP_MODE != 6) return; /* main screen only: mode 4 seen with a menu open (screen id A stays 0x5F there) */
#endif
    for (n = 0; s[n]; n++) ;
    if (type == 1) {                              /* cover a longer previous pop-up */
        if (POPUP_FLAG_GET() != 1) popup_len = 0;     /* stock replaced or erased it */
        while (n < popup_len && n < 23) s[n++] = ' ';
        s[n] = 0;
        popup_len = n;
    }
    for (i = 0; i < 24; i++) w[i] = 0;
    WIDGET_INIT(w, type, s);
    w[3] = (uint8_t)((w[3] & 0xF8) | 2);
    ret = WIDGET_POST(w);
    if (type == 1) POPUP_FLAG_SET(1);             /* as stock: keeps redraws from blanking it */
    DISP_REFRESH();                               /* push the drawn region to the LCD now */
    LAMP_REQUEST(0, 0);                           /* wake the display like a key press */
    last_type = type;
#if CALLERID_DEBUG
    DBG[2]++;
    DBG[3] = (uint32_t)(ret & 0xFF) | ((uint32_t)DISP_GATE << 8) | ((POPUP_FLAG_GET() & 0xFF) << 16) | ((uint32_t)TASK_STATE << 24);
    DBG[4] = (uint32_t)(type & 0xFF) | ((uint32_t)REGION((uint32_t)type)[5] << 8) | ((uint32_t)LAYOUT_A << 16) | ((uint32_t)LAYOUT_B << 24);
    DBG[1] = (DBG[1] & 0xFFFFu) | ((uint32_t)DISP_MODE << 16) | ((uint32_t)DISP_SEL << 24);
#else
    (void)ret;
#endif
}

/* DMR: "TG91 3211712" (or "#91 ..." where the font has no 'G'), shortened to fit;
 * if nothing fits, alternate "TG91" / "3211712" (the DSP repeats every 1.5 s) */
static void show_dmr(const volatile uint8_t *d)
{
    uint32_t src = ((uint32_t)d[0] << 16) | ((uint32_t)d[1] << 8) | d[2];
    uint32_t dst = ((uint32_t)d[3] << 16) | ((uint32_t)d[4] << 8) | d[5];
    int flco = d[6] & 0x3F, band = d[7] & 1, k, type = -1;
    static const char *const labels[2][3] = { { "TG", "#", "" }, { "PC", "P", "" } };
    char *s;
    which ^= 1;
    s = text[which];
    for (k = 0; k < 3 && type < 0; k++) {          /* label + dst + src */
        char *p = put_str(s, labels[flco == 3][k]);
        p = put_dec(p, dst); *p++ = ' ';
        p = put_dec(p, src); *p = 0;
        type = pick(band, s, 1);
    }
    for (k = 0; k < 3 && type < 0; k++) {          /* one at a time */
        char *p = s;
        if (d[10] & 1) { p = put_str(p, labels[flco == 3][k]); p = put_dec(p, dst); }
        else p = put_dec(p, src);
        *p = 0;
        type = pick(band, s, 1);
    }
    if (type >= 0) post(type, s);
}

/* YSF: payload = source callsign (10 chars, space padded), band, DG-ID.
 * Shown on the call's side if a line there can draw it, else on the other
 * side's lines as "B:CALLSIGN" (the large frequency font has no K, G, O, ...). */
static void show_ysf(const volatile uint8_t *d)
{
    int band = d[10] & 1, n = 10, i, type;
    char *s, *p;
    which ^= 1;
    s = text[which];
    while (n > 0 && (d[n - 1] == ' ' || d[n - 1] == 0)) n--;
    for (i = 0; i < n; i++) s[i] = (char)d[i];
    s[n] = 0;
    type = pick(band, s, 1);
    if (type < 0) {
        p = s; *p++ = band ? 'B' : 'A'; *p++ = ':';
        for (i = 0; i < n; i++) *p++ = (char)d[i];
        *p = 0;
        type = pick(band ^ 1, s, 1);
        if (type < 0) {                           /* best effort: own side, as many as fit */
            for (i = 0; i < n; i++) s[i] = (char)d[i];
            s[n] = 0;
            type = pick(band, s, 0);
        }
    }
    if (type >= 0) post(type, s);
}

/* call ended: erase our pop-up as stock erases "<< Tuned >>" (only while it is
 * still ours, i.e. the pop-up flag is set, and the main screen is showing) */
static char blank[24];                           /* blank[23] stays 0: empty string */
static void clear_call(void)
{
    uint8_t w[24];
    int i;
#if CALLERID_DEBUG
    /* DBG[12]: end messages received | pop-up flag << 8 | screen A << 16 | popup_len << 24 */
    DBG[12] = ((DBG[12] + 1u) & 0xFFu) | ((POPUP_FLAG_GET() & 0xFFu) << 8) | ((SCREEN_A() & 0xFFu) << 16)
              | ((uint32_t)popup_len << 24);
#endif
    if (popup_len && POPUP_FLAG_GET() == 1 && SCREEN_A() == 0x5f) {
        int r1, r2;
        for (i = 0; i < popup_len && i < 23; i++) blank[i] = ' ';
        blank[i] = 0;
        /* 1: spaces with the same alignment flags as the pop-up itself */
        for (i = 0; i < 24; i++) w[i] = 0;
        WIDGET_INIT(w, 1, blank);
        w[3] = (uint8_t)((w[3] & 0xF8) | 2);
        r1 = WIDGET_POST(w);
        /* 2: as stock 0xc0055bec (line blanked when no pop-up): empty text, default flags */
        for (i = 0; i < 24; i++) w[i] = 0;
        WIDGET_INIT(w, 1, blank + 23);
        r2 = WIDGET_POST(w);
        POPUP_FLAG_SET(0);
        DISP_REFRESH();                           /* without it the LCD keeps the old text until
                                                     some unrelated refresh (often 30 s+) */
#if CALLERID_DEBUG
        DBG[11] = 0xE5000000u | ((uint32_t)(r1 & 0xFF) << 8) | (uint32_t)(r2 & 0xFF);
#else
        (void)r1; (void)r2;
#endif
    }
    popup_len = 0;
}

/* r0-r3 are passed through untouched and the 64-bit result (r0:r1) returned,
 * since the stock handler consumes an incoming r3 and returns r0:r1. */
#ifdef UI_LINES
void ui_dmr(const volatile uint8_t *d);
void ui_ysf(const volatile uint8_t *d);
void ui_end(void);
void ui_nxdn(const volatile uint8_t *d);
void ui_page(const volatile uint8_t *d);
void ui_m17(const volatile uint8_t *d);
void ui_p25(const volatile uint8_t *d);
#endif

void walk_msg(const volatile uint8_t *d);       /* walk.c */
void walk_publish(void);

void mmdvm_dsp_req(const volatile uint8_t *d);
void mmdvm_tx_frame(const volatile uint8_t *d);

uint64_t dmr_dsp_handler(uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3)
{
    uint32_t h = DSP_MSG_HDR;
#ifdef D75
    if (RXEN != RXOFF_MAGIC) { publish_rxcfg(); publish_txcfg(); }
    setw_poll();
#endif
#ifndef D75                                /* the D75 has its own terminal mode */
    if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x61u) mmdvm_dsp_req(DSP_MSG_DATA);   /* MMDVM terminal: refill */
    else if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x62u) mmdvm_tx_frame(DSP_MSG_DATA);   /* MMDVM terminal: mic */
    else
#endif
    if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x60u) walk_msg(DSP_MSG_DATA);   /* walk the repeater */
    else walk_publish();
#if CALLERID_DEBUG
    if (DBG[0] != DBG_MAGIC) { DBG[0] = DBG_MAGIC; DBG[1] = 0; DBG[2] = 0; DBG[3] = 0; DBG[4] = 0; DBG[12] = 0; }
    DBG[1] = (DBG[1] & 0xFFFF0000u) | ((DBG[1] + 1u) & 0xFFFFu);
    {   /* hardware snapshot for locating the backlight control (GPIO OUT_DATA, Timer2/3) */
        int k;
        for (k = 0; k < 5; k++) DBG[5 + k] = *(volatile uint32_t *)(0x01E26014u + 0x28u * (uint32_t)k);
        DBG[10] = *(volatile uint32_t *)0x01F0C020u;   /* Timer2 TCR */
    }
#endif
#ifdef UI_LINES
    /* ui.c: call line on the main screen instead of the pop-up */
    if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x5Au)
        ui_dmr(DSP_MSG_DATA);
    else if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x5Bu)
        ui_ysf(DSP_MSG_DATA);
    else if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x5Cu)
        ui_end();
    else if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x5Du)
        ui_nxdn(DSP_MSG_DATA);
    else if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x5Eu)
        ui_page(DSP_MSG_DATA);
    else if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x5Fu)
        ui_m17(DSP_MSG_DATA);
    else if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x59u)
        ui_p25(DSP_MSG_DATA);
#else
    if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x5Au)
        show_dmr(DSP_MSG_DATA);
    else if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x5Bu)
        show_ysf(DSP_MSG_DATA);
    else if ((h & 0xFu) == 0 && ((h >> 8) & 0xFFu) == 0x5Cu)
        clear_call();
#endif
    return ORIG_HANDLER(a0, a1, a2, a3);
}
