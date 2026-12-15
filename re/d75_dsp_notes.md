# TH-D75 V1.03: port investigation notes (DSP side)

Status: static analysis only. Nothing here has been run on a radio. Addresses are TH-D75 V1.03
(`TH-D75_V103_e.exe`, DSP version string `Dp1.01.00R00`). D74 addresses are V1.08, whose `DATA_00E0` has the same
checksum (0x405E) and the same six patch sites as V1.11.

Confidence: H = same instruction sequence or direct evidence, M = inferred from structure.

## Inputs and tools

- Extracts (gitignored): `re/archive_fw/d74_v108/seg/`, `re/archive_fw/d75_v103/seg/`. D74 via
  `tools/thd74fw.py extract`, D75 via `thd75-extract` from `ref/thd75-fw` (swiftraccoon/thd75-fw).
- Ghidra 12.2 projects in `re/ghidra_proj/` (gitignored): `DSP` (both DSP images), `THD75_V103`, `THD74_V108`
  (ARM, `ARM:LE:32:v5t` at 0xC0000000). DSP needs the geepot/ghidra-c6000 v1.3.0 extension.
- DSP import (L2 block from the loader, the other two regions from a pre-script):
  ```sh
  python3 tools/c6k_calls.py IMG 11800000 0 29c00 entries.txt
  ghidra-analyzeHeadless $PWD/re/ghidra_proj DSP -import IMG -loader BinaryLoader -loader-baseAddr 0x11800000 \
      -loader-length 0x40000 -processor C6000:LE:32:default -scriptPath "re/ghidra_scripts;<C6000 ext>/ghidra_scripts" \
      -preScript C6kAddBlocks.java $PWD/IMG -preScript C6000SetEntry.java 11800000 -postScript C6kSeed.java entries.txt
  ```
- Function matching between the two DSP images: `DumpFuncs.java` (function table) + `tools/c6k_pairs.py`
  (constants) + `tools/c6k_match.py`. It matches 51 of 850 D74 functions. The rest was done by hand from those anchors.
- `DecompAt.java OUT ADDR...` decompiles by address, headless, with `-process NAME -noanalysis -readOnly`.

## What is the same as the D74 (H)

- SoC and segment layout: `FIRMWARE` 0x200000 (2.5 MB), `DATA_00E0` 0xE00000 (1 MB).
- ARM DSP loader (D75 call at 0xC00BCE5E, image base getter 0xC002AB30 returns 0x60E00000): copies 0x40000 to L2
  0x11800000, 0x20000 to 0x80000000, 0xA0000 to 0xC2000000. No checksum in the copy path.
- ARM/DSP mailbox at 0x80000000 (bit 7 busy, 20-byte messages, `CHIPSIG`). D75 send function 0xC00BD0F0.
- Same source code, rebuilt: 174 of the D74's 192 distinct non-pointer constants also occur in the D75.
  D-STAR frame sync 0xAAB468 is at D75 0x11800804 and 0x11814DD4 (D74 0x11800638, 0x11808384).
- Peripherals used by the DSP: McASP0, EDMA3 CC0, rings 0xC3D17D00 / 0xC3D41000.

## What differs

- Build options. The D75 image inlines heavily and uses `ADDKPC` + `B` for many calls: 505 `CALLP` against 1486.
  L2 code ends at 0x11829B00 (D74: 0x1181FF00). Only 14% of 16-byte windows match the D74.
- No code in DDR. D74 has DSP code at 0xC2000000 to 0xC2025B00. D75 DDR holds data only, 0xC2030000 to 0xC203A000.
- Stack pointer 0x1183E60C, data page (B14) 0x1183EB20 (D74: 0x11833334, 0x11833808).

## Address map

| Role | D74 | D75 V1.03 | Conf. |
|---|---|---|---|
| Swi body, once per 0.5 ms block | 0x11814E20 | 0x11814AC0 to 0x11814D6B | H |
| Frame struct (channel pointers) | 0x118273F0 | 0x1182D1B8 (A11 in the Swi body) | H |
| RX unpack (frame, pingpong) | 0x11812D00 | 0x118222A0, `CALLP` at 0x11814BD0 | M |
| TX pack (frame, pingpong) | 0x11815120 | 0x11818E80 | H |
| TX pack call | `CALLP` 0x11814EC0 | plain `B` at 0x11814D2C and 0x11814D38 | H / M |
| USB feeder (ring, 24 x s16) | 0x11815420 | 0x11820A20 | H |
| Feeder call sites | 0x11804C54, 0x1180B790 | 0x11808CC0, 0x11813CDC (both `CALLP`) | H |
| RX-only path | 0x1180B5A0 | 0x118138E0 (tail-branched from 0x11814D00) | H |
| Audio/TX mixer (frame) | 0x118047C0 | 0x11808220, `CALLP` at 0x11814D24 | H |
| Path select byte (0 = TX-capable path) | 0x11826712 | 0x118335BA | M |
| Feeder ring descriptor | 0x11826864 | 0x1183370C | M |
| D-STAR sync init | 0x11808340 | 0x11814D80 | M |
| D-STAR frame decoder | 0x118077E0, `CALLP` 0x1180BB34 | inlined, code near 0x11809C40 | M |
| Analog TX modulator | 0x118067C0, `CALLP` 0x1180BD8C | inlined, code near 0x1180BF60 | M |
| DV (GMSK) TX modulator | 0x1180D620, `CALLP` 0x1180BD78 | inlined, code near 0x11812BE0 | M |
| TX dispatcher | 0x1180BBE0 | around 0x11806980 to 0x11806C20 | M |

Swi body call order on the TX-capable path (D75): 0x11819AA0, 0x1181AEA0, 0x11807640(frame), 0x118279A0,
0x118287C0, 0x11808220(frame), then TX pack, then 0x11827AE0(0).

TX pack reads frame offsets +24, +28, +32, +36, as on the D74. Not yet confirmed: that channels 0 and 1 of the
frame struct are the band A and band B discriminators.

## Consequences for the port

- The per-block hook (`dmr_hook` on the two feeder call sites) carries over with `tools/dsp_patch.py --callp` as is.
  That is enough for a null patch, the `dsp_patches/usbtone` test and receive-only decoding.
- `dmr_txpack` needs a `B` retarget option in `dsp_patch.py` (same displacement field as `CALLP`), for two sites.
- `dstar_dec_a`, `dmr_txmod` and `dmr_txmod_dv` have no call site to redirect. They need a branch patched inside a
  function. Patch points not chosen yet.
- A patched `DATA_00E0` must change the 12 version bytes at file 0x5FFF0 (`$VS=0x5FFF0`, `$VL=12`), or the D75
  loader skips the segment. `$CA` (sum of 16-bit LE words, stock 0xE7A7) must be recomputed.

## First test image (built, not flashed)

`dsp_patches/usbtone` with the D75 feeder address (`usbtone_d75.ld`), placed at 0x1183F000:

```sh
T=toolchain/bin/tic6x-elf-
${T}as -mlittle-endian -march=c674x dsp_patches/usbtone/usbtone.S -o build/usbtone_d75.o
${T}ld -EL -T dsp_patches/usbtone/usbtone_d75.ld -o build/usbtone_d75.elf build/usbtone_d75.o
python3 tools/dsp_patch.py re/archive_fw/d75_v103/seg/DATA_00E0_0x00E00000.bin build/usbtone_d75.elf \
    build/d75_dsp_usbtone.bin --callp 11808cc0=usbtone_entry --callp 11813cdc=usbtone_entry \
    --bytes 5fff0=4470312e30312e3030543031:4470312e30312e3030523030      # Dp1.01.00R00 -> Dp1.01.00T01
```

Result: 67 bytes differ from stock, `$CA` 0x7D8A. Expected effect, as on the D74: USB audio becomes a 2 kHz square
wave, speaker and RF unaffected. It tests the feeder identification and the L2 top region in one flash. Getting it
onto a radio still needs a KEX with the new `$CA` and `$VA`, and a flasher that accepts it (see Flashing).

## Memory

- L2: OpenD74's 0x11834000 to 0x1183FFFF is in use on the D75. References are dense up to 0x1183625C and again from
  0x1183A0A0. The 15.9 KB between has one reference (data word pointing at 0x11839260, probably a stack base).
  Whether any of it is free needs a live read from the radio. OpenD74 uses about 47 KB of L2 on the D74.
- L2 top: the last non-zero image byte is at 0x1183EC93 and the highest referenced address is 0x1183EC70
  (B14 + 0x150). On the D74 the same figures were B14 + 0x14B, and everything above that (0x11834000 up) proved
  free on hardware. By analogy 0x1183ED00 to 0x1183FFFF (4.8 KB) is probably free on the D75 (M, not tested). It is
  `CALLP`-reachable from all L2 code, which DDR is not (`CALLP` reaches about 4 MB). So a port would keep the entry
  stub and trampolines here and put everything else in DDR.
- DDR: the image is zero from 0xC2000000 to 0xC2030000 and from 0xC203A000 to 0xC20A0000. The DSP references
  0xC2030000 to 0xC2039FD0, plus 0xC29FFFFF, 0xC2A00020 and 0xC2A00040 (purpose unknown). Free space not proven.
- Stock CPU load per block is unknown.

## ARM side (so far)

- `FIRMWARE` padding (0xFF) runs from file 0x19C345 to 0x280000. OpenD74's 0xC0170000 is live code on the D75.
- State-machine handler table (found by matching the pattern of repeated entries over indices 60 to 155):
  V1.11 0xC0119EE8, V1.08 0xC0119BE8, D75 0xC0140224 (H).
  - Entry 92, DSP-message handler: D75 slot 0xC0140394, value 0xC00D37E1 (V1.11 0xC00C2CC9). The first 0x90 bytes
    equal V1.08's handler except literal offsets and `BL` displacements (H).
  - Entries 151 / 152, tone on / off: D75 slots 0xC0140480 / 0xC0140484, values 0xC00D3839 / 0xC00D384B. Same
    +0x58 / +0x6A spacing from entry 92 as on the D74 (H).
- DSP message struct: the handler's RAM literal is 0xC23E4558 on the D75 (V1.08 0xC2314730, V1.11 0xC235CB10).
  If the layout is unchanged, `DSP_MSG_HDR` is 0xC23E457C, `DSP_MSG_DATA` 0xC23E4580, `TASK_STATE` 0xC23E456D (M).
- `tools/thumb_match.py` pairs Thumb functions by masked instruction stream, then follows `BL` targets and literals
  of matched pairs: 5201 of 7603 V1.08 functions and 772 data addresses have a D75 counterpart (96 conflicting
  votes, so check anything that matters). Function tables come from `DumpFuncs.java` on the two ARM projects.
- V1.11 to V1.08 is the weak link, because no V1.11 image is available here. Where it could be checked the shift is
  constant over a region: V1.08 = V1.11 + 0x6C for 0xC0027A50 to 0xC0038264 (10 of 12 `callerid.c` addresses land
  on V1.08 function starts, and the pop-up flag pair was confirmed by byte pattern). Elsewhere it differs:
  V1.11 - 0x134 near 0xC005EBA2, V1.11 - 0x308 at 0xC00C2CC9. Other regions need their own anchor.

### `callerid.c` addresses

| Name | V1.11 | V1.08 | D75 V1.03 | Conf. |
|---|---|---|---|---|
| `ORIG_HANDLER` | 0xC00C2CC9 | 0xC00C29C1 | 0xC00D37E1 | H |
| handler table slot 92 | 0xC011A058 | 0xC0119D58 | 0xC0140394 | H |
| `DSP_MSG_HDR` (struct + 0x24) | 0xC235CB34 | 0xC2314754 | 0xC23E457C | M |
| `POPUP_FLAG_GET` / `_SET` | 0xC0033CE9 / EF | 0xC0033D55 / 5B | 0xC0037F1D / 23 | H |
| pop-up flag variable | | 0xC2315F41 | 0xC23E5EAE | H |
| `SCREEN_A` / `_B` | 0xC002FDCF / DE7 | 0xC002FE3B / E53 | 0xC0033C03 / C1B | M |
| `SCREEN_C` / `_D` | 0xC002FA29 / A35 | 0xC002FA95 / AA1 | 0xC0033821 / 82D | M |
| `DISP_REFRESH` | 0xC0037D4D | 0xC0037DB9 | 0xC003C181 | M |
| `WIDGET_INIT` | 0xC00304ED | 0xC0030559 | 0xC0034321 | M |
| "Tuned" erase | 0xC0034678 | 0xC00346E4 | 0xC00388C8 | M |
| `stock_version` getter | 0xC0027A50 | 0xC0027ABC | 0xC002AB10 | M |
| `WIDGET_POST` | 0xC0038265 | 0xC00382D1 | not matched: body differs, near 0xC003C694 to 0xC003C6A8 | open |
| `LAMP_REQUEST` | 0xC003975D | 0xC00397C9 | not matched: body differs, near 0xC003DB72 to 0xC003DB9A | open |

Function values include the Thumb bit. M rows rest on the +0x6C assumption plus the matcher. `SCREEN_A` and the
"Tuned" erase are not Ghidra function starts in V1.08 and were placed by equal shifts of both neighbours.
Not mapped yet: `REGION`, the glyph tables, `DISP_GATE`, `LAYOUT_*`, `DISP_MODE`, `DISP_SEL`, and everything used by
`ui.c`, `menu.c`, `trim.c`, `walk.c`, `sdlook.c`, `version.c`, `logo.c`.

## Flashing

- `thd75-flash` (ref/thd75-fw) writes only seven hash-pinned artifacts. A custom image needs its admission list
  changed in a checkout, or `thd75-repack` and Kenwood's Windows updater. USB ID 2166:9023, 576000 baud cleartext.
- Neither path writes below flash 0x200000.
- 2026-12-13, first hardware result: `thd75-flash` on Linux (`/dev/ttyACM0`, 576000 baud cleartext, 256-byte
  packets) upgraded the test radio from stock V1.02 to stock V1.03 in 127 s. Target reply: mask
  `02 00 00 00 00 00 00 00`, accepted as the V1.03 baseline. Written: `FIRMWARE`, `DATA_0160`, both overlays. The
  loader reported `IMAGE_DATA`, `DATA_00E0` and `FONT_DATA` as current, so V1.02 ships the same DSP image
  (`Dp1.01.00R00`) as V1.03. Recovery image: `backups/d75/TH-D75_V103_stock_plaintext.KEX` (gitignored).

## Live checks (2026-12-13, radio on V1.03 with thd75-fw's `normal-gm-ddr-read`)

- The audited DDR-reader image flashed in 25 s and boots. `tools/thd75mem.py probe` passes: 1, 16 and 256-byte reads,
  and `GM FFFFFF,02` answers `N`. Read speed about 75 kB/s.
- RAM 0xC0000000 to 0xC027FFFF equals the flashed `FIRMWARE` image exactly (plus the two overlays). So the image is
  not modified at run time, the padding 0xC019C345 to 0xC027FFFF is 0xFF in RAM, and handler table slot 92 at
  0xC0140394 holds 0xC00D37E1 (H).
- That reader only covers 0xC0000000 to 0xC0FFFFFF. `d75/gmread/` is a variant whose top offset digit selects a
  region (DSP L2, shared RAM, DSP DDR, ARM data), using a 16-instruction routine at 0xC019D000 in the padding.
  Build: `python3 d75/gmread/build.py`, then `tools/thd75kex.py` and `tools/thd75flash.py`.

### DSP memory, live (region-select reader, radio idle on a receive channel, two snapshots)

- ARM can read DSP L2 at 0x11800000 directly. L2 code 0 to 0x29AEC equals the image: nothing patches it at run time.
- L2 0x1183ECC0 to 0x1183FFFF (4928 B) is zero in both snapshots, and nothing above 0x1183EC94 is non-zero. This
  supports using the L2 top for the entry stub (M to H; not yet sampled during D-STAR or TX).
- The 15.9 KB gap 0x11836260 to 0x1183A0A0 is NOT free: 0x11836240 to 0x11839740 holds data. Only 0x11839740 to
  0x1183A080 is zero (probably unused stack).
- Other zero ranges in L2 while idle (largest: 0x1182E900 to 0x1182FEC0, 0x11831900 to 0x11832E80, 0x118348C0 to
  0x11835980) are inside referenced bss, so assume other modes use them.
- DSP DDR: 0xC2000000 to 0xC201E000 and 0xC2030000 to 0xC203A000 are in use. 0xC201E000 to 0xC2030000 (72 KB) and
  0xC203A000 to 0xC20A0000 (408 KB) are zero and unchanged. Port `DDRFREE` = 0xC203A000 up (D74: 488 KB from
  0xC2026000).
- Shared RAM: highest non-zero byte below the version string is 0x8000E0BD. 0x80001F00 to 0x80001FFF, where OpenD74
  keeps its ARM-to-DSP words, is zero.
- Dumps are in `backups/d75/live_*.bin` (gitignored).

## Open

1. Stock DSP load per block. L2 top and DDR occupancy during D-STAR receive and during transmit.
2. Patch points for the inlined D-STAR decoder and the two modulators.
3. Which frame channels carry the discriminators. D75 service manual for the RX signal path.
4. ARM patch sites.

## First DSP patch on hardware: USB test tone (2026-12-13)

- Image: stock V1.03 + gmread ARM + `dsp_patches/usbtone` at 0x1183F000 (both feeder CALLPs 0x11808CC0 and
  0x11813CDC redirected), DSP version `Dp1.01.00T01`, `$CA` 0x7D8A. Built with `tools/thd75kex.py`, flashed with
  `tools/thd75flash.py`, 105 s, radio verified the segment.
- The loader accepted the changed DSP version string and wrote DATA_00E0. Radio boots and runs normally.
- USB audio (48 kHz mono): constant +-8000 square, 12 samples per half cycle (2 kHz). Stock was all zeros while
  idle. So 0x11820A20 is the USB feeder and it runs in idle receive, 24 samples per call.
- Read back through the ARM: stub code at 0x1183F000 and tone table at 0x1183F100 intact, shared RAM 0x8001FFF0
  holds `Dp1.01.00T01`.
- Confirms on the D75: no DSP checksum beyond `$CA`, L2 top 0x1183F000+ is usable for code and data, CALLP
  re-encoding by `tools/dsp_patch.py` is correct for this build.

## DSP memory across modes (2026-12-13, tone image, 47 snapshots about 6 s apart)

Sequence: idle, DV receive, FM receive, FM transmit, DV transmit. Whole L2, DSP DDR 0xC2000000 to 0xC20A0000 and
shared RAM 0x80000000 to 0x80001FFF were read each pass (raw data in `backups/d75/watch_modes_1.pkl`).

- L2 top 0x1183ECC0 to 0x1183FFFF: nothing but our stub in any mode. Highest stock activity is 0x1183EB69.
  0x1183E068 to 0x1183E5F8 changes (probably the stack).
- DDR 0xC203A000 to 0xC20A0000 and 0xC201E000 to 0xC2030000: zero in every pass. DDR changes only in
  0xC2030FFA to 0xC2035050 (about 6.5 KB, starts with DV receive, so vocoder state).
- Shared RAM 0x80001F00 to 0x80001FFF: zero in every pass. Mailbox area changes at 0x80000000, 0x80000470,
  0x800005F4 and 0x80001000.
- The byte at 0x118335BA (assumed path select) stayed 0 in all sampled passes. Not confirmed as path select.
- Frame struct 0x1182D1B8 holds ten pointers, 0x60 apart (24 x int32 each): ch0 0x1182CDF8, ch1 0x1182CE58,
  up to ch9 0x1182D158. The pointers never change. Buffers of ch0, ch1, ch6 and ch7 changed between passes,
  ch2 to ch5 did not.

## D74 V1.11 updater now available

- Extracted to `re/v111/`. `make` builds `build/opend74_dsp.bin` and `build/opend74_fw.bin` with every patch
  site verified, so the D74 build is a working reference on this machine.
- V1.11 DATA_00E0 is byte-identical to V1.08, so all D74 DSP work done against V1.08 stands.
- ARM matching can now go V1.11 to D75 directly with `tools/thumb_match.py` (no V1.08 shift table needed).

## Second DSP test image: channel scan (built, not flashed)

`dsp_patches/chanscan`: C stub at 0x1183F000 on the two feeder CALLPs. USB audio carries frame channels 0 to 9
in turn, one second each, each second starting with one flat block at (ch + 1) * 2000 as a marker.

```sh
T=toolchain/bin/tic6x-elf-
${T}gcc -O1 -mlong-calls -march=c674x -mlittle-endian -msdata=none -ffreestanding -c dsp_patches/chanscan/chanscan.c -o build/chanscan.o
${T}ld -EL -T dsp_patches/chanscan/chanscan_d75.ld -o build/chanscan.elf build/chanscan.o
python3 tools/dsp_patch.py re/archive_fw/d75_v103/seg/DATA_00E0_0x00E00000.bin build/chanscan.elf \
    build/d75_dsp_chanscan.bin --callp 11808cc0=chanscan_entry --callp 11813cdc=chanscan_entry \
    --bytes 5fff0=4470312e30312e3030543032:4470312e30312e3030523030
```

## Channel scan result (2026-12-13, flashed, 103 s, radio verified)

- First compiled C on the D75 DSP. Radio boots and runs normally.
- Idle: ch0 and ch1 carry wideband noise (RMS about 3000 after `>> 16`, peaks +-9800, DC about -3000).
  ch2 to ch9 are zero (ch6 shows +-9 during receive).
- FM carrier on band A's frequency: ch0 quiets to RMS 211, ch1 unchanged. Carrier on band B: ch1 quiets to
  RMS 212, ch0 unchanged. So ch0 = band A discriminator, ch1 = band B discriminator, same as the D74, and the
  D74 scaling `p[i] >> 16` fits.
- Recordings: `captures/d75_chanscan_idle.wav`, `captures/d75_chanscan_ab.wav`.

## Receive-only OpenD74 DSP build for the D75 (2026-12-13, built, not flashed)

`make d75-dsp` -> `build/d75_dsp_rx.bin`. Changes are behind `-DD75`; the D74 build still verifies all six CALLPs.

- `hook.c` needs three D75 addresses for receive: frame struct 0x1182D1B8, IPC sequence byte 0x800098A0
  (D74 0x8000CA60), and the mailbox send. Every other stock address in `hook.c` is in TX code that is only
  reached through the TX CALLPs, which the D75 build does not install.
- Mailbox send: the D74 trampolines 0x1181FE00 (L1D writeback, 0x8000BE60) and 0x1181FDE0 (send, 0x800043C0)
  have no D75 counterpart. The D75 inlines both at 0x1180F85C to 0x1180F8CC: L1DWB 0x01845040 = 1, mb[2] = seq,
  seq++, mb[0] |= 0x80, call 0x118299E0 (trampoline to 0x80002400, the D74's 0x80002000) with 1, CHIPSIG
  0x01C14174 and +4 = 4. `mb_send` repeats that under `D75`. Untested, and `-DD75_NOMB` disables it for now.
  The earlier automatic match 0x1181FDE0 -> 0x11829880 was wrong (trampolines look alike).
  The D75 sender also keeps an 8-entry queue of 17-byte messages (indices at B14+72 and B14+76).
- Layout (`link_d75.ld`): only the entry stub is in L2 (0x1183ED00, 288 bytes + 512 bss). Everything else is
  in DDR from 0xC203A000. `entry_d75.S` makes a far call because DDR is out of CALLP range.
- Size without M17: text 230 KB, rodata 44 KB, bss 131 KB, `__ddr_end` 0xC209CD24 of 0xC209FFE0. With M17
  (Codec2, 122 KB) the link is over by about 100 KB. Candidates: bss into 0xC201E000 to 0xC2030000 (72 KB,
  zero in every mode) or outside the image window, drop POCSAG (user's first choice to drop), then a mode.
- Not hooked yet: TX pack (speaker override, beeps), D-STAR decoder gate, TX modulators. So this image decodes
  and reports over USB status packets (`tools/dmr_pkt.py`) but plays nothing and sends nothing to the ARM.

## Receive-only image on hardware (2026-12-13, flashed, 120 s, radio verified)

- Boots, receive audio normal. 230 KB of our code loads and runs from the DDR window (0xC203A000+).
- `tools/dmr_pkt.py` on `captures/d75_rx1_idle.wav`: 92 packets, 0 CRC failures. Clock 278.41 MHz, so 139.2k
  cycles per block, same as the D74.
- Idle load, both bands on noise, all code in DDR: mean 105.8k cycles per block (D74 with hot code in L2: 84k).
  Front end 66.7k (D74 56k), NXDN 16.4k (14k), POCSAG 5.7k (4k), M17 sync 4.8k (3k), YSF 3.9k (2k), rest 8.3k (4k).
  Worst blocks 137k to 184k (YSF FICH spike 82.8k, NXDN 44.6k), the same spikes the D74 list has.
- Private stack use 6864 bytes.
- So DDR execution costs about 26 %. The front end's inner loops are the first candidates for the 4.8 KB of L2.

## Second receive image: speaker path and front end in L2 (2026-12-13, built, not flashed)

- TX pack hook. The D75 Swi body reaches the stock TX pack 0x11818E80 through two plain `B` instructions
  (0x11814D2C after a `bnop` to 0x11814D42, and 0x11814D38), not a CALLP. In both paths the group at 0x11814D42
  (B4 = A10, B3 = 0x11814D4C, A4 = A11) executes in a delay slot before the branch lands, so the target sees a
  normal call. `tools/dsp_patch.py --b SITE=TARGET` retargets them to `dmr_txpack_l2` (`entry_d75.S`), which
  jumps to `dmr_txpack` in DDR. That gives the speaker override (decoded voice), mute and beep code a place to run.
- L2. `dmr_rx_process` is 8.4 KB, too big for the 4.8 KB free. Under `D75` its per-sample loop is a separate
  function `fe_samples` in L2 (4.0 KB with the FIR unrolled 5 instead of 10, the window recompute moved to DDR).
  The D74 source path is unchanged and `build/opend74_dsp.bin` is byte-identical (sha256 46678c36...).
  L2 now ends at 0x1183FDC0, 576 bytes left. NXDN, POCSAG and vocoder hot code still run from DDR.
- GCC 15.3 for tic6x hits an internal compiler error (`emit_nop_after`, c6x.cc:4707) with
  `__attribute__((optimize("O2")))` or `("Os")` on that function, so per-function optimisation levels are out.
- Still to do for receive: D-STAR decoder gate (inlined at 0x11809C40 on the D75), mailbox test, M17 fit.

## ARM address inventory against V1.11 (2026-12-13)

- The D75 DSP-message handler 0xC00D37E0 is instruction-identical to the D74's 0xC00C2CC8 (ignores cmd < 0x80),
  so the DSP's 0x5A to 0x5F messages pass through stock D75 code the same way.
- `dmr/arm` uses 209 distinct stock code and table addresses. `tools/thumb_match.py` on V1.11 against D75 V1.03
  (function table from a new Ghidra project `THD74_V111`) maps 114 of them: function starts, addresses inside
  matched functions, literals, and addresses found by a masked 16-halfword comparison near the neighbour's shift.
  Result in `re/d75_arm_map.txt`.
- 95 are open: rodata tables (0xC0119EE8 handler table is known: 0xC0140224; the others at 0xC011xxxx to
  0xC015xxxx need content matching), the CAT command sites around 0xC002A7xx to 0xC002B9xx (debugcat), the
  menu table sites at 0xC00605xx, and functions that changed between the models.

## Second receive image on hardware: speaker stutter from false M17 presence

- `rx2_gmread.KEX` (TX-pack hook, `fe_samples` in L2): boots. Idle load mean 92k cycles per block (rx1: 106k),
  worst 133k to 142k. TX-pack hook max 5k.
- Symptom: speaker audio stutters on plain FM with open squelch. USB audio is continuous, so only the speaker
  path is affected.
- Bisect image `rx3` (hook cycling bypass / no beep poll / full, 10 s each): stutter 20 s of every 30. So the
  branch redirection and the L2 move are fine and the cause is in the hook body.
- Cause: with no ARM config both bands run in auto mode. The M17 receiver gets about 45 false syncs and 2.5
  false LICH passes per second per pair of bands on noise. Each LICH pass counts as presence (`band_syncs`),
  which sets `spk_valid` and replaces the speaker AF with silence for `HOLD_BLOCKS` (360 ms). This path is not
  counted in "mutes".
- Why the D74 does not show it: a squelched band there is flat (variance test, `idle_run`) and is skipped. On
  the D75 channels 0 and 1 carry discriminator noise at RMS about 3000 even when squelched, so no band is ever
  skipped. Open item: find a squelch state on the D75 (or add a noise squelch) before auto mode is usable. It
  also costs CPU, since both bands always run.
- Fix for now: builds without Codec2 (`M17=0`) compile the M17 receiver out (`m17_on` is 0). Image `rx4`,
  version `Dp1.01.00O04`, `$CA` 0x1CD1. DMR false syncs on noise remain (3 in several minutes), each a 360 ms
  gap.
- Stock stack: fill pattern 0xBEBEBEBE, top near 0x1183E600, high-water mark near 0x1183DF10, still fill at
  0x1183D800. The hook's use of the stock stack is not a concern.
- `make d75-dsp` takes `D75_EXTRA` (extra defines) and `D75_VER` (hex of the last three version characters).

## DMR from a simplex hotspot: discriminator is clean, receiver lacks MS-sourced sync

- Image `rx5` = `rx4` plus `-DDMR_TAP_BAND=1` (USB carries channel 1 at hook time). Version `Dp1.01.00O05`,
  `$CA` 0x1E90.
- In single-band mode the receiver that is switched off reads as an exact constant on its channel (seen: -965,
  -7193, -7250). The hook skips it as idle. So the idle skip does work for an off band, only not for a
  squelched one.
- Recording `captures/d75_tapB_dmr2.wav` (band B, FM, pi-star simplex hotspot, DMR voice traffic): four clean
  levels at about -4875, -4000, -3250, -2500 (DC -3590, outer deviation about +/-1190, RMS 830). Spectrum flat
  to 2.4 kHz, -14 dB at 2.4 to 3.6 kHz, -29 dB above. Sync correlation against the MS-sourced patterns reaches
  1.00 several times per second.
- The receiver finds almost nothing because `dmr_rx.c` only knows the BS-sourced sync (`BS_VOICE_SYNC`). A
  simplex MMDVM hotspot sends MS-sourced sync (noted as an open item in `research/ROADMAP.md`). This is not a
  D75 problem.
- gmread snapshots of the channel buffers do not match what the hook sees at feeder time (the buffers are
  reused later in the block). Use the tap, not snapshots, to look at channel contents.

## DMR voice decoded on the D75 (image `rx6`)

- `rx6` = `rx4` plus `-DDMR_MS_SYNC` (MS-sourced sync through an aux pattern slot, `dmr/dmr_rx.c`). Version
  `Dp1.01.00O06`, `$CA` 0xD80E. Host check: `dmr/test/ms_sync_check` on the tap recording gives 56 voice syncs,
  948 frames, LC ok 16 (without the flag: 9 frames).
- On the radio, single band B, FM, simplex pi-star hotspot, TG 91: decoded voice on the speaker (user: "it's
  working"). In 20 s: voice syncs 56 to 100, voice bursts 335 to 594, vocoder frames in 1683, prepared 1677,
  underruns 11, silent 5, LC decoded (group TG 91).
- Speaker override through the TX-pack hook works: gain 0.35 to 0.37 from AF rms 1300 over detect rms 3660.
- Load during the call with one band on: mean 77k to 90k cycles per block, worst block 127k to 163k (budget
  139.2k). Vocoder decode stage max 61k, band B receive max 101k. Open: the worst blocks exceed the budget, and
  dual-band reception during a call will be heavier.

## Overload reboots the radio

- `rx6`, dual band, both bands on the hotspot frequency (so both decoding the same DMR call): mean 117k cycles
  per block, worst block 195k (budget 139.2k), front end alone up to 126k. Voice garbled, then the radio
  rebooted twice and came back in single band. So sustained DSP overrun ends in a reset, presumably the ARM
  giving up on the DSP. Treat the budget as a hard limit.
- Interim guard, image `rx7` (`Dp1.01.00O07`): with no ARM config (`D75_NOMB`), band A defaults to stock only
  (`RXM_DSTAR`, nothing of ours runs) and band B stays auto. Remove when the ARM publishes RXCFG.

## Squelch flag candidates (memory snapshots across one signal-to-noise transition on band B)

- Method: 45 snapshots of L2 0x11820000 to 0x1183E000 and shared 0x80000000 to 0x80010000, single band B on a
  hotspot frequency. Band B went from DMR signal (snapshots 0 to 10) to noise (12 to 44). Bytes constant in each
  phase and different between them: 60 in L2, 15 in shared.
- The ARM-to-DSP sequence byte 0x80000002 stepped once at the transition, so the ARM sends one command when the
  squelch closes.
- Flag candidates, 01 with signal and 00 with noise:
  - shared 0x8000047A, in a block the ARM publishes just below the tone list at 0x80000480 (same address as the
    D74's `BEEP_LIST`). Neighbours: `11 00 [01] 00`.
  - L2 0x11829DA6, the DSP's copy of that block.
  - L2 0x118305E5 (`00 01 [01] 01 00`), L2 0x1182A3A2 and shared 0x80001132 (inside structures with counters).
- Not known yet: which byte belongs to band A, and what the flag does with tone squelch or DV mode. Needs one
  snapshot run in dual band with the squelch opened on each band in turn.
- Reading hot DSP variables through gmread is unreliable: the DSP's L1D cache holds them and memory shows stale
  values (the hook's `s16` buffer read the same 24 samples for 10 s). Values the ARM writes to shared RAM, and
  DSP variables written rarely, read correctly.
- `rx7_gmread.KEX` built and dry-run clean, not flashed.

## Squelch flag identified (static, ARM side)

- ARM 0xC00BDAA0(idx, value) writes one byte to shared 0x80000479 (idx 0), 0x8000047A (idx 1) or 0x8000047B
  (other). 0xC00BDA88 writes 0x80000478. Only caller of 0xC00BDAA0: 0xC006B58E. The bytes go out with class 1
  cmd 8 (sender 0xC00BDC28). This is the D74's "1/8, 0x80000478..7b" row in `research/arm_modes_ui.md`.
- So 0x80000479 is band A and 0x8000047A band B, matching the snapshot result (band B's byte followed the
  signal, band A's was 0 with band A off in single band).
- DSP copy in L2: 0x11829DA4 to 0x11829DA7 (same four bytes).
- Hook: `SQ_OPEN(b)` reads 0x11829DA5 + band. A band whose flag is 0 counts as idle and is skipped after
  `IDLE_BLOCKS`, like a flat band. D75 only. Image `rx8` (`Dp1.01.00O08`, `$CA` 0xBE64), not flashed, so this
  is untested on the radio.
- Not checked: what the flag does with tone squelch, DV mode, or while the other band has priority. The D74
  has the same open item (ROADMAP "Squelch-based idle skipping never triggers"), and the same bytes exist there.

## Poke command in the ARM reader

- `d75/gmread` now also takes `GM E0AAVV,01`: write byte VV to 0x80001F00 + AA, then read it back. Only the
  OpenD74 config page is reachable. Cave is 104 bytes at 0xC019D000.
- PC side: `tools/thd75mem.py --regions poke ADDR HEX` and `rxmode A B` (writes RXCFG, magic last). This sets
  per-band RX modes, and the other config words, before any ARM port exists.
- Image `rx8_gmread2.KEX` = `rx8` DSP plus this reader. Not flashed, so the poke is untested on the radio.

## Image `rx8_gmread2` on hardware

- Squelch gate works: band B squelched gives "blocks skipped" rising on both bands and a hook load of 7.0k to
  7.4k cycles per block (was 92k). Opens with the stock squelch, DMR decodes as before.
- Poke works: `thd75mem.py --regions rxmode dstar dmr` shows up in the DSP status ("A D-STAR, B DMR") within a
  few seconds. RXCFG is lost at power-off.
- DMR call, single band B, auto mode: mean 75k, worst block 120k to 147k, vocoder underruns 78 of 3690 frames.
  User hears snap and crackle.
- Same call, band B DMR-only: mean 58k to 66k (front end 35k, voice 22k to 33k), worst block 100k to 138k.
  Speaker mutes between transmissions work (3 in 60 s).
- For comparison the D74 runs 80k to 92k worst during voice (PLAN.md "Profile v3"). D75 stages are about 1.3 to
  1.5 times slower: vocoder decode stage 60k to 76k (D74 40k to 46k), burst decode 57k (44k), front end 35k per
  band with only the sample loop in L2 (28k). Not explained yet. To check: cache configuration (L1PCFG, L1DCFG,
  MAR194) and whether stock interrupts inflate the cycle counts.
- One reboot 8 s after the first `rxmode`: most likely my own doing. A background job of mine issued a GM read
  while another process was using the serial port, so the two command streams interleaved. The reader does not
  validate addresses, and a garbled command can make the ARM read an unmapped address. A repeat of the same
  `rxmode` with nothing else on the port ran 60 s without a reboot. Rule: one process on the serial port.
- Unused L2 seen through the stack fill pattern (0xBEBEBEBE), after about 20 minutes of receive only:
  0x1183665C to 0x11837D74 (5.9 KB of one task stack), 0x1183D610 to 0x1183DF10 (2.3 KB of the main stack), and
  600 to 900 bytes in each of five 1 KB stacks from 0x11837E5C. Possible extra L2 for hot code, but only after
  the high-water marks are checked in transmit and the other modes.

## Why the D75 is slower, and L2 reclaim ruled out for now

- User, band B DMR-only: crackle gone. Dual band with band A stock-only: no garble, no reboot. Band A is not
  heard while band B plays decoded DMR (the override replaces the mixed speaker AF, same as upstream).
- Cache setup looks the same on both radios: D74 0x11811CC0 and D75 0x1181FED0 write L2CFG, L1DCFG and L1PCFG
  from a config struct, and the MAR mask word is 0x00020000 in both images (D74 0x11830D2C, D75 0x1183BCFC).
- The likely reason for the slower stages is placement. The D74 build keeps 35.5 KB of hot code (`hook.o`,
  `dmr_rx.o`, everything marked `.l2text`) and 12.7 KB of data in L2. The D75 build has 4.3 KB in L2 and
  `link_d75.ld` sends every other `.l2text` function to DDR.
- Unused stack as extra L2: combining the earlier multi-mode watch (idle, DV RX, FM RX, FM TX, DV TX) with
  today's snapshot, only 9.0 KB of stack fill was never touched, in eight pieces, the largest 2.4 KB
  (0x1183665C) and 2.3 KB (0x1183D610). The big task stack that looked 5.9 KB free in receive goes 3.5 KB
  deeper in another mode. Not worth the risk.
- `make d75-dsp D75_NOMB=` builds with messages to the ARM on (image `rx9`, `Dp1.01.00O09`, `$CA` 0x179B, not
  flashed). The band A default no longer depends on that flag.

## D75 mailbox sender works (image `rx9_gmread2`)

- 60 s of DMR traffic on band B, DMR-only: 70 caller-ID announcements sent, 0 deferred, no hang or reboot.
- Read from the ARM side afterwards: mailbox 0x80000080 = `00 5a 4b 0c ...` (class 0, cmd 0x5A, sequence 0x4B,
  12 payload bytes, valid bit cleared again), and the sequence byte at 0x800098A0 = 0x4C. So the message
  arrived with the expected header and the ARM consumed it. The stock handler ignores cmd below 0x80.
- This confirms `IPC_SEQ_ADDR` 0x800098A0, the L1D writeback at 0x01845040, the trampoline 0x118299E0 and the
  CHIPSIG write. `D75_NOMB` is no longer needed as the default.

## Transmit hook (image `tx1`, not flashed yet)

- TX object T = 0x11834580 (D74 0x11827448). Found in live L2 memory by its pointer fields: upsampler
  {0x11835718, 0x11835858, 8, 80} at +8, buffers 0x118344E0 / 4500 / 4510 / 4520 at +28 to +40, modulator
  buffer 0x11834530 (int16 x 24) at +44, mode byte at +24. The layout matches the D74's, and the code uses the
  same offsets (776 for the DV sub-object, 2328 / 2330 ring index and ring, 2394, 2430 release flag).
- So: ring index 0x118351C4, ring 0x118351C6 (6 x 9 bytes), PTT-released flag 0x11835206.
- State base 0x118335A8 (D74 0x11826700): path select at +18, modulator gain object at +368 = 0x11833718
  (reads shift 14, gain 16384).
- Dispatcher: function 0x11813D20, entered through trampoline 0x118287C0, called by CALLP 0x11814D20 in the Swi
  body, no arguments. It inlines the FM chain. The DV generator is still a function (0x11812BE0).
  TX-active test 0x11825740(2) is a pure getter: byte 0x1183456C == 3.
- Hook: `d75_txdisp` (entry_d75.S) replaces that CALLP, runs the stock dispatcher, then `d75_tx_post()` on the
  private TX stack. It negates the modulator buffer into `out`, calls `tx_common`, and writes it back negated.
- D75 rule: without a TXCFG block that has a source ID, a key-up is never altered. TXCFG comes from
  `tools/thd75mem.py --regions txcfg dmr DST SRC pc|tg CC simplex|duplex` until the ARM side is ported.
- `make d75-dsp` now passes the D74's on-air `DSP_FLAGS` (deviation factor 1.68 relative to the stock GMSK peak
  and so on). Those are calibrated for the D74 and unverified here.

## Image `tx1` on hardware, stage 1 (stock D-STAR key-up, no TXCFG)

- User: D-STAR transmit works and was heard on a second D-STAR radio. Receive unchanged.
- Hook counters read from DSP memory afterwards: `tx_n` 1, `tx_dv` 1, `tx_blocks` 7166 (3.6 s), `tx_on` 0
  (passed through), `tx_peak` 2622 (stock GMSK peak in `out` units), `tx_gs` shift 15 / gain 14840 (0.453),
  `tx_lim` 32767. So the TX-active byte, the DV mode byte, the modulator buffer and the gain object are right.
- The transmit status records did not arrive over USB: the 24-entry status queue overflows and the last
  records of each batch are dropped (known upstream item). Read the counters with gmread instead, or drop the
  M17 records from builds without M17.

## First DMR transmission, measured off air (image `tx1`, TXCFG poked: PC 9990, simplex)

- Hotspot dashboard: nothing. Hook counters: DMR, 23 to hundreds of bursts, `tx_amp_used` 4404 (1.68 x 2622),
  `tx_dmr_peak` 7247, transcoder 60 frames, no underruns.
- Recording through an IC-9700 (FM, FIL1, USB output = 12 kHz IF, 48 kHz), demodulated on the PC
  (Hilbert, mix from 12 kHz, phase difference, RRC matched filter, least-squares fit to the sync symbols):
  - D75: 26 data syncs at 60 ms then 21 voice syncs at 360 ms, correlation 0.99, 30 ms bursts with carrier
    between. Outer deviation 1271 Hz (nominal 1944). Centre -632 Hz.
  - Hotspot (pi-star, simplex, TG 91): voice syncs at 360 ms, outer deviation 1820 Hz, centre +791 Hz.
  - Polarity: the voice sync correlates with the same sign for both, so the D75's polarity is right.
- So two faults: deviation at 65% (factor 1.68 -> 2.57), and the D75 1423 Hz below the hotspot's transmit
  frequency. The second is oscillator error on both sides (the 9700 is the reference): hotspot about +790 Hz,
  D75 about -630 Hz. Upstream handles this with the digital TX trim (ARM `trim.c`, not ported).
- `out` scale at this operating point: 1271 Hz / 4404 = 0.289 Hz per unit.
- Image `tx2`: D75 default factor 2.57, and a runtime calibration block TXCAL at 0x80001FA0
  ("TXCL", k x 1000, dc x 1000) read with TXCFG at each key-up. dc is a fraction of the stock GMSK peak and
  shifts the carrier: +1423 Hz needs about +1.88.

## Image `tx2` measured off air

- Deviation with factor 2.57: 1944 Hz outer. Correct.
- DC term 0.834 (2186 units, aimed at +630 Hz): no lasting shift. The carrier starts near -330 Hz and settles to
  -630 Hz within about a second, so the modulator path is AC-coupled for this purpose. A carrier shift has to
  come from the synthesizer, as on the D74.
- Hotspot after RXOffset = TXOffset = -800 in pi-star: centre +50 to +67 Hz (was +791), deviation 1810 to 1825.

## DMR transmit works (images `tx2` DSP + `cid4` ARM, flashed as `tx3`)

- TXCFG poked (private call 9990, simplex, CC 1), TXCAL poked (factor 2.57, trim +640 Hz).
- Off air through the IC-9700: centre within 15 Hz of zero, outer deviation 1900 to 1920 Hz.
- Hotspot (pi-star, simplex, offsets -800): logged the call with BER 0.5%, BrandMeister parrot answered, and the
  D75 decoded the reply on band B. User: sounded fine.
- So the D-STAR to AMBE+2 transcoder, the DMR framing, the PTT-release hold and the ARM frequency trim all work
  on the D75. The trim hook's `DISP_SEL` is the PTT band, and the synthesizer follows a 640 Hz change to within
  the measurement error.
- A stock D-STAR key-up with the trim hook installed and no TXCFG still decodes on the 9700.
- Still PC-set and lost at power-off: TXCFG (target, ID) and TXCAL (trim). The permanent versions are the UR
  field parser and the menu items in `ui.c`, `menu.c` and `trim.c`.

## Merge of upstream/main (2026-12-13: P25, dual D-STAR, MMDVM terminal mode, stacks above the image window)

- The merged tree builds D74 images byte-identical to pristine upstream/main (checked in a scratch worktree).
- D75 link (`link_d75.ld`):
  - `HIFREE` / `HIBSS` at 0xC20B8000 / 0xC20B0000 as upstream. On the D75 0xC20A0000 to 0xC20C7FFF reads as
    0xAA with scattered single-bit differences after hours of use (power-up pattern, never written).
  - `LOWFREE` 0xC2020000 to 0xC202FFFF for hook.c's 56 KB of state: zero in the file and in every watch pass.
  - With that P25 fits: `__ddr_end` 0xC20945B8 of 0xC209FFE0.
- Upstream's MMDVM terminal mode is compiled out of the D75 build (the D75 has Reflector Terminal Mode in stock,
  and upstream's calls D74 routines). Its dual D-STAR hook is not installed on the D75 either.
- The D75 idle tick moved from cmd 0x61 to 0x6F (upstream now uses 0x61 / 0x62). TXCAL moved to 0x80001FB0
  (0x80001FA0 is upstream's DBGCTL). The D75's SETW (0x80001F40) and RXEN (0x80001F78) sit in the area the D74's
  terminal ring uses, which is unused on the D75.
- Sync slots: `DMR_MAXAUX` is 4 with `DMR_MS_SYNC` (MS, YSF, M17, P25), and the MS pattern is switched with
  the band's DMR mode like the others.
- T+24 mode 3 (new on the D75, runs the DV generator like mode 2) now counts as DV in `d75_tx_post`.

### upstream `research/d75_dsp.md` against what was measured here

Agrees: feeder sites and target, frame struct, TX-pack branch sites, TX object and its buffers, mixer state
0x118335A8, gain 0x11833718, DV generator object 0x118348AC with ring index / ring / release flag at
0x118351C4 / 0x118351C6 / 0x11835206, mailbox addresses.

Differs or is now settled:
- "DDR unused 0xC2000000 to 0xC202FFFF": not so. 0xC2000000 to 0xC201FFFF holds static non-zero data at run
  time although the file is zero there (probably the codec, loaded from elsewhere). Only 0xC2020000 to
  0xC202FFFF stayed zero.
- Free L2 tail 0x1183ED00 to 0x1183FFFF: confirmed usable (code has run there for hours).
- Stock sequence byte: 0x800098A0 (their candidate was "near 0x800098A4"). The inlined send is reimplemented
  in `mb_send` and works.
- 0xC20A0000 and up: canary check done, see above.
- New from their notes and not used yet: the D-STAR decoder branch `[b0] b` at 0x1180D3AC to 0x118099A0 with
  band A state 0x1182E8F8, and the TX branch sites 0x118140CC / 0x118140D0.

## Merged image `m1` on hardware

- User regression pass, all good: FM receive in dual band, DMR receive with caller ID, stock D-STAR key-up,
  parrot call from UR = `PC9990` with the stored ID and trim. So the new memory regions (stacks and Codec2
  arena above the window, hook state at 0xC2020000) hold up in receive and transmit.

## Speaker level in DV mode: volume byte and measured curve (image `m2`)

- Band A, DV, UR = DMR target (image `menu2`): the parrot reply decoded but was silent. In DV mode the stock
  speaker AF (frame +24) is zero unless D-STAR voice is decoded, so `sqrt(E_af / E_det)` is zero.
- Volume knob = byte 0x80000478 (first byte of the class 1 cmd 8 block, whose next two bytes are the per-band
  audio flags). Seen from 0x06 to 0xC0 while the knob was turned. DSP copy: 0x11829DA4 (handler at 0x80004AC0
  copies the word and flags a change).
- Measured in FM on a DMR channel (gain = AF / detector level as the hook reports it, knob byte read over
  gmread at the same time):

  | knob byte | 6 | 15 | 18 | 39 | 43 | 63 | 75 |
  |---|---|---|---|---|---|---|---|
  | gain | 0.032 | 0.083 | 0.112 | 1.03 | 1.48 | 7.73 | 16.9 |

  About 0.9 dB per step at the low end and 0.6 dB per step at the top. Not measured above 75.
- `spk_override` on the D75 uses that curve (16-entry table, step 8, flat above 112) whenever the stock AF is
  below rms 30, and the measured ratio otherwise.

## Busy flag replaces the audio-on flag for the idle skip (image `m3`)

- Image `m2`, band A in VFO, DV, UR = `TG91`: no audio at all, while FM channel 40 decodes. The per-band
  "audio on" byte (0x11829DA5 + band) stays 0 in DV mode unless the signal is D-STAR, so the band was skipped.
- Watched against CAT `BY 0` for 60 s with hotspot traffic coming and going, band A in DV: 0x1182A22A and
  0x1182D5E5 (band A receive object + 0x3D) both follow BY exactly, the audio-on byte stays 0. The band B twins
  are 0x1182A3A2 and 0x118305E5, which were in the earlier signal-to-noise diff for band B in FM.
- `SQ_OPEN(b)` now reads object + 0x3D: 0x1182D5E5 + band * 0x3000.

## Image `m3` on hardware: DMR on band A in DV mode

- Status packets with band A in VFO, DV, UR = `TG91`: mode "A DMR", voice syncs and bursts counting, LC = TG 91,
  4400 vocoder frames, speaker gain 0.2111 from the volume table (AF rms 0). Still no sound: the stock firmware
  keeps the speaker shut in DV mode.
- Menu "FM Auto Det. on DV" (item 132, label 188) set to On fixes it: the radio then opens analog audio for a
  non-D-STAR signal and the override replaces it. User: audio works and levels line up with FM channels. Upstream
  relies on the same setting on the D74 (`research/arm_modes_ui.md`). This is a user-facing requirement for
  digital modes on a DV channel.
- Programming mode: one flash attempt got no handshake and the radio showed "data error!", after my CAT polling
  had been running on the port shortly before. The attempt's trace is empty. A second attempt after a clean
  power cycle flashed normally. Stop all serial traffic before the radio goes into programming mode.

## YSF receive crackle: block overruns (2026-12-14)

30 s status captures during YSF receive on band A (`captures/d75_w3_ysf.wav`, `_w4_`, `_w5_`), budget 139.2k
cycles per block:

| image | change | FICH stage worst | DCH worst | worst blocks (2 s windows) |
|---|---|---|---|---|
| w3 (O16) | none | 79k | 58k | 128k to 145k |
| w4 (O17) | frame slicing and FICH decode in separate calls (`ysf_rx.c`, D75 only) | 42k | 58k | 119k to 147k, 3 of 14 over budget |
| w5 (O18) | also: `rx->busy = 1` when an aux sync callback ran (`dmr_rx.c`, FE_SPLIT only) | 42k | 59k | 105k to 124k, none over budget |

- Vocoder underruns 0 in all three. Mean load 57k to 70k.
- Open: the worst blocks in w5 still show front end ~46k (mean 27k) together with YSF ~40k, so the busy flag did
  not separate those two as intended. The front end's extra ~20k may not be the aux callback. The gain in w5 came
  from somewhere (the DCH block is now 95k total), but the mechanism is not confirmed.
- User on w5: "sounding fine", perhaps a crackle every few seconds, hard to tell from speaker buzz.

## Volume-knob fallback removed (2026-12-14)

With "FM Auto Det. on DV" on, the stock audio path carries a level in DV mode, so `spk_override` copies it as in
FM: speaker records in the three YSF captures read AF rms 847 to 919 (w3, w4) and 364 (w5) with a signal present,
against the fallback's threshold of 30. Without the setting the radio discards the audio regardless, so the
fallback never produced sound on its own. Removed from hook.c. The knob-to-gain table stays in this file's
earlier section in case a DV path without the setting is ever wanted.

## Code fetch cost: DDR against shared RAM (2026-12-14, image `b1`, `-DSLED`)

Two 8 KB runs of 2000 `nop` on the same L1P sets, one at 0xC2096000 (DDR) and one at 0x80016000 (shared RAM), each
timed cold (the other ran last) and warm, once every 2048 idle blocks. 127 runs, values steady within 0.5%:

| | cold | warm | per 32-byte line fetched (251 lines) |
|---|---|---|---|
| DDR | 16,450 to 16,570 cycles | 2,013 | 58 cycles |
| shared RAM | 9,709 to 9,723 | 2,013 | 31 cycles |

- Shared RAM 0x8000E100 to 0x8001FFEF: zero in the image, zero in 193 read passes over 90 s with the user receiving,
  keying up, using menus and toggling the display mode. Not covered: GPS logging, Bluetooth, APRS, recording.
- `link_d75.ld` now has `SHFREE` (0x8000E100, 73.2 KB) and `.shtext`: the D74's L2 set (hook.o and dmr_rx.o text,
  `.l2text`, 21.2 KB) plus the per-frame stages voc.o, ambe3600x2450.o, ecc.o, mbelib.o, mini_libc.o and ysf_rx.o.
  69.5 KB used, `__sh_end` 0x8001F080. Still in DDR: dmr_rx.o's burst decode (`.ddrtext`, 13.9 KB), k5, golay24,
  NXDN, P25, POCSAG, all transmit code.

Image `sh1` (DSP `O1E`, hot code in shared RAM) on the radio, YSF reflector, 240 s (`captures/d75_sh1_ysf.wav`,
1770 voice frames), against image `w5` (same code, all in DDR):

| | w5 (DDR) | sh1 (shared RAM) |
|---|---|---|
| worst blocks | 105k to 124k | 80k to 112k |
| mean during voice | 57k to 66k | 50k to 55k |
| front end, mean | 27.4k | 23.9k |
| FICH stage worst | 42.0k | 40.3k |
| DCH stage worst | 59.1k | 55.3k |
| voice stage worst | 29.9k | 27.0k |
| vocoder decode stage worst | 56.3k | 53.0k |
| vocoder setup stage worst | 26.4k | 17.2k |
| idle | 7k to 9k | 6.4k |

- Vocoder underruns 0, silent frames 2 of 1770.
- The stages gained 5 to 8%, not the near-half of their cost predicted from the fetch benchmark. So a stage's cost
  is not mostly code fetch: wrong model. Margin to the 139.2k budget went from 15k to 27k.
- The worst blocks still pair a front end of 41k to 45k (mean 24k) with a YSF stage. The sync callback cannot be
  the cause: it fires about 8 blocks after the frame is complete, and the stages are done within 4. Unexplained.
  One candidate, not tested: the stage in the previous block evicts the front end's data from L1D, and the front
  end pays to fetch it back from DDR.

Image `sh1`, DMR on band B (channel 40), 60 s (`captures/d75_sh1_dmr.wav`): worst blocks 90k to 135k (three
2 s windows above 127k), mean 53k to 67k, burst decode worst 52k (57k before, still in DDR), front end 27k to 28k
mean, vocoder decode stage 54k, 24 vocoder underruns. DMR is now the tight mode: its burst decoder was the code
left in DDR.

Layout `sh2` (DSP `O1F`): the shared-RAM set drops the pager's sample loop and the mbelib / ambe / ecc functions
the decode path never calls (9.4 KB) and takes dmr_rx.o's `.ddrtext` (burst and LC decode, 13.9 KB). 71.9 KB used,
`__sh_end` 0x8001FA00.

Image `p1` (DSP `O1F`, layout `sh2`), DMR on band B, 60 s (`captures/d75_sh2_dmr.wav`): worst blocks 99k to 142k,
mean during voice 66k (front end 28k, voice and rest 37k), burst decode worst 52.4k, vocoder decode stage 53k,
7 underruns in 4570 frames.

- Moving the burst decoder to shared RAM changed nothing (52.3k before, 52.4k after). Its cost is computation,
  not code fetch. Same lesson as the YSF stages.
- The worst blocks are front end 92k to 94k (the profile's front-end figure includes the burst decode, which
  `dmr_rx_process` services) plus 46k of voice. So a DMR peak is sample loop about 28k + burst decode 52k +
  speech rendering 37k to 46k.
- User: NXDN and P25 transmit both heard by the hotspot (NXDN ID set in menu 994, P25 with the trim fix).

Image `sp1` (DSP `O20`, voice burst decode split in two), DMR on band B, 60 s (`captures/d75_sp1_dmr.wav`):

| | `p1` (one step) | `sp1` (split) |
|---|---|---|
| burst decode, larger part | 52.4k | 45.3k |
| worst blocks | 99k to 142k | 87k to 130k |
| mean during voice | 66k | 61k |
| underruns | 7 in 4570 | 12 in 3852 |

- The split point is poor: timing search, refit and slicing are 45k of the 52k, the frame output only about 7k.
  The worst blocks are still front end 87k to 88k (sample loop plus the 45k) with 40k of voice.
- No window over the 139.2k budget in this capture. Margin about 9k.

Image `sp2` (DSP `O21`, voice burst decode in three blocks), DMR on band B, 60 s (`captures/d75_sp2_dmr.wav`):

| | `p1` (one step) | `sp1` (two) | `sp2` (three) |
|---|---|---|---|
| front end incl. burst work, worst | 92k to 94k | 87k to 88k | 60k to 68k |
| worst blocks | 99k to 142k | 87k to 130k | 75k to 124.5k |
| mean during voice | 66k | 61k | 67k |
| underruns / frames | 7 / 4570 | 12 / 3852 | 26 / 3444 |

- "Worst burst decode" still reads 44.0k. That figure is the maximum over every kind of burst, so it is now set by
  a kind that is not split (the sync burst, or a data burst such as a terminator with LC). The two highest blocks
  (122k, 124k) have the front end at 68k with 55k of voice, which fits a terminator decoded while queued speech is
  still being rendered: once per call.
- Underruns are up (26, equal to the silent-frame count). Not explained. Different callers and signal quality
  between captures, so it may not be the split, but it is not ruled out. User: audio sounds okay.
- Margin to the 139.2k budget in this capture: 15k. `__ddr_end` is 0xC2082DB8 since the hot code left DDR, so
  about 119 KB of DDR is free.
