# TH-D75 V1.03 ARM notes

Addresses for `dmr/arm` on the D75. Method: `tools/thumb_match.py` against D74 V1.11 (`re/d75_arm_map.txt`),
then each one checked by reading both disassemblies. "Identical" means the instruction streams agree apart from
branch and literal offsets.

## Caller-ID pop-up (`callerid.c`, `make -C dmr/arm d75`)

| what | D74 V1.11 | D75 V1.03 | check |
|---|---|---|---|
| DSP-message handler | 0xC00C2CC8 | 0xC00D37E0 | identical |
| its handler-table entry | 0xC011A058 | 0xC0140394 | only word holding 0xC00D37E1; same value in RAM |
| message buffer base (+0x24 header, +0x28 data) | 0xC235CB10 | 0xC23E4558 | handler literal; live read shows `00 5a 06 0c` and the DMR payload |
| widget init | 0xC00304EC | 0xC0034320 | identical (14 halfwords) |
| widget post | 0xC0038264 | 0xC003C694 | identical |
| display refresh | 0xC0037D4C | 0xC003C180 | identical |
| region lookup | 0xC00789C8 | 0xC00844A8 | identical |
| pop-up flag get / set | 0xC0033CE8 / CEE | 0xC0037F1C / F22 | identical |
| screen id getters A / B | 0xC002FDCE / FDE6 | 0xC0033C02 / C1A | same code, struct offsets 20/21 became 28/29 |
| screen id getters C / D | 0xC002FA28 / FA34 | 0xC0033820 / 382C | thumb_match |
| backlight request | 0xC003975C (2 args) | 0xC003DB72 (3 args) | changed: new third argument, 0 makes it ask the stock state |
| glyph tables freq / normal / small | 0xC012DCFC / 0xC0128E1C / 0xC012E1D8 | 0xC015F534 / 0xC015A5A0 / 0xC015FA10 | same layout in the first entries |
| display mode / select / gate | 0xC235E2FC / F8 / FA | 0xC23E5E82 / 7E / 80 | literal map |
| layout A / B | 0xC235E1C0 / C1 | 0xC23E5D40 / 41 | literal map; live read 02 02 |

- Not checked: the renderer's choice of glyph set (D74 FUN_c0077924), which `freq_set()` mirrors. A wrong guess
  shows as missing characters.
- Code goes at 0xC019D100 (`link_d75.ld`), after the gmread cave. The padding is 0xFF in RAM from 0xC019D068
  to at least 0xC01A0000 (live read).
- The repeater walk (`walk.c`) is left out of the D75 build.

## DSP commands

- 0xC00BD024(&payload, class, cmd, len) builds a command, 0xC00BD088 sends it. D74: 0xC00A6B38 / 0xC00A6B94.
- 0xC00BDAA0(idx, v) writes the per-band audio flag to shared 0x80000479 + idx (class 1 cmd 8), see
  `re/d75_dsp_notes.md`.

## Caller-ID pop-up on hardware (image `cid1`)

- Boots, normal operation without a DMR signal. During DMR traffic on band B (single band) the pop-up shows at
  the bottom of the screen, alternating "#91" and the DMR ID. That is `show_dmr`'s fallback: the combined text
  does not fit any region of that side, and the font in use has no 'G'.
- So the handler hook, message buffer, widget calls, region lookup and glyph tables are right on the D75.

## Per-channel RX mode on hardware (image `cid2`)

- Confirmed by live reads: `VM_STATE(b)` 0xC23E2043 + b*0x10 (band B 0 -> 1 in memory mode), `MEM_CH(b)`
  0xC23E4D30 + b*2 (band B = 2 on channel 2), `BAND_CLASS(b)` 0xC23E4D9C + b*0x14 + 2 (band A 0 -> 3 in DV).
- Memory names: 0xC0C10000 + ch*16, the same address as on the D74. Channel 2 reads "W2LI VHF", channel 40
  "DMR hs".
- With `RXEN` set (`thd75mem.py --regions poke 80001F78 5258454e`) the hook publishes RXCFG: band A in DV ->
  D-STAR, band B on channel 2 -> FM, band B on channel 40 -> DMR, about a second after the channel change.
  The DSP idle tick (cmd 0x61) drives it.
- The pop-up is now suppressed unless screen id A is 0x5F (main screen).
- Screen id A (0xC0033C02) stays 0x5F with a menu open, so it cannot gate the pop-up. Display mode
  0xC23E5E82 reads 0 on the main screen and 4 in a menu (two snapshots of 0xC23E5000 to 0xC23E6000, 108 bytes
  differ). The pop-up is now posted only in display modes 0 and 6. Mode 6 is taken from the D74 comment
  (modes 0/6 use the frequency glyphs) and has not been seen on the D75.
- Publishing is on by default from image `cid3`. `poke 80001F78 52584f46` ("RXOF") turns it off until the
  next power-on.

## Image `cid3` on hardware: DMR receive without a PC

- User checks, radio started without USB: DMR audio and caller-ID pop-up on a memory channel named "DMR hs",
  no pop-up over an open menu, normal FM on a channel with another name. All good.
- This is the first image where the radio does DMR receive by itself: ARM = reader + pop-up + RX mode
  publishing (`build/d75_fw_cid.bin`), DSP = `make d75-dsp` (`Dp1.01.00O10`).

## TX frequency trim hook (image `cid4`, not flashed yet)

- TX on: D74 0xC00C5610, D75 0xC00D651C. It loads hz = [r4], band = [r4 + 6] (r4 = 0xC23E5358) and calls the
  set-TX-frequency wrapper: D74 `bl 0xC00632C4` at 0xC00C561E, D75 `bl 0xC006DDA4` at 0xC00D6540. The D75
  wrapper calls 0xC00C3510(hz, band) and two more routines.
- `tx_freq` in callerid.c replaces that BL and adds TXCAL[3] Hz (0x80001FAC, signed, limited to +-2000) on a
  digital key-up: TXCFG present with kind 1..4 and the PTT band (`DISP_SEL`) in DV or DR.
- Not checked: that `DISP_SEL` is the PTT band on the D75, and how finely the D75 synthesizer follows the Hz
  value. Both show in an off-air measurement.

## Transmit target from the UR field, stored ID and trim (image `cid5`, not flashed yet)

- UR call of a band: 0xC23E370F + band*0x28 (channel record table 0xC23E3700, D74 0xC235C1A0, same 0x28
  layout; the stock mode getter 0xC0012D76 indexes it exactly like D74 0xC0011F18). Live read: "CQCQCQ".
- `dmr/arm/urparse.h` now holds the UR parser, included by ui.c (at the same place, D74 image unchanged) and by
  callerid.c for the D75.
- Settings page 0x1000 on the D75 looks like the D74's: power-on message at 0x10C0, model name at 0x10D0, and
  0x10E4 to 0x10FF reads 0xFF. The D74 formats are kept: DMR ID {id, ~id} at 0x10F0, trim {sel, ~sel, s16 Hz} at
  0x10EC. Accessors 0xC0011610 (read) and 0xC00116C6 (write, posts the flash save), from thumb_match.
- The hook publishes TXCFG from the selected band's UR call (DMR targets only for now) on every DSP message,
  and applies the stored trim in `tx_freq`. TXCAL still overrides the trim when present.
- `setw_poll`: a PC-requested settings write limited to 0x10E4..0x10FF (`thd75mem.py --regions dmrset ID HZ
  simplex|duplex`), so the ID and trim can be stored before any menu exists.
- Not checked: that 0x10E4..0x10FF really is unused and survives resets on the D75, and that the write accessor
  may be called from the DSP-message task.

## Image `cid5` on hardware

- `dmrset ID 640 simplex` from the PC: settings read back at 0x10EC / 0x10F0, and the hook then
  published TXCFG with the ID. So the settings write accessor works from the DSP-message task.
- User: with UR = `PC9990` on band A in DV, the parrot call worked with nothing set from the PC.

## upstream `research/d75_arm.md` against what was measured here

Upstream resolved 243 of 245 ARM addresses statically (their resolver is not in the repo, the document has a
sample table). It agrees with everything used so far: handler table entry 0xC0140394, message buffer
0xC23E4558, widget and refresh calls, glyph tables, display variables, channel record 0xC23E3700, band class
0xC23E4D9C, settings accessors. It also lists what the menu port needs: item table 0xC014C1A8 (221 items),
bounds at 0xC014BDA8 / AE and 0xC014C176, editor descriptors, layout tables 0xC016CCEC / 0xC016CD2C with the
empty slots, redraw entries 0xC0032A30.., beep handlers 0xC00D3838 / 4A (table entries 0xC0140480 / 84),
version getter 0xC00751C8, CAT table 0xC002E1E8.

Settled or different:
- TX frequency hook: upstream names the BL at 0xC00D6538 (to 0xC006DD9C). That call is conditional (taken only
  when 0xC009E616() returns 0xFFFF). The unconditional call that takes (hz, band) is the BL at 0xC00D6540 to
  0xC006DDA4, and hooking that one moved the carrier by 640 Hz on air.
- Memory names: 0xC0C10000 + ch*16, confirmed by live read (their open item).
- Settings 0x10E4 to 0x10FF: read 0xFF, and writes at 0x10EC / 0x10F0 through 0xC00116C6 are kept (their open
  item).
- Backlight request: 3 arguments on the D75 (0xC003DB72).

## Menu items (image `menu1`, not flashed yet)

Items 221..225 after the 221 stock ones: 993 DMR ID, 994 NXDN ID, 995 Pager RIC, 996 Digital TX Trim, 997 DMR
Hotspot (Duplex / Simplex). `menu.c` and `trim.c` are shared with the D74 through `#ifdef D75` blocks; the D74
image is unchanged.

| what | D74 | D75 | check |
|---|---|---|---|
| item table (16 B each) | 0xC012F138, 201 | 0xC014C1A8, 221 | 6 literals hold it, all found by full scan |
| adr -> ldr sites for it | 0xC012F0F0 / F118 | 0xC014C160 / C188 | same halfwords a111 / a007, both resolve to the table start |
| count bounds | 0xC012F106, ED3C, ED42 | 0xC014C176, BDA8, BDAE | `cmp #0xDD` x2, `movs #0xDC` |
| System subgroup entry {count, first, label} | count at 0xC0150430 | count at 0xC017D7E8 | reads {3, 218, 0x38}: Language, Version, Reset |
| "999" special case | item 200 | item 220 (`cmp #0xDC` at 0xC014BEA6) | so the new items number 993 up |
| row formatters kind 3 / kind 0 | 0xC013016F / 014F | 0xC014D3D1 / D3B1 | the ones 11 and 125 stock items use |
| item -> text editor pairs | 0xC005E614, adr at 0xC005E5F8 | 0xC0068AF8, adr at 0xC0068ADC | 11 stock pairs, first (168, 1) |
| text-editor descriptors (20 B) | 0xC0060240, 47, empty 41..43 | 0xC006A808, 57, empty 51..53 | filled in place, no relocation |
| empty key map / charset | 0xC011EA70 / 0xC011F87C | 0xC014FE28 / 0xC0150EF8 | from descriptor 8's page tables |
| label getter / option-text getter | 0xC0000238 / 0xC0003D54 | 0xC0000238 / 0xC000409C | instruction-identical; T0 0xC000026C, T1 0xC00040D0 |
| item -> list editor lookup, pairs | 0xC003DEA0, 0xC003DECC | 0xC0042C9C, 0xC0042CC8 | same first 8 bytes |
| list-editor descriptors (20 B) | 0xC003ED5C, 130 | 0xC0043D84, 145 | 5 literals + adr at 0xC0043D18 (a01a) |
| editor key handler / its call | 0xC005F5C8 / 0xC005EBA2 | 0xC0069B7C / 0xC006911A | signature match, BL target verified by arm_patch |
| editor state / buffer | 0xC2214C1A / 0xC235A8DC | 0xC2214BB2 / 0xC23E1E68 | literal map only, not seen live |
| LANG / MEMCPY | 0xC000FD58 / 0xC00105DE | 0xC0010AD8 / 0xC00113CA | called by the getters above |

- No P25 NAC item on the D75 yet: it needs a fourth text-editor slot, which means relocating that table.
- Not checked on hardware: everything in this section. The two getters are used by every menu label and option
  text, so a mistake there would show all over the menus.

## Image `menu1` on hardware

- User: stock menus look normal, items 993 to 997 are present with the stored DMR ID and "Auto +640 Hz",
  editors open and close, 997 toggles, parrot call still works. So the 44 menu patch sites and the editor state
  addresses (0xC2214BB2 / 0xC23E1E68) are right.
- With this image the radio needs no PC for DMR: ID, trim and hotspot type from the menu, target from the UR
  field, receive mode from the channel name.

## Band A rule (image `menu2`, not flashed yet)

- Single-band flag: 0xC23E2086 (D74 0xC235ABB6, same struct as 0xC235ABB3 -> 0xC23E2083). Live watch while the
  user toggled DUAL: the byte flipped 1 / 0 with every toggle, nothing else in the 16 bytes around it changed.
  Polarity taken from the D74 (1 = single) until confirmed.
- `rx_mode`: in dual display band A is stock only (D-STAR or FM + pager). Otherwise the upstream rule: DV/DR
  uses the UR call's mode, FM uses the memory name.
- The repeater walk (`walk.c`, menu 997 Duplex) is not ported: it injects PTT key events and reads the PTT
  GPIO pin, both to be re-derived for the D75 and tested against a real repeater.

## Repeater walk (menu 997 Duplex), ported 2026-12-14

Measured with the reader (region D = 0x01E00000) during six D-STAR key-ups, 8251 samples in 40 s
(`backups/d75/ptt_watch_1.pkl`):

- PTT button: GP0[7] (GPIO IN_DATA01 0x01E26020 bit 7), 0 = pressed. Same pin as the D74. It goes high 70 to 80 ms
  before the transmit state ends. GP0[15] follows the TX state, not the button.
- `PTT_STATE(b)` 0xC23E511C + b*8 + 4: 0 idle, 1 requested (~40 ms), 2 TX on, 3 release posted (~50 ms). Same values
  as the D74.
- `DV_SUB(b)` 0xC23E517C + b*8: 3 = TX, 4 = ending (~80 ms), 0 idle. Same as the D74.
- DSP-control state words at 0xC23E4558: slot 0 is 6 in receive (4 for an instant now and then) and 2 during TX.
  Slot 1 (0xC23E455A) is 2 in receive and runs 8, 9, 10 (TX live), 13 during a key-up. The D74 walk's re-key test
  "slot 1 is 5 or 6" never holds here, so the D75 uses "slot 1 == 2 and slot 0 == 6" (`RX_READY`).
- `PTT_BAND` 0xC00C1274 is instruction-identical to the D74's (base 0xC23E53AC). It returned 1 while the state
  tables changed at index 1.

From the images (static):

- Key flow 0xC00AF022: instruction-identical to D74 0xC0098586, same event literal 0x00C00503, same key table
  (entry 0x19 = 0).
- Message calls: alloc 0xC001EC1A, send 0xC001EAEC, done 0xC001D3A8 (same instruction sequences as the D74's).
- Tone handlers: table entries 0xC0140480 / 84 hold 0xC00D3839 / 0xC00D384B. Wrapped by `beep_on` / `beep_off`.
- Beep table: D74 0xC0147E78, D75 0xC01760D0, 12-byte entries. 44 of the first 48 entries are identical, including
  0x21 (deny) and 0x2B (permit).

Open:

- `TX_DL_OFS` (216 symbols, the slot alignment against a repeater downlink) was measured on the D74. It includes the
  radio's receive and transmit latency, so it is unverified on the D75. Needs a base-station downlink to check.
- The walk listens on the band that transmits. In dual-band display band A is stock only, so a Duplex key-up on
  band A there can only end in the deny beep. Band B, or band A in single-band display, decodes DMR.

Image `w1` on hardware (ARM 0xF1E3, DSP 0x7F7C), simplex hotspot, user report "all passes":

- 997 Simplex: parrot call and key beeps unchanged.
- 997 Duplex: one held PTT gives six short key-ups about a second apart, then the deny beep, then no transmit
  while PTT stays held. Release and press again restarts the sequence.
- Not covered: the answered path (permit beep, phased re-key). Needs a base-station downlink.

Image `w3` on hardware (ARM 0xEA95, DSP 0x735C `Dp1.01.00O16`), user report "seems good":

- DMR colour code from a `CCn` tag in the memory name of the selected band (`name_cc`, urparse.h, host check
  `dmr/test/cc_tag_check.c`). TXCFG mode bit 28 marks the code as explicit so `CC0` works (D75 DSP only). VFO: 1.
- YSF UR target: transmit works through the hotspot (echo, and linked to a conference). First non-DMR transmit
  on the D75. Receive has some crackling (not yet measured).
- NXDN and P25 targets: not tested (hotspot modes off). DMR repeater: out of reach from the user's location.

## Main-screen lines (ui.c), ported 2026-12-14

The D74's UI hooks at the D75's tables. All compared image to image:

- Redraw entries (12 B each): D74 0xC002ED50, D75 0xC0032A30. Entries 0..8 hold the dual-mode handler (D74
  0xC0053AA9, D75 0xC005BE69), entries 9..12 the four single-band pane handlers (D75 0xC0032C33 / 6D / 8F / B1).
- Region tables: ACTIVE 0xC016CCEC, INACTIVE 0xC016CD2C, same shape as the D74's. The descriptors of ACTIVE A/B
  layouts 2, 4, 5 and INACTIVE A/B layout 2 are byte-identical to the D74's, so the D74 coordinates apply.
  Empty slots filled: 0xC016CD30 / 50 (INACTIVE layout 1), 0xC016C51C / 544 / 6FC / 724 (ACTIVE L4 / L5 idx 4).
- Functions: redraw bits 0xC0028916 (reads u16 0xC23E5CD0), pane erase 0xC0032C32, frequency post 0xC005C2DA
  (23 of 24 leading instructions match D74 0xC0053EA2). All three have the D74's instruction sequence.
- `INACTIVE_BAND` 0xC23E5B47: read 1 on the radio with band A selected in single-band display.
- Differences from the D74 build: callerid.c keeps publishing RXCFG / TXCFG (band A rule); posting is skipped
  unless `DISP_MODE` is 0 or 6; widget buffer 28 bytes; no pager pop-up; SD lookups and logs are stubs (no
  names, no LASTHEARD.CSV) until sdlook.c is ported; no clock call (only the logs use it).

Image `u1` on hardware (ARM 0xE045, DSP 0x39CE `Dp1.01.00O19`): user "everything checks out" (screen lines in
dual and single display, UR line, call line, menus, DV volume).

Walk on a real repeater channel (DV memory with shift, 997 Duplex), read with the reader:

- TXCFG mode 0x15020301 (private call, slot 2, explicit colour code 5, duplex), RXCFG DMR on both bands.
- During the key-up the ARM's status word was 0x0A020300: PTT held, DV_SUB 3, PTT_STATE 2, slot-1 state 10. So
  the shifted channel runs the same transmit states as simplex.
- DSP: alignment mode 4 (walk), DROP requested 612 times over five key-ups. ARM: 1 drop, 0 re-keys.
- Cause: `our_drop` stayed set. It is cleared only inside `walk_msg` when a request arrives while the radio is in
  receive. If PTT is released after a drop and before the next request, the walk ends without one. Fixed for the
  D75 by clearing it in `publish()` (every DSP message). The D74 code has the same hole (upstream candidate).
- The DSP had decoded this repeater's downlink once on band A (`dl_ok` 1), so it is in range.

Image `u2` on hardware (ARM 0xA8DA), repeater channel on band A, single-band display, 997 Duplex:

- First key-up: drops 4, re-keys 4, PERMIT requested once, alignment mode 5 (phased re-key 357 ms after a
  downlink on DSP band 0), TALK polled 172 times. The latch fix works and the whole sequence ran.
- That permit was false. The user heard no beep and no reply, and a 60 s IC-9700 IF recording of the repeater
  output (`captures/d75_u2_rptr_if.wav`) holds no carrier and no DMR sync. Band B (hidden) was on the same
  frequency in DMR mode at the time. With band B tuned away: deny beep every time, as expected for a repeater
  that does not hear the radio.
- Open: what the DSP took for a downlink (`cach_new` on band 0) with both bands on one frequency. Not reproduced
  under observation yet. The permit beep itself is still unheard on the D75.

Correction (same day): the permits on the repeater channel were real, not false.

- Band A decoded 295 base-station data syncs and 0 voice syncs since power-on. The two patterns are inverses, so
  noise would give both. The user sees the busy LED come on after an accepted attempt. The IC-9700 does not hear
  this repeater at all, which is why its recording was empty.
- The uplink is marginal: 6 permits in 62 re-key attempts. A 60 s capture of two `/1` walks had no permit, so the
  slot is not the cause.
- Open: the permit beep was requested 6 times and never heard. The deny beep is heard. Suspect: the 50 ms tone is
  cut by the re-key 200 ms after the request (`WALK_BEEP_MS`), if the D75's speaker amplifier takes longer to
  come up than the D74's ~30 ms.

Image `u3` (DSP `O1A`, test build with `-DWALK_BEEP_MS=600`), accepted walk on the repeater, IC-9700 with antenna
on the output (`captures/d75_u3_rptr_if.wav`, 120 s):

- 2.2 to 9.0 s: continuous 4FSK, rms deviation 1480 Hz, carrier +170 Hz, 200 base-station data syncs, 0 voice
  syncs, no LC. The repeater woke up and sent idle bursts only.
- 9.0 to 14.3 s: an 800 Hz tone at about 500 Hz deviation (the repeater's CW ID), then off.
- The user's call (several seconds of speech after the permit) does not appear in the output. Either the uplink is
  too weak (the repeater answers about 1 wake-up in 10) or the bursts are off the slot. Not separable from this.
- Permit beep still not heard with the 600 ms window, so the re-key cutting it is not the cause. New suspect: the
  permit beep is the only one requested while a DMR signal is present, where the hook mutes the stock audio and
  must re-create the tone itself (`beep_poll`, BEEP_SEQ, tone list 0x80000480). That path has not been shown to
  work on the D75. The deny beep plays through the stock path with no signal present.

Permit beep, cause found with the beep probe (image `u5`, `"BEEP", id` in the SETW block, tone counter BEEP_SEQ):

- Beep 0x2B never starts a tone on the D75 (2 of 2, idle radio). 0x11, 0x12 and 0x0F (all 50 ms 1397 Hz) do.
- With key beep off: 0x11, 0x12 and 0x21 still play, 0x0F does not.
- Beep table entries are {list pointer, u8 count, u8 flag, u8 ?, u8 class}. Flag 0x5F marks beeps that obey the
  key-beep setting. Entry 0x2B has class 0, every entry that plays has 1..4. The D74 table has the same bytes and
  plays 0x2B, so the D75 firmware treats class 0 differently.
- Fix: `walk_beep_permit` = 0x11 on the D75. The earlier theories (re-key cutting the tone, request during the
  TX-off transition, DV receive state) were wrong, and the permit-timing change built on them is reverted.

Band B (2026-12-14, image `u6`, reader watches):

- Permit beep 0x11: heard on band A. With 0x11 the tone generator starts 40 ms after the request and ends about
  120 ms before the re-key.
- The walk never dropped on band B: the state tables are indexed by band + 1 on the D75. Band A transmitting
  changes `PTT_STATE[1]` / `DV_SUB[1]`, band B `PTT_STATE[2]` / `DV_SUB[2]` (three key-ups on B). The first PTT
  watch only had band A, where "getter & 1" happened to give 1.
- The getter 0xC00C1274 is not a band number: with B selected it reads 2 in receive and 1 while B transmits.
- DSP-control states with band B selected: receive (2, 6, 2, 20), so slot 1 is 6 in receive and slot 0 is 2.
  Transmit still runs on slot 1 (9, 10, 13). With band A selected receive is (6, 2, ...).
- Fix in walk.c: `WALK_BAND()` picks the active entry (2, then 1), else the selected band's. `RX_READY` accepts
  slot 1 == 6.
- Both bands can be DV on the D75 (band class 3 on both).
- A band in VFO has no memory name, so it transmits colour code 1 (the `CCn` tag needs a memory channel).
- User: key beeps sound clipped with band B selected, normal on A. Not looked at yet.

Image `u7` on hardware (ARM 0x0C8D): user reports the walk and the permit beep work on both bands, and the clipped
key beeps on band B are gone. Cause of the clipping not established (it disappeared with the band-index fix).
Still open for the walk: slot timing against a repeater (`TX_DL_OFS`), no repeated call observed yet.

## SD lookups (sdlook.c), ported 2026-12-14

- Addresses from upstream's map (`research/d75_arm.md`): file calls 0xC00D1854.., SD power 0xC008E330, SD state
  0xC23E5B39 (read 2 on the radio with a card in), Fs dispatcher 0xC008D8CC called from 0xC0192884 (old BL target
  checked by the patcher), task id / mailbox / pool / message calls as for the walk.
- Directory on the card: `/KENWOOD/TH-D75/DMR` (`USERS.DB`, `TGS.DB`, same formats, `tools/dmrdb.py`).
- Not ported: LASTHEARD.CSV and PAGES.CSV. The lines start with the time, and the D74 clock call 0xC001A89E has
  no counterpart by signature or by its callers. The CAT clock handler is a place to look for the D75's.

Image `s1` on hardware (ARM 0x3C23): user "looks fine" (boot, card, `TG91 World-wide` on the UR line, names on the
call line). Files built with `tools/dmrdb.py` into `build/sdcard/KENWOOD/TH-D75/DMR/`.

NXDN and P25 (2026-12-14, hotspot modes on): both receive on the radio. Neither transmit was heard by the hotspot.
Read from the radio with UR = `NX65000` on band B:

- NXDN: TXCFG source is 0. Menu 994 (NXDN ID) is not set, and a key-up with no NXDN ID stays D-STAR by design.
  Settings 0x10F8 hold id 0, NAC word 0x0293 with a valid complement.
- P25: the D75 copy of `tx_freq` in callerid.c applied the digital TX trim for kinds 1 to 4 only (written before
  the P25 merge; trim.c has 1 to 5). So P25 went out without the stored +640 Hz. Fixed.

## Voice guidance for menus 993..997, 2026-12-14

With voice guidance on, menus 993..997 said only "menu" and the number. Three stock announcers skip our items:

- Menu names: the announcer 0xC0131470 speaks "menu", the digits, then calls name[group][subgroup](cursor) from the
  table at 0xC0171740 (16 words per group). Configuration > System is entry [9][9] (0xC01719A4 -> 0xC0139B01), which
  names only cursor 0 (Language), 1 (Version) and 9 (Reset). The entry now points to `vg_sys_name` (menu.c), which
  names cursors 3..7 and passes the rest to the stock one.
- Prompts are queued with 0xC0133954: 0..25 are the letters A..Z (stock spells "LED Control" this way), 26..35 the
  digits, 0x7F3 the pause at a space. Recorded words used: 115 "TX", 374 "Digital", 40 "Auto", 125 "Plus",
  126 "Minus", 67 "Hertz". There is no recorded word for ID, Pager, Trim, Hotspot, Duplex or Simplex, so those are
  spelled.
- List options (996, 997): the announcer 0xC01455FC sends list editors through a 145-entry jump table. Our editor ids
  (145 and up) reach `bl 0xC0145F48` at 0xC01456C2, which only returns. That BL now goes to `vg_list_stub` (trim.c),
  which speaks the highlighted option and does the same return. A stock option routine is 0xC013397A (start),
  0xC0133954 per prompt, 0x7FF, 0xC0133906 (play).
- Text entry (993..995): the same announcer asks 0xC0068C14 for the open editor id and has no case for ours (51..53).
  The call at 0xC0145D7E now goes to `vg_ed_id` (menu.c), which reads the editor's own buffer with the stock reader
  0xC012D238 and returns 0xFF, which no case matches.

On hardware 2026-12-16, flashed together with the KISS branch: the user, who uses voice guidance, confirmed that
menus 993..998 speak their names. The spoken option values (996, 997) and digits (993..995) are not confirmed yet.
- Menu 998 (KISS in APRS mode, cursor 8, list editor 147): named "KISS APRS" and its Off / On spelled, in the same
  hooks.
