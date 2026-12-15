# APRS and KISS at the same time: feasibility (D74 V1.11, D75 V1.03)

Static analysis (the D75 receive part is built, see the end). Verdict: feasible on both, ARM only, no DSP change. Easier on the D75.

## How stock separates them

One mode byte, 0 off / 1 APRS / 2 KISS. The modem setup does not differ between 1 and 2 (the radio task stores the
mode, D74 0xC00CAD44, and sends the DSP-control task the same events), so the DSP side is assumed common.

| what | D74 V1.11 | D75 V1.03 |
|---|---|---|
| mode byte / getter | 0xC235DE48+4 / 0xC0039864 | 0xC23E59A0+4 / 0xC003DCD0 |
| set mode (APRS/KISS/off) | 0xC0039CCA | 0xC003E1EA |
| RX: ring -> frame, radio task | 0xC010B518 | 0xC0128EFC |
| post 0xEE0202 to the UI task | 0xC010B86C | 0xC0128FB0 |
| UI handler of 0xEE0202 | 0xC003A1F0 | 0xC008BEF8 |
| KISS escape / send to port (type 3) | 0xC003A9D8 / 0xC003A8A8 | 0xC008B12C / 0xC008BFF6 |
| host bytes (0xB00102) handler, mode gate | 0xC015F882, 0xC007E48C | 0xC018DA2E, 0xC008AF90 |
| KISS command dispatch | 0xC007E4A0 | 0xC008AFA4 |
| KISS TX attempt (carrier sense, key-up) | 0xC007E4EC | 0xC008AFF0 |
| KISS PTT request | 0xC007E7B4 | 0xC008B312 |
| append AX.25 to the TX ring (0xEE0A02) | 0xC0022664 -> 0xC010B2FC | 0xC00251B8 -> 0xC0128CE6 |
| TX-end / append-ack handlers | 0xC007E598 / 0xC007E5DC | 0xC008B09C / 0xC008B0E0 (dispatch 0xC008BFC8 / BF9A) |
| KISS queue-not-empty test | 0xC007E60C | 0xC008B110 |
| channel-clear and slot timers | 0xC003A412 / 0xC003A4BC | 0xC003E8F4 / 0xC003E994 |
| APRS TX attempt | 0xC007B790 | 0xC0087DE4 |

- RX, D74: the radio task has the raw AX.25 frame in both modes. Mode 1 converts it to TNC2 text (0xC010B5AC)
  before posting, mode 2 posts it raw.
- RX, D75: the radio task always posts the raw frame. The UI handler branches on the mode.
- TX: APRS and KISS use the same key-up (PTT source 5, type 0x33), the same ring and the same TX state byte
  (D74 0xC007B944 reads it).
- TX, D74: in mode 1 a key-up always runs the APRS encoder 0xC010CE44 on the request payload.
- TX, D75: the payload already holds the encoded frame, length at +7. KISS sends length 0, so nothing is added.
- Port owner (D74 0xC235E2C6[port]): 1 CAT, 2 KISS. With owner 2 the port carries only KISS (output type 3).

## Design: stay in mode 1, add a KISS flag

1. RX, D74: at `bl 0xC010B5AC` (0xC010B56E) also post the raw frame with message byte 0 = 1. 0xC003A1F0 wrapper
   sends those to KISS. D75: wrap 0xC008BEF8, send the frame to KISS, then run the APRS branch.
2. TX gates: the mode tests in the KISS functions above return "KISS" when the flag is on. The D75 dispatchers
   0xC008BFC8 / BF9A must run both branches (mode 1 there feeds the digipeater).
3. Timers: after the APRS attempt, also call the KISS attempt if a frame is pending.
4. D74 only: mark the KISS PTT request (type byte 7) and skip 0xC010CE44 for it at 0xC010B416.
5. TX end (D74 0xC007B884, called at 0xC003A35E and 0xC003A374): skip the APRS bookkeeping when the key-up was
   ours. Otherwise an APRS message waiting to retry is counted as sent.
6. Flag on/off: what 0xC0039CCA does for mode 2 (port owner, KISS ring init 0xC007E408, parameters 0xC007E584).
7. KISS exit (C0 FF C0, 0xC007E708) calls set-mode 0. In this mode it must not turn APRS off.

## Limits

- The chosen port loses CAT while KISS is on. The other port (USB or Bluetooth) keeps it.
- One TNC: one data band, one speed. KISS TXDELAY and speed commands change what beacons use too.
- The host does not see the radio's own beacons unless we copy them.
- If the host app also beacons or acks with the same callsign-SSID, both answer. Use different SSIDs.

## Open

- D75: TX-end bookkeeping and the digipeater queue against queued KISS frames.
- D74: task-pool headroom for the second message per frame.
- On-air test of a beacon falling due during a KISS transmission, and the reverse.

## D75 receive (`dmr/arm/aprskiss.c`)

- Menu 998 "KISS in APRS mode", Off (default) / On. Stored as bit 14 of the NAC word at settings 0x10F8.
- D74 menu 998 is P25 NAC. The D75 has no such item yet, so the number will clash if it is ported.
- `kiss_rx` (BL 0xC0049E4E) runs the stock RX handler twice, first on its KISS branch. `kiss_mode` (BL 0xC008BF00)
  selects the branch, so the mode byte itself never changes.
- `kiss_modeset` (BL 0xC003E254, end of set-mode 0xC003E1EA, also the boot path) claims or releases the port through
  the stock port arbiter 0xC004F73E(0, on). Priorities against Data Mode and DV Gateway are stock.
- Host bytes are dropped (mode check 0xC008AF90): no transmit (added later, below).
- While on, the menu 983 port has no CAT. MCP and our CAT tools need the other port or the setting off.
- `tools/d75_kiss_emu.py` runs the patched image in an emulator: frames byte-exact with C0/DB escaping, APRS text
  the same with the setting on and off, port claim on boot and on every mode change.
- On hardware (image `k1`, ARM 0x4095, DSP `sp2` 0x67A0, 2026-12-15): user report "it works". Which checks were
  done (Bluetooth port, power cycle, CAT after turning it off) was not recorded.

## D75 transmit (same file)

- The stock KISS queue, carrier sense, persistence and key-up are used. Their mode checks are answered by our getters.
- APRS and KISS never share a transmission. `own` marks a KISS one, and whoever waits is served by the stock
  channel-clear and slot timers (0xC003E8F4 / 0xC003E994, hooked as `kiss_tick`).
- During a KISS transmission APRS sees a busy channel, and the waiting APRS packet type (0xC23E56AD) is put aside.
  Otherwise the TX-end code 0xC0087EFC counts the KISS packet as the waiting message.
- Found in the emulator: the slot timer can fire between a key-up request and its ack. Stock then keys the beacon
  twice, is refused and clears its state. `kiss_busy` covers that gap.
- Stock drops a KISS frame when the key-up is refused and can stall its queue. Here it retries 10 times, 1 s apart.
  A frame already given to the radio task when the refusal comes back is not repeated.
- Host KISS exit (C0 FF C0) and data frames under 15 bytes are ignored.
- The channel-clear wait is the APRS one (timer value 80) against 10 in stock KISS mode, so KISS answers later.
- TXDELAY, TXTAIL and speed commands from the host also apply to beacons. Turning 998 off restores the menu values.
- Not handled: a host frame crossing with the DSP's "all sent" event. Stock KISS has the same window.
- `tools/d75_kiss_emu.py` has a radio model with random mixes of frames, beacons, busy channel and refusals.
