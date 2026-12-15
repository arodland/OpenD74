/*
 * Received packets to the KISS port while in APRS mode (TH-D75 V1.03, receive only). See research/aprs_kiss.md.
 *
 * The TNC mode stays APRS (1), so positions, messages, beacons and the digipeater are stock. The radio task posts
 * every received AX.25 frame raw in both modes, and the UI-task handler 0xC008BEF8 branches on the mode. kiss_rx()
 * runs that handler twice: once on its KISS branch (escape, send to the menu 983 port), then as stock.
 * The port is claimed as stock KISS mode does it (0xC004F73E slot 0), so CAT replies cannot mix into the KISS
 * stream. Bytes from the host are dropped by the stock mode check (0xC008AF90).
 */
#include <stdint.h>

#define TNC_MODE    (*(volatile uint8_t *)0xC23E59A4u)                      /* 0 off, 1 APRS, 2 KISS */
#define STOCK_RX    ((void (*)(void *, void *))0xC008BEF9u)
#define STOCK_TAIL  ((void (*)(void))0xC008B529u)
#define PORT_CLAIM  ((void (*)(uint32_t, uint32_t))0xC004F73Fu)             /* slot (0 = KISS), on; repeats are no-ops */

uint32_t kiss_aprs(void);                       /* menu.c: the stored setting */
static uint8_t kiss_pass;                       /* UI task only */

uint32_t kiss_mode(void)                        /* replaces bl c003dcd0 @ 0xC008BF00 (mode getter in the handler) */
{
    return kiss_pass ? 2u : TNC_MODE;
}

void kiss_rx(void *msg, void *ctx)              /* replaces bl c008bef8 @ 0xC0049E4E */
{
    if (TNC_MODE == 1 && kiss_aprs()) {
        kiss_pass = 1;
        STOCK_RX(msg, ctx);
        kiss_pass = 0;
    }
    STOCK_RX(msg, ctx);
}

void kiss_sync(void)                            /* UI task: mode or setting changed. In mode 2 stock owns the claim */
{
    if (TNC_MODE != 2) PORT_CLAIM(0, TNC_MODE == 1 && kiss_aprs());
}

void kiss_modeset(void)                         /* replaces bl c008b528 @ 0xC003E254 (end of set-mode, also at boot) */
{
    STOCK_TAIL();
    kiss_sync();
}
