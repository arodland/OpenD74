/*
 * KISS in APRS mode (TH-D75 V1.03, menu 998). See research/aprs_kiss.md.
 *
 * The TNC mode stays APRS (1), so positions, messages, beacons and the digipeater are stock.
 *
 * Receive: the radio task posts every AX.25 frame raw in both modes, and the UI-task handler 0xC008BEF8 branches on
 * the mode. kiss_rx() runs it twice: once on its KISS branch (escape, send to the menu 983 port), then as stock. The
 * port is claimed as stock KISS mode does it (0xC004F73E slot 0), so CAT replies cannot mix into the KISS stream.
 *
 * Transmit: the stock KISS queue, carrier sense, persistence and key-up run unchanged; their mode checks are
 * answered here. APRS and KISS share the TX state (APTX) and never share a transmission: `own` is set while the one
 * on the air is KISS. During it APRS sees a busy channel, and the APRS packet type waiting to retry is put aside, so
 * the end of a KISS transmission is not taken for the end of a beacon or message. Whoever waits is served by the
 * stock channel-clear and slot timers (kiss_tick).
 *
 * Everything here runs in the UI task.
 */
#include <stdint.h>

#define TNC_MODE    (*(volatile uint8_t *)0xC23E59A4u)                      /* 0 off, 1 APRS, 2 KISS */
#define APTX        ((volatile uint8_t *)0xC23E56ACu)                       /* [0] 2 requested, 3 on air; [1] APRS packet type */
#define KS          ((volatile uint8_t *)0xC23E50DCu)                       /* [0] TX delay, [3] tail, [5] speed, [8] 0 idle,
                                                                               1 waiting, 2 on air; [9] frames given to the DSP */
#define KS_EMPTY    (*(volatile uint16_t *)0xC23E50F0u == *(volatile uint16_t *)0xC23E50F2u)     /* ring size == free */
#define KS_FRAME    (*(volatile uint8_t *)0xC23BF95Eu)                      /* 0 = a frame is unpacked and waiting, else 0x5F */
#define NO_FRAME    0x5Fu

#define STOCK_RX    ((void (*)(void *, void *))0xC008BEF9u)
#define STOCK_TAIL  ((void (*)(void))0xC008B529u)
#define PORT_CLAIM  ((void (*)(uint32_t, uint32_t))0xC004F73Fu)             /* slot (0 = KISS), on; repeats are no-ops */
#define KS_INIT     ((void (*)(void))0xC008AF0Du)                           /* empty queue, parameters from the menus */
#define KS_PARAMS   ((void (*)(void))0xC008B089u)                           /* TX delay, tail, speed to the radio task */
#define STOCK_CMD   ((void (*)(void *, void *))0xC008AFA5u)
#define STOCK_TRY   ((void (*)(void *))0xC008AFF1u)                         /* carrier sense, persistence, key up or append */
#define KS_NEXT     ((int (*)(void *))0xC008B405u)                          /* unpack the next frame and try it; 0 = there was one */
#define APRS_TRY    ((void (*)(void *))0xC0087DE5u)
#define APRS_END    ((void (*)(void *))0xC0087EFDu)
#define APTX_SET    ((void (*)(uint32_t))0xC0087B5Bu)
#define CHAN_BUSY   ((uint32_t (*)(void))0xC003DD8Bu)
#define SLOT_TIMER  ((void (*)(uint32_t))0xC00495D5u)                       /* x 10 ms, ends in kiss_tick */

#define RETRY_TICKS 100u
#define RETRY_MAX   10u                         /* key-ups refused by the radio before a frame is dropped */
#define MIN_DATA    18u                         /* C0 00, 15 bytes (two addresses, control), C0 */

uint32_t kiss_aprs(void);                       /* menu.c: the stored setting */
static uint8_t kiss_on;                         /* APRS mode with the setting on */
static uint8_t kiss_pass;                       /* the RX handler is on its KISS run */
static uint8_t own;                             /* the current transmission is KISS */
static uint8_t drained;                         /* ... and the DSP has sent all of it: append nothing more */
static uint8_t aprs_type;                       /* APTX[1] put aside while own */
static uint8_t tries;

/* ---- receive ---- */
uint32_t kiss_mode(void)                        /* replaces bl c003dcd0 @ 0xC008BF00 (mode getter in the handler) */
{
    return kiss_pass ? 2u : TNC_MODE;
}

void kiss_rx(void *msg, void *ctx)              /* replaces bl c008bef8 @ 0xC0049E4E */
{
    if (kiss_on) {
        kiss_pass = 1;
        STOCK_RX(msg, ctx);
        kiss_pass = 0;
    }
    STOCK_RX(msg, ctx);
}

/* ---- mode and setting ---- */
void kiss_sync(void)                            /* mode or setting changed. In mode 2 stock owns the claim and queue */
{
    uint8_t on = TNC_MODE == 1 && kiss_aprs(), d = KS[0], t = KS[3], s = KS[5];
    if (TNC_MODE != 2) {
        if (on != kiss_on) {
            KS_INIT();
            tries = 0;
            if (!on && (KS[0] != d || KS[3] != t || KS[5] != s)) KS_PARAMS();   /* undo what the host had set */
        }
        PORT_CLAIM(0, on);
    }
    kiss_on = on;
}

void kiss_modeset(void)                         /* replaces bl c008b528 @ 0xC003E254 (end of set-mode, also at boot) */
{
    STOCK_TAIL();
    kiss_sync();
}

/* ---- from the host ---- */
uint32_t kiss_accept(void)                      /* replaces bl c008af90 @ 0xC018DA7A */
{
    return kiss_on || TNC_MODE == 2;
}

void kiss_cmd(uint8_t **msg, void *ctx)         /* replaces bl c008afa4 @ 0xC018DA86: {u16 len @12, C0 cmd ... C0 @16} */
{
    const uint8_t *m = *msg;
    if (kiss_on) {
        if (m[17] == 0xFF) return;              /* "exit KISS" would switch APRS off */
        if (m[17] == 0 && (uint32_t)(m[12] | m[13] << 8) < MIN_DATA) return;
    }
    STOCK_CMD(msg, ctx);
}

/* ---- transmit ---- */
uint32_t kiss_tx_mode(void)                     /* mode getter in the TX progress handlers: whose transmission is it */
{
    return own ? 2u : TNC_MODE;
}

uint32_t kiss_q_mode(void)                      /* mode getter in the "KISS queue not empty" test 0xC008B110 */
{
    return kiss_on ? 2u : TNC_MODE;
}

uint32_t kiss_busy(void)                        /* channel busy, as APRS sees it (bl c003dd8a @ 0xC0087DEE) */
{
    /* also between a key-up request and its ack, when the stock flag is not set yet: the slot timer (armed by KISS too)
       would make APRS key up twice and forget the packet type of the first */
    return own || (kiss_on && (APTX[0] == 2 || APTX[0] == 3)) ? 1u : CHAN_BUSY();
}

void kiss_try(void *ctx)                        /* a frame is waiting; replaces bl c008aff0 @ 0xC008B446 */
{
    uint32_t on_air;
    if (!kiss_on) { STOCK_TRY(ctx); return; }
    if (KS_FRAME) return;
    if (own && KS[8] == 0) drained = 1;         /* the DSP reported the end: wait for the next transmission */
    on_air = APTX[0] == 2 || APTX[0] == 3;
    if (drained || (on_air && !own)) return;
    STOCK_TRY(ctx);
    if (on_air || KS_FRAME == 0) return;        /* appended, or still waiting (busy, persistence) */
    if (APTX[0] == 2) {
        own = 1;
        tries = 0;
        aprs_type = APTX[1];
        APTX[1] = 0;
        return;
    }
    if (++tries <= RETRY_MAX) KS_FRAME = 0;     /* refused: stock drops the frame here, keep it for a while */
    else tries = 0;
    SLOT_TIMER(RETRY_TICKS);
}

static void kiss_done(void)                     /* never key up from here: stock resets the UI state after the handler */
{
    own = 0;
    drained = 0;
    if (TNC_MODE == 1 && !APTX[1]) APTX[1] = aprs_type;
    if (!kiss_on) return;
    KS[9] = 0;
    KS[8] = KS_FRAME == 0 || !KS_EMPTY;
    if (KS[8]) SLOT_TIMER(RETRY_TICKS);
}

void kiss_tick(void *ctx)                       /* channel-clear and slot timers; replaces bl c0087de4 @ 0xC003E902 / 99E */
{
    if (own && APTX[0] == 0) kiss_done();       /* stock dropped the transmission without an end event */
    APRS_TRY(ctx);
    if (!kiss_on || own) return;
    if (KS_FRAME == 0) kiss_try(ctx);
    else KS[8] = KS_NEXT(ctx) == 0;
}

void kiss_txend(void *ctx)                      /* replaces bl c0087efc @ 0xC003E83A / 866 */
{
    uint8_t t;
    if (!own) { APRS_END(ctx); return; }
    t = APTX[1];                                /* normally 0; a beacon asked for by key meanwhile */
    APTX[1] = 0;
    APRS_END(ctx);
    APTX[1] = t;
    kiss_done();
}

void kiss_nack(uint32_t v)                      /* key-up refused by the radio task; replaces bl c0087b5a @ 0xC003E820 */
{
    APTX_SET(v);
    if (own) kiss_done();
}
