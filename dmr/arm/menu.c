/*
 * "DMR ID" menu item for the TH-D74 (V1.11): Configuration > System > 993 (new item 201, after 999 Reset).
 * See re/menu_notes.md (option A).
 *
 *  - the menu item table (201 x 16 B at 0xC012F138, code follows it) is relocated to menu_items[202]
 *    (stock bytes + item 201); its 6 literal references and 2 adr instructions are redirected, the
 *    item-count bounds raised by one and the System subgroup grown from 3 to 4 items;
 *  - item 201 is a stock text-entry item (kind 3) using the free editor descriptor 41 with a
 *    digits-only key map / character set and our get/set;
 *  - its label comes from a hook on the label getter 0xC0000238 (label indices cannot reach the
 *    patch area);
 *  - the value is stored at settings 0x10F0 as {id, ~id} (unused bytes of settings page 0x1000;
 *    saved to flash by the stock settings writer; erased / foreign data reads as "not set").
 */
#include <stdint.h>

#ifdef D75                                 /* TH-D75 V1.03: re/d75_arm_notes.md "Menu items" */
#define SET_RD   ((int (*)(uint32_t, uint32_t, void *))0xc0011611u)
#define SET_WR   ((int (*)(uint32_t, uint32_t, const void *))0xc00116c7u)
#define MEMCPY   ((void (*)(void *, const void *, uint32_t))0xc00113cbu)
#define LANG     ((int (*)(void))0xc0010ad9u)
#else
#define SET_RD   ((int (*)(uint32_t, uint32_t, void *))0xc0010825u)        /* addr, len, dst */
#define SET_WR   ((int (*)(uint32_t, uint32_t, const void *))0xc00108dbu)  /* addr, len, src; posts the flash save */
#define MEMCPY   ((void (*)(void *, const void *, uint32_t))0xc00105dfu)
#define LANG     ((int (*)(void))0xc000fd59u)                              /* 1 = Japanese */
#endif
#define DMRID_ADDR 0x10F0u
#define DMRID_MAX  16777215u

/* ---- relocated menu item table: the stock 201 entries + item 201 "DMR ID" ---- */
#ifndef MENU_SRC
#error "MENU_SRC: firmware image to copy the stock item table from"
#endif
#ifdef D75
/* D75: 221 stock items at 0xC014C1A8, ours are 221..226 (menu numbers 993..997 as on the D74, 998 = KISS in APRS mode). Row formatters:
   kind 3 0xC014D3D1, kind 0 0xC014D3B1 (the ones the stock items of those kinds use). No P25 NAC item yet: the
   text-editor table has three empty slots (51..53), a fourth needs the table relocated. */
__asm__(
    "    .section .rodata.menu_items, \"a\"\n"
    "    .balign 4\n"
    "    .global menu_items\n"
    "menu_items:\n"
    "    .incbin \"" MENU_SRC "\", 0x14c1a8, 3536\n"     /* 221 x 16 B */
    "    .hword 0x7F01\n    .byte 3, 0, 0, 0\n    .hword 0\n    .word 0\n    .word 0xc014d3d1\n"   /* 221 DMR ID */
    "    .hword 0x7F02\n    .byte 3, 0, 0, 0\n    .hword 0\n    .word 0\n    .word 0xc014d3d1\n"   /* 222 NXDN ID */
    "    .hword 0x7F03\n    .byte 3, 0, 0, 0\n    .hword 0\n    .word 0\n    .word 0xc014d3d1\n"   /* 223 Pager RIC */
    "    .hword 0x7F04\n    .byte 0, 0, 0, 0\n    .hword 0\n    .word 0\n    .word 0xc014d3b1\n"   /* 224 Digital TX Trim */
    "    .hword 0x7F05\n    .byte 0, 0, 0, 0\n    .hword 0\n    .word 0\n    .word 0xc014d3b1\n"   /* 225 DMR Hotspot */
    "    .hword 0x7F06\n    .byte 0, 0, 0, 0\n    .hword 0\n    .word 0\n    .word 0xc014d3b1\n"   /* 226 KISS in APRS mode */
    "    .text\n");
__attribute__((aligned(4))) const uint16_t str_map[] = { 168, 1, 62, 8, 96, 15, 98, 16, 101, 11, 118, 17, 119, 18, 122, 19,
                             108, 27, 110, 28, 113, 29,          /* stock pairs at 0xC0068AF8 */
                             221, 51, 222, 52, 223, 53, 0xFFFF, 0 };
#define EMPTY_KEYS ((const void *)0xc014fe28u)
#define EMPTY_CS { (const char *)0xc0150ef8u, 0, 0 }
#define ED_FIRST 51
#else
__asm__(
    "    .section .rodata.menu_items, \"a\"\n"
    "    .balign 4\n"
    "    .global menu_items\n"
    "menu_items:\n"
    "    .incbin \"" MENU_SRC "\", 0x12f138, 3216\n"     /* 201 x 16 B */
    /* item 201: label 0x7F01 (t0_label), kind 3 (text entry), visible, no enable check,
       row formatter 0xc013016f (stock kind-3: shows get()) */
    "    .hword 0x7F01\n"
    "    .byte 3, 0, 0, 0\n"
    "    .hword 0\n"
    "    .word 0\n"
    "    .word 0xc013016f\n"
    /* item 202: "NXDN ID" (label 0x7F02), same kind */
    "    .hword 0x7F02\n"
    "    .byte 3, 0, 0, 0\n"
    "    .hword 0\n"
    "    .word 0\n"
    "    .word 0xc013016f\n"
    /* item 203: "Pager RIC" (label 0x7F03), same kind */
    "    .hword 0x7F03\n"
    "    .byte 3, 0, 0, 0\n"
    "    .hword 0\n"
    "    .word 0\n"
    "    .word 0xc013016f\n"
    /* item 204: "Digital TX Trim" (label 0x7F04), kind 0 = list editor (130, trim.c), row formatter 0xc013014f
       (stock kind-0: shows the current option's text) */
    "    .hword 0x7F04\n"
    "    .byte 0, 0, 0, 0\n"
    "    .hword 0\n"
    "    .word 0\n"
    "    .word 0xc013014f\n"
    /* item 205: "Hotspot / Terminal" (label 0x7F05), kind 0 = list editor 131 (trim.c): DMR Duplex / DMR Simplex /
       MMDVM Terminal */
    "    .hword 0x7F05\n"
    "    .byte 0, 0, 0, 0\n"
    "    .hword 0\n"
    "    .word 0\n"
    "    .word 0xc013014f\n"
    /* item 206: "P25 NAC" (label 0x7F06), kind 3 (text entry, editor 47: hex) */
    "    .hword 0x7F06\n"
    "    .byte 3, 0, 0, 0\n"
    "    .hword 0\n"
    "    .word 0\n"
    "    .word 0xc013016f\n"
    "    .text\n");

/* text-editor item -> descriptor id map (stock pairs at 0xc005e614 + ours), 0xFFFF terminated */
__attribute__((aligned(4))) const uint16_t str_map[] = { 153, 1, 61, 8, 95, 15, 97, 16, 100, 11, 108, 17, 109, 18, 112, 19,
                             201, 41, 202, 42, 203, 43, 206, 47, 0xFFFF, 0 };
#define EMPTY_KEYS ((const void *)0xc011ea70u)
#define EMPTY_CS { (const char *)0xc011f87cu, 0, 0 }
#define ED_FIRST 41
#endif

/* digits-only key map (11 keys x 19 B multi-tap lists: keys 0..9, then the extra key) and
   character set (page 1 = the one stock uses for ASCII) */
static const char dig_keys[11][19] = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "" };
const void *const dig_cs1[6] = { EMPTY_KEYS, dig_keys, EMPTY_KEYS, EMPTY_KEYS, EMPTY_KEYS, EMPTY_KEYS };
typedef struct { const char *chars; uint16_t count, first; } cs_page_t;
const cs_page_t dig_cs2[6] = { EMPTY_CS, { "0123456789", 10, '0' }, EMPTY_CS, EMPTY_CS, EMPTY_CS, EMPTY_CS };
/* hex: keys 2 / 3 multi-tap to A-C / D-F (as on the stock callsign keypad) */
static const char hex_keys[11][19] = { "0", "1", "2ABC", "3DEF", "4", "5", "6", "7", "8", "9", "" };
const void *const hex_cs1[6] = { EMPTY_KEYS, hex_keys, EMPTY_KEYS, EMPTY_KEYS, EMPTY_KEYS, EMPTY_KEYS };
const cs_page_t hex_cs2[6] = { EMPTY_CS, { "0123456789ABCDEF", 16, '0' }, EMPTY_CS, EMPTY_CS, EMPTY_CS, EMPTY_CS };

/* ---- value ---- */
uint32_t dmr_my_id(void)                        /* 0 = not set; any task */
{
    uint32_t v[2];
    SET_RD(DMRID_ADDR, 8, v);
    return (v[1] == ~v[0] && v[0] - 1u < DMRID_MAX) ? v[0] : 0;
}

void dmrid_get(char *buf)                       /* editor / menu row: decimal, empty when not set */
{
    uint32_t id = dmr_my_id();
    char d[10];
    int n = 0;
    if (!id) { buf[0] = 0; return; }
    while (id && n < 10) { d[n++] = (char)('0' + id % 10u); id /= 10u; }
    while (n) *buf++ = d[--n];
    *buf = 0;
}

void dmrid_set(const char *buf)                 /* editor commit */
{
    uint32_t v = 0, w[2];
    int n = 0;
    while (n < 8 && buf[n] >= '0' && buf[n] <= '9') v = v * 10u + (uint32_t)(buf[n++] - '0');
    if (n && v - 1u < DMRID_MAX) { w[0] = v; w[1] = ~v; }
    else { w[0] = 0xFFFFFFFFu; w[1] = 0xFFFFFFFFu; }   /* empty / out of range: not set */
    SET_WR(DMRID_ADDR, 8, w);
}

/* NXDN ID (16-bit unit ID, Configuration > System > 994) and the P25 NAC setting (998): settings 0x10F8 as
   {w, ~w}, w = NXDN ID (bits 0..15, 0 = not set) | P25 NAC word << 16. The NAC word was always 0 in the older
   {id, ~id} format, which reads as "Auto, nothing learned"; erased flash (no valid pair) reads the same. */
#define NXDNID_ADDR 0x10F8u
#define P25_FIXED   0x8000u                     /* NAC word bit 15: fixed NAC (bits 0..11); else Auto, bits 0..11 =
                                                   the learned NAC (0 = none) */
#define NW_KISS     0x4000u                     /* NAC word bit 14: D75 menu 998 "KISS in APRS mode" (aprskiss.c) */
#define P25_NAC_DEFAULT 0x293u                  /* MMDVMHost default */
static void nx_read(uint32_t *id, uint32_t *nacw)
{
    uint32_t v[2];
    SET_RD(NXDNID_ADDR, 8, v);
    if (v[1] != ~v[0]) { *id = 0; *nacw = 0; return; }
    *id = v[0] & 0xFFFFu; *nacw = v[0] >> 16;
}
static void nx_write(uint32_t id, uint32_t nacw)
{
    uint32_t w[2];
    w[0] = (id & 0xFFFFu) | (nacw & 0xFFFFu) << 16; w[1] = ~w[0];
    SET_WR(NXDNID_ADDR, 8, w);
}
uint32_t nxdn_my_id(void)
{
    uint32_t id, nw;
    nx_read(&id, &nw);
    return id - 1u < 65535u ? id : 0;
}
void nxdnid_get(char *buf)
{
    uint32_t id = nxdn_my_id();
    char d[6];
    int n = 0;
    if (!id) { buf[0] = 0; return; }
    while (id && n < 6) { d[n++] = (char)('0' + id % 10u); id /= 10u; }
    while (n) *buf++ = d[--n];
    *buf = 0;
}
void nxdnid_set(const char *buf)
{
    uint32_t v = 0, id, nw;
    int n = 0;
    while (n < 5 && buf[n] >= '0' && buf[n] <= '9') v = v * 10u + (uint32_t)(buf[n++] - '0');
    nx_read(&id, &nw);
    nx_write(n && v - 1u < 65535u ? v : 0, nw);          /* empty / out of range: not set */
}

/* P25 NAC (998): "Auto" = the NAC of the last P25 call heard (0x293 until one is), or a fixed hex value */
uint32_t p25_tx_nac(void)
{
    uint32_t id, nw, n;
    nx_read(&id, &nw);
    n = nw & 0xFFFu;
    return (nw & P25_FIXED) ? n : n ? n : P25_NAC_DEFAULT;
}
void p25_nac_heard(uint32_t nac)                /* UI task; written only when it changes (flash wear) */
{
    uint32_t id, nw;
    nac &= 0xFFFu;
    nx_read(&id, &nw);
    if ((nw & P25_FIXED) || !nac || (nw & 0xFFFu) == nac) return;
    nx_write(id, nac | (nw & NW_KISS));
}
static const char hexd[16] = { '0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F' };
#define ED_TEXT ((char *)0xc235a8dcu)            /* the text editor's buffer (filled by get() on open) */
void nac_get(char *buf)                         /* menu row: "Auto" or 3 hex digits; editor: empty for Auto */
{
    uint32_t id, nw;
    nx_read(&id, &nw);
    if (!(nw & P25_FIXED)) {
        if (buf == ED_TEXT) { buf[0] = 0; return; }  /* the editor opens empty: type a NAC, or ENT keeps Auto */
        buf[0] = 'A'; buf[1] = 'u'; buf[2] = 't'; buf[3] = 'o'; buf[4] = 0; return;
    }
    buf[0] = hexd[(nw >> 8) & 15]; buf[1] = hexd[(nw >> 4) & 15]; buf[2] = hexd[nw & 15]; buf[3] = 0;
}
void nac_set(const char *buf)                   /* 1..4 hex digits <= FFF: fixed; anything else (empty, "Auto"): Auto */
{
    uint32_t v = 0, id, nw;
    int n = 0;
    for (;; n++) {
        char c = buf[n];
        int x = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (x < 0 || n >= 4) break;
        v = v * 16u + (uint32_t)x;
    }
    nx_read(&id, &nw);
    if (n && !buf[n] && v <= 0xFFFu) nx_write(id, P25_FIXED | v | (nw & NW_KISS));
    else if (nw & P25_FIXED) nx_write(id, nw & NW_KISS);   /* back to Auto (learn again) */
}

#ifdef D75
/* KISS in APRS mode (998): Off (default) / On */
void kiss_sync(void);                           /* aprskiss.c */
uint32_t kiss_aprs(void) { uint32_t id, nw; nx_read(&id, &nw); return (nw & NW_KISS) ? 1u : 0u; }
void kiss_aprs_set(uint32_t v)
{
    uint32_t id, nw;
    nx_read(&id, &nw);
    nx_write(id, (nw & ~NW_KISS) | (v ? NW_KISS : 0u));
    kiss_sync();
}
#endif

/* Pager RIC (21-bit POCSAG address, Configuration > System > 995): settings 0x10E4 as {ric, ~ric}.
   Set: only pages to this RIC become APRS-list messages with pop-up / beep (ui.c). 0 = not set: all pages do. */
#define RIC_ADDR 0x10E4u
#define RIC_MAX  2097151u
uint32_t pager_ric(void)
{
    uint32_t v[2];
    SET_RD(RIC_ADDR, 8, v);
    return (v[1] == ~v[0] && v[0] - 1u < RIC_MAX) ? v[0] : 0;
}
void ric_get(char *buf)
{
    uint32_t id = pager_ric();
    char d[8];
    int n = 0;
    if (!id) { buf[0] = 0; return; }
    while (id && n < 8) { d[n++] = (char)('0' + id % 10u); id /= 10u; }
    while (n) *buf++ = d[--n];
    *buf = 0;
}
void ric_set(const char *buf)
{
    uint32_t v = 0, w[2];
    int n = 0;
    while (n < 7 && buf[n] >= '0' && buf[n] <= '9') v = v * 10u + (uint32_t)(buf[n++] - '0');
    if (n && v - 1u < RIC_MAX) { w[0] = v; w[1] = ~v; }
    else { w[0] = 0xFFFFFFFFu; w[1] = 0xFFFFFFFFu; }
    SET_WR(RIC_ADDR, 8, w);
}

/* ---- label getter hook (0xC0000238: ldr r3,[pc,#0]; bx r3; .word t0_label|1) ---- */
#ifdef D75
static const char t0_ext[7][20] = { "DMR", "DMR ID", "NXDN ID", "Pager RIC", "Digital TX Trim", "DMR Hotspot", "KISS in APRS mode" };
#else
static const char t0_ext[7][20] = { "DMR", "DMR ID", "NXDN ID", "Pager RIC", "Digital TX Trim", "Hotspot / Terminal", "P25 NAC" };
#endif
void t0_label(char *dst, int idx)
{
    const char *s = (idx >= 0x7F00 && idx < 0x7F07) ? t0_ext[idx - 0x7F00]
                  : (const char *)0xc000026cu + idx * 0x28 + (LANG() == 1 ? 0x14 : 0);
    MEMCPY(dst, s, 0x14);
}

#ifdef D75
/* ---- voice guidance names for 993..997 (re/d75_arm_notes.md "Voice guidance") ----
 * The menu announcer 0xC0131470 speaks "menu", the three digits, then calls name[group][subgroup](cursor) from the
 * table at 0xC0171740 (16 words per group). Configuration > System is entry [9][9], 0xC0139B01: it names cursor 0
 * Language, 1 Version and 9 Reset (999) and says nothing for anything else, so our items were number only.
 * vg_sys_name replaces that entry and passes every other cursor to it.
 * Prompts are queued with 0xC0133954: 0..25 = the letters A..Z (stock spells "LED Control" this way), 26..35 = the
 * digits, 0x7F3 = the pause the stock text reader puts at a space. Word prompts taken from stock menu names:
 * 115 "TX" (TX Inhibit), 374 "Digital" (Digital Auto Reply, Digital Code). No recorded word exists for ID, Pager,
 * Trim or Hotspot, so those are spelled. */
#define VG_PUSH   ((void (*)(uint32_t))0xc0133955u)
#define VG_SYS    ((void (*)(uint32_t))0xc0139b01u)
#define VG_GAP    0x7F3u
#define VG_TX     115u
#define VG_DIGITAL 374u
void vg_spell(const char *s)                    /* "DMR ID": letters, a pause at each space (also trim.c) */
{
    for (; *s; s++) {
        if (*s >= 'A' && *s <= 'Z') VG_PUSH((uint32_t)(*s - 'A'));
        else if (*s >= '0' && *s <= '9') VG_PUSH((uint32_t)(*s - '0') + 26u);
        else if (*s == ' ') VG_PUSH(VG_GAP);
    }
}
void vg_sys_name(uint32_t cursor)               /* cursor 3..8 = items 221..226 = menus 993..998 */
{
    switch (cursor) {
    case 3: vg_spell("DMR ID"); break;
    case 4: vg_spell("NXDN ID"); break;
    case 5: vg_spell("PAGER RIC"); break;
    case 6: VG_PUSH(VG_DIGITAL); VG_PUSH(VG_TX); VG_PUSH(VG_GAP); vg_spell("TRIM"); break;
    case 7: vg_spell("DMR HOTSPOT"); break;
    case 8: vg_spell("KISS APRS"); break;      /* 998 KISS in APRS mode (aprskiss.c) */
    default: VG_SYS(cursor);
    }
}
#endif

/* ---- digits never multi-tap: after each key in our editor, the next key starts a new character ----
 * The editor's key handler 0xc005f5c8 leaves state[1] = 2 ("multi-tap pending": the same key again
 * cycles inside its list in the same cell). Our lists are single digits, so "33" would stay "3".
 * State 3 (stock: set after a character was chosen with the dial) makes the next key advance first.
 * Installed by retargeting the only call, bl @ 0xc005eba2. */
#ifdef D75
#define ED_STATE  ((volatile uint8_t *)0xc2214bb2u)
#define ED_BUF    ((volatile char *)0xc23e1e68u)
#define ED_KEY    ((int (*)(uint32_t, uint32_t))0xc0069b7du)
#else
#define ED_STATE  ((volatile uint8_t *)0xc2214c1au)          /* [0] editor id, [1] entry state, [3] cursor */
#define ED_BUF    ((volatile char *)0xc235a8dcu)            /* editor characters */
#define ED_KEY    ((int (*)(uint32_t, uint32_t))0xc005f5c9u)
#endif
int ed_key(uint32_t key, uint32_t arg)
{
    int r = ED_KEY(key, arg);
    if (ED_STATE[0] >= ED_FIRST && ED_STATE[0] <= ED_FIRST + 2 && ED_STATE[1] == 2) ED_STATE[1] = 3;
    if (ED_STATE[0] == 47 && ED_STATE[1] == 2) {             /* hex: only keys 2 / 3 multi-tap (2ABC, 3DEF) */
        char c = ED_BUF[ED_STATE[3]];
        if (!(c == '2' || c == '3' || (c >= 'A' && c <= 'F'))) ED_STATE[1] = 3;
    }
    return r;
}

#ifdef D75
/* ---- voice guidance in the 993..995 editors (re/d75_arm_notes.md "Voice guidance") ----
 * On a text-entry screen (type 8) the announcer 0xC01455FC asks 0xC0068C14 for the open editor id (ED_STATE[0]) and
 * switches on the stock ids; ours (51..53) are not in the switch, so nothing is said. Stock cases copy the item's
 * stored value with the editor's get() and read it with 0xC012D238(0, text), which spells it character by character.
 * That BL (0xC0145D7E) comes here: for ours we read the editor's own buffer instead (the digits typed so far, the
 * stored value when the editor has just opened) with the same reader, and return 0xFF, which no case matches. */
#define ED_ID     ((uint32_t (*)(void))0xc0068c15u)
#define VG_TEXT   ((void (*)(uint32_t, const char *))0xc012d239u)
uint32_t vg_ed_id(void)
{
    uint32_t id = ED_ID();
    char b[10];
    int n = 0, max;
    if (id < ED_FIRST || id > ED_FIRST + 2) return id;
    max = id == ED_FIRST ? 8 : id == ED_FIRST + 1 ? 5 : 7;      /* DMR ID, NXDN ID, Pager RIC: the descriptors' lengths */
    while (n < max && ED_BUF[n] >= '0' && ED_BUF[n] <= '9') { b[n] = ED_BUF[n]; n++; }
    b[n] = 0;
    VG_TEXT(0, b);
    return 0xFF;
}
#endif

/* ---- text-editor descriptors: the stock table (0xC0060240, 47 x 20 B) relocated with slot 47 appended ----
   {u8 maxlen, u8 jpflag, u8 jp2, u8 0, get(buf), set(buf), keymap pages, charset pages}. Slots 41..43 were empty in
   stock (DMR ID, NXDN ID, Pager RIC); 47 = P25 NAC. 9 literal references and one adr are repointed (Makefile). */
#ifndef D75                                /* D75: slots 51..53 are filled in place (Makefile), no relocation */
__asm__(
    "    .section .rodata.ed_desc, \"a\"\n"
    "    .balign 4\n"
    "    .global ed_desc\n"
    "ed_desc:\n"
    "    .incbin \"" MENU_SRC "\", 0x60240, 820\n"          /* slots 0..40 */
    "    .byte 8, 0x7f, 0x7f, 0\n"
    "    .word dmrid_get, dmrid_set, dig_cs1, dig_cs2\n"     /* 41 */
    "    .byte 5, 0x7f, 0x7f, 0\n"
    "    .word nxdnid_get, nxdnid_set, dig_cs1, dig_cs2\n"   /* 42 */
    "    .byte 7, 0x7f, 0x7f, 0\n"
    "    .word ric_get, ric_set, dig_cs1, dig_cs2\n"         /* 43 */
    "    .incbin \"" MENU_SRC "\", 0x605b0, 60\n"           /* slots 44..46 */
    "    .byte 4, 0x7f, 0x7f, 0\n"
    "    .word nac_get, nac_set, hex_cs1, hex_cs2\n"         /* 47 */
    "    .text\n");
#endif
