CC = arm-none-eabi-gcc
CFLAGS = -mcpu=arm926ej-s -mthumb -mthumb-interwork -Os -ffreestanding -fno-builtin -nostdlib -Wall $(EXTRA)
STOCK_FW ?= ../../re/v111/00_FIRMWARE_00200000.bin
# base image: the stock V1.11 FIRMWARE segment
BASE_FW ?= $(STOCK_FW)
OUT ?= ../../build/fw_callerid.bin

# power-on logo: full screen 240x180 (logo.c + tools/boot_logo.py --full). LOGO is boot_logo.py's source
# option: default boot_logo.jpg (OpenD74, 480x360 -> 240x180); LOGO="--image /path/logo.png" (240x180) or
# LOGO="--text N0CALL" to override; LOGO= keeps the stock KENWOOD logo
LOGO ?= --image boot_logo.jpg
LOGO_BIN ?= ../../build/logo_full.raw
PYV  ?= ../../.venv/bin/python
LOGO_OBJ   = $(if $(strip $(LOGO)),logo.o)
LOGO_PATCH = $(if $(strip $(LOGO)),--bl c006270e=boot_logo:c00a8c14)

callerid.elf: callerid.c ui.c menu.c sdlook.c version.c trim.c walk.c dualdv.c mmdvm.c logo.c link.ld $(BASE_FW)
	$(if $(strip $(LOGO)),$(PYV) ../../tools/boot_logo.py --full $(LOGO_BIN) $(LOGO))
	$(if $(strip $(LOGO)),$(CC) $(CFLAGS) '-DLOGO_BIN="$(LOGO_BIN)"' -c logo.c -o logo.o)
	$(CC) $(CFLAGS) -DUI_LINES -c callerid.c -o callerid.o
	$(CC) $(CFLAGS) -c ui.c -o ui.o
	$(CC) $(CFLAGS) '-DMENU_SRC="$(BASE_FW)"' -c menu.c -o menu.o
	$(CC) $(CFLAGS) -c sdlook.c -o sdlook.o
	$(CC) $(CFLAGS) -c version.c -o version.o
	$(CC) $(CFLAGS) '-DMENU_SRC="$(BASE_FW)"' -c trim.c -o trim.o
	$(CC) $(CFLAGS) -c walk.c -o walk.o
	$(CC) $(CFLAGS) -c dualdv.c -o dualdv.o
	$(CC) $(CFLAGS) -c mmdvm.c -o mmdvm.o
	$(CC) -mcpu=arm926ej-s -mthumb -nostdlib -T link.ld -Wl,--no-warn-rwx-segments -o $@ callerid.o ui.o menu.o sdlook.o version.o trim.o walk.o dualdv.o mmdvm.o $(LOGO_OBJ) -lgcc

# handler-table entry 92 (DSP-message handler) 0xc00c2cc9 -> dmr_dsp_handler
# main-screen layout (ui.c, see re/ui_layout_notes.md):
#  0xC013DB98 / 0xC013DBB8: INACTIVE region table, layout 1 (empty in stock) -> single-band strip regions
#  0xC013D384 / 3AC / 564 / 58C: ACTIVE A L4, A L5, B L4, B L5 idx 4 (empty) -> dual-mode call line
#  0xC002EDBC/C8/D4/E0: UI inactive-kind redraw entries 0xA..0xD (single-band panes) -> single_strip
#  0xC002ED50 + 12*(k-1), k = 1..9: inactive-kind redraw entries (dual mode) -> dual_inactive
UI_PATCHES = --word c013db98=strip_a:00000000 --word c013dbb8=strip_b:00000000 \
	--word c013d384=dv_call_a4:00000000 --word c013d3ac=dv_call_a5:00000000 \
	--word c013d564=dv_call_b4:00000000 --word c013d58c=dv_call_b5:00000000 \
	--ptr c002edbc=single_strip:c002ef3b --ptr c002edc8=single_strip:c002ef75 \
	--ptr c002edd4=single_strip:c002ef97 --ptr c002ede0=single_strip:c002efb9 \
	$(foreach a,c002ed50 c002ed5c c002ed68 c002ed74 c002ed80 c002ed8c c002ed98 c002eda4 c002edb0,--ptr $(a)=dual_inactive:c0053aa9)
# DMR ID / NXDN ID menu items (menu.c, see re/menu_notes.md option A): Configuration > System > 993 / 994 / 995 (DMR ID, NXDN ID, Pager RIC), new items 201..203
#  item table 0xC012F138 relocated: 6 literals + 2 adr->ldr (+ the old table's first word as their literal),
#  count bounds 201->202 / wrap 200->201, System subgroup 3->4 items; text-editor map via a literal;
#  label getter 0xC0000238 hooked (ldr r3,[pc,#0]; bx r3; .word t0_label). Item 206 = 998 "P25 NAC" (bounds 207 / wrap
#  206, System 9 items). Text-editor descriptors 0xC0060240 relocated to ed_desc (menu.c, slots 41..43 + 47): 9 literals,
#  and the adr at 0xC0060208 becomes ldr from the old table's first word, which then holds ed_desc
MENU_PATCHES = $(foreach a,c003ed58 c005f150 c0069a7c c0088034 c012ea2c c012ef2c,--word $(a)=menu_items:c012f138) \
	--half c012f0f0=4911:a111 --half c012f118=4807:a007 --word c012f138=menu_items:00050036 \
	--half c012f106=2dcf:2dc9 --half c012ed3c=2dcf:2dc9 --half c012ed42=22ce:22c8 --half c0150430=0009:0003 \
	--half c005e5f8=4b06:a306 --word c005e614=str_map:00010099 \
	$(foreach a,c005e850 c005eb7c c005ee5c c005f144 c005f3b8 c005f5c4 c005f8fc c005fbc0 c005ff54,--word $(a)=ed_desc:c0060240) \
	--half c0060208=480d:a00d --word c0060240=ed_desc:007f7f00 \
	--half c0000238=4b00:b538 --half c000023a=4718:0004 --ptr c000023c=t0_label:f00f000d \
	--bl c005eba2=ed_key:c005f5c8
# SD DMR-ID lookup (sdlook.c): Fs task main loop's dispatcher call -> fs_hook (handles 0x01208001, else stock)
SD_PATCHES = --bl c01644b8=fs_hook:c007fef0
# digital TX frequency trim (trim.c): TX-on frequency call, list editor 130 for menu item 204 (996)
#  bl @ 0xC00C561E (TX on: c00632c4(hz, band)) -> tx_freq; item->editor lookup c003dea0 and T1 option text c0003d54
#  replaced (ldr r3,[pc,#0]; bx r3; .word fn); list-editor descriptor table 0xC003ED5C relocated (5 literals)
TRIM_PATCHES = --bl c00c561e=tx_freq:c00632c4 --bl c00c582c=tx_off:c00c5898 \
	--half c003dea0=4b00:b430 --half c003dea2=4718:0001 --ptr c003dea4=le_lookup:00102200 \
	--half c0003d54=4b00:b538 --half c0003d56=4718:0004 --ptr c0003d58=t1_text:f00b000d \
	$(foreach a,c003e180 c003e354 c003e808 c003e86c c003ed50,--word $(a)=le_desc:c003ed5c) \
	--half c003eb28=4b8c:a38c --half c003ecec=481b:a01b --word c003ed5c=le_desc:5f000700
#  (two functions address the table with adr: they become ldr from the old table's first word, which now holds le_desc)
# stock beeps on digital channels (walk.c): count tone-on / tone-off in the DSP-control task (handlers 151 / 152 of
# table 0xC0119EE8) so the DSP can re-create beeps its speaker override would erase
BEEP_PATCHES = --ptr c011a144=beep_on:c00c2d21 --ptr c011a148=beep_off:c00c2d33
# MMDVM modem (mmdvm.c): the Com router's owner-1 (CAT) consumer call c008f3be -> mmdvm_com, which splits MMDVM
# frames (E0 len cmd ...) out of each received chunk and passes the CAT bytes on to c00c25e2
MMDVM_PATCHES = --bl c008f3be=mmdvm_com:c00c25e2 \
	--bl c00c3406=term_tx_prep:c00c55de --bl c00c399c=term_tx_step:c00c56c8 --bl c00c39d8=term_tx_step:c00c56c8 \
	--bl c00c5702=term_pa_on:c00632cc
# terminal-mode TX with the transmitter off (mmdvm.c, research/rf_off_tx.md): TX prepare (handler 17), the state-8/9
# step dispatcher calls and the PA-on call go through mmdvm.c; with mmdvm_term off they call the stock functions
# version shown on the radio (version.c): version getter c006a72c -> ldr r3,[pc,#0]; bx r3; .word fw_version
VER_PATCHES = --half c006a72c=4b00:b57f --half c006a72e=4718:0006 --ptr c006a730=fw_version:24092500 \
	--bytes c00000a0=56302e303462202020202020202020:56312e31312e303030202020202020 \
	--bl c002b0d2=stock_version:c0027a50 --bl c00b6200=stock_version:c0027a50
# (header version field "V1.11.000" -> "V0.04b": bootloader "Current Version" + update-protocol compare;
#  CAT FV and c00b6200 keep reading "V1.11.000" through stock_version)
# dual D-STAR receive, as the TH-D75 (research/dual_dstar.md): the stock DSP already runs a D-STAR receiver and an
# AMBE decoder per band and mixes both; only these UI-task checks keep the second band out of DV/DR. DV is allowed
# on both bands; DR only while the other band is not DR (the D74 has a single DR route state).
#  [MODE] key c008d838: "other band DV/DR" check -> never (cmp #255); DV->DR toggle c008d872 -> mode_dvdr (DV while
#   the other band is DR)
#  mode set c0011950: band A / B DV -> ok; DR refused only against DR
#  channel recall/scan c001ed7a: same per band;  [MR] c0011da6, CAT MD/FO c00153ca/c0015410: no cross-band check
#  priority scan c0011cee: drop the band-B refusal (band A's stays, as the D75)
#  display: c0037e6c resets the radio (fatal 0x600003) when c0039584 finds the (layout A, layout B) pair in the
#  blacklist at 0xC013DBF4 = every DV/DR pair (4..7, 4..7); terminate the list at its first entry
#  UI: "DV band" getter c001a0a4 -> dv_band (dualdv.c); D-STAR RX event slots -> rxw_* (event band for dv_band)
#  kept stock for now: the power-on fix-up c0011c7e (both DV/DR at boot -> band B back to FM), a safety net
DUAL_PATCHES = --half c008d83a=fb6e:fa12 --half c008d83c=28ff:2801 --bl c008d872=mode_dvdr:c0011e32 \
	--half c001195e=d015:d00b --half c0011980=46c0:d01c --half c0011992=d010:d006 --half c00119aa=46c0:d007 \
	--half c001edb8=d010:d006 --half c001edd0=46c0:d017 --half c001ede2=d00b:d001 --half c001edf0=46c0:d007 \
	--half c0011da6=e00c:d10c --half c00153ca=e047:d147 --half c0015410=e008:2e00 \
	--half c0011cee=e010:2000 --half c013dbf4=ffff:0004 \
	--half c001a0a4=4b00:b5f8 --half c001a0a6=4718:2400 --ptr c001a0a8=dv_band:fed0f7f6 \
	--ptr c0160154=rxw_ed00:c004410d --ptr c016015c=rxw_ed01:c0044115 --ptr c0160164=rxw_ed0d:c004411d \
	--ptr c016016c=rxw_ed03:c0044125 --ptr c0160174=rxw_ed04:c004412d --ptr c016017c=rxw_ed02:c0044135 \
	--ptr c0160184=rxw_ed05:c004413d --ptr c016018c=rxw_ed07:c0044145
image: callerid.elf
	python3 ../../tools/arm_patch.py $(BASE_FW) callerid.elf $(OUT) --ptr c011a058=dmr_dsp_handler:c00c2cc9 $(UI_PATCHES) $(MENU_PATCHES) $(SD_PATCHES) $(VER_PATCHES) $(TRIM_PATCHES) $(BEEP_PATCHES) $(DUAL_PATCHES) $(MMDVM_PATCHES) $(LOGO_PATCH)

clean:
	rm -f callerid.o ui.o menu.o sdlook.o version.o trim.o walk.o logo.o callerid.elf debugcat.o debugcat.elf
.PHONY: image clean

# ---- debug CAT commands (ZV ZR ZW ZS ZT ZK ZE), installed on top of the caller-ID image
# relocated CAT table: dispatchers D1 (0xc002a6cc) / D2 (0xc002a798) load its address from the old table's first
# word (adr -> ldr literal, same offset) and compare against CAT_N (70 = 0x46); see re/cat_dispatch_notes.md
DBG_OUT ?= ../../build/fw_debugcat.bin
debugcat.elf: debugcat.c cat_stock.h debugcat.ld callerid.elf
	$(CC) $(CFLAGS) -c debugcat.c -o debugcat.o
	$(CC) -mcpu=arm926ej-s -mthumb -nostdlib -T debugcat.ld -Wl,--no-warn-rwx-segments -Wl,--just-symbols=callerid.elf -o $@ debugcat.o -lgcc

debugimage: image debugcat.elf
	python3 ../../tools/arm_patch.py $(OUT) debugcat.elf $(DBG_OUT) \
	    --half c002a71a=2d46:2d35 --half c002a720=4842:a042 \
	    --half c002a7d6=2c46:2c35 --half c002a7dc=4813:a013 \
	    --word c002a82c=cat_table:c00650d9
.PHONY: debugimage


# ---- TH-D75 V1.03: caller-ID pop-up only (callerid.c without UI_LINES), on top of the gmread reader image.
# Handler-table entry 0xC0140394 (DSP-message handler 0xC00D37E1) -> dmr_dsp_handler. See re/d75_arm_notes.md.
D75_BASE ?= ../../build/d75_fw_gmread.bin
D75_OUT  ?= ../../build/d75_fw_cid.bin
D75_STOCK ?= ../../re/archive_fw/d75_v103/seg/FIRMWARE_0x00200000.bin
# Menu items 221..226 = 993 DMR ID, 994 NXDN ID, 995 Pager RIC, 996 Digital TX Trim, 997 DMR Hotspot, 998 KISS in
# APRS mode (menu.c, trim.c, aprskiss.c):
#  item table 0xC014C1A8 relocated (6 literals, 2 adr -> ldr through the old table's first word), count bounds
#  221 -> 227, System subgroup 3 -> 9 items; text-editor map via a literal; text-editor slots 51..53 filled in place;
#  label getter, item -> list-editor lookup and option-text getter hooked; list-editor table relocated (5 literals,
#  1 adr); editor key call retargeted. Sites and old values checked against the stock image, see re/d75_arm_notes.md.
D75_MENU = $(foreach a,c0043d7c c0069704 c00741d4 c00976d4 c014ba4c c014bf9c,--word $(a)=menu_items:c014c1a8) \
	--half c014c160=4911:a111 --half c014c188=4807:a007 --word c014c1a8=menu_items:00050039 \
	--half c014c176=2de3:2ddd --half c014bda8=2de3:2ddd --half c014bdae=22e2:22dc --half c017d7e8=0009:0003 \
	--half c0068adc=4b06:a306 --word c0068af8=str_map:000100a8 \
	--half c006ac04=7f08:7f00 --ptr c006ac08=dmrid_get:00000000 --ptr c006ac0c=dmrid_set:00000000 \
	--word c006ac10=dig_cs1:00000000 --word c006ac14=dig_cs2:00000000 \
	--half c006ac18=7f05:7f00 --ptr c006ac1c=nxdnid_get:00000000 --ptr c006ac20=nxdnid_set:00000000 \
	--word c006ac24=dig_cs1:00000000 --word c006ac28=dig_cs2:00000000 \
	--half c006ac2c=7f07:7f00 --ptr c006ac30=ric_get:00000000 --ptr c006ac34=ric_set:00000000 \
	--word c006ac38=dig_cs1:00000000 --word c006ac3c=dig_cs2:00000000 \
	--half c0000238=4b00:b538 --half c000023a=4718:0004 --ptr c000023c=t0_label:f010000d \
	--bl c006911a=ed_key:c0069b7c \
	--half c0042c9c=4b00:b430 --half c0042c9e=4718:0001 --ptr c0042ca0=le_lookup:00102200 \
	--half c000409c=4b00:b538 --half c000409e=4718:0004 --ptr c00040a0=t1_text:f00c000d \
	$(foreach a,c0042f4c c00431f0 c00435c4 c00437b8 c0043c6c,--word $(a)=le_desc:c0043d84) \
	--half c0043d18=481a:a01a --word c0043d84=le_desc:5f000700 \
	--ptr c01719a4=vg_sys_name:c0139b01 --bl c01456c2=vg_list_stub:c0145f48 --bl c0145d7e=vg_ed_id:c0068c14
# (last line) voice guidance: Configuration > System name announcer, entry [9][9] of the table at 0xC0171740, -> vg_sys_name
#  (menu.c), which names 993..997 and passes Language / Version / Reset to the stock one; list-editor option announcer,
#  the "id > 144: return" BL at 0xC01456C2 -> vg_list_stub (trim.c), which speaks 996 / 997's highlighted option.
#  Text-entry announcer: its editor-id call at 0xC0145D7E -> vg_ed_id (menu.c), which reads the digits in 993..995.
# Main-screen lines (ui.c): the D74's UI_PATCHES at the D75's tables (same shapes, descriptors identical):
#  INACTIVE layout 1 A / B 0xC016CD30 / 50, ACTIVE A L4, A L5, B L4, B L5 idx 4 0xC016C51C / 544 / 6FC / 724,
#  redraw entries 0xC0032A30 + 12k (k 0..8 dual, 9..12 single-band panes)
D75_UI = --word c016cd30=strip_a:00000000 --word c016cd50=strip_b:00000000 \
	--word c016c51c=dv_call_a4:00000000 --word c016c544=dv_call_a5:00000000 \
	--word c016c6fc=dv_call_b4:00000000 --word c016c724=dv_call_b5:00000000 \
	--ptr c0032a9c=single_strip:c0032c33 --ptr c0032aa8=single_strip:c0032c6d \
	--ptr c0032ab4=single_strip:c0032c8f --ptr c0032ac0=single_strip:c0032cb1 \
	$(foreach a,c0032a30 c0032a3c c0032a48 c0032a54 c0032a60 c0032a6c c0032a78 c0032a84 c0032a90,--ptr $(a)=dual_inactive:c005be69)
# KISS in APRS mode (aprskiss.c): receive and mode, host input, TX
D75_KISS = --bl c0049e4e=kiss_rx:c008bef8 --bl c008bf00=kiss_mode:c003dcd0 --bl c003e254=kiss_modeset:c008b528 \
	--bl c018da7a=kiss_accept:c008af90 --bl c018da86=kiss_cmd:c008afa4 \
	--bl c008b446=kiss_try:c008aff0 --bl c003e902=kiss_tick:c0087de4 --bl c003e99e=kiss_tick:c0087de4 \
	--bl c0087dee=kiss_busy:c003dd8a --bl c008b114=kiss_q_mode:c003dcd0 \
	--bl c003e83a=kiss_txend:c0087efc --bl c003e866=kiss_txend:c0087efc --bl c003e820=kiss_nack:c0087b5a \
	$(foreach a,c008bfa0 c008bfce c008b0a4 c008b0e8,--bl $(a)=kiss_tx_mode:c003dcd0)
d75:
	$(CC) $(CFLAGS) -DD75 -DUI_LINES -c callerid.c -o callerid_d75.o
	$(CC) $(CFLAGS) -DD75 -c ui.c -o ui_d75.o
	$(CC) $(CFLAGS) -DD75 -c sdlook.c -o sdlook_d75.o
	$(CC) $(CFLAGS) -DD75 '-DMENU_SRC="$(D75_STOCK)"' -c menu.c -o menu_d75.o
	$(CC) $(CFLAGS) -DD75 '-DMENU_SRC="$(D75_STOCK)"' -c trim.c -o trim_d75.o
	$(CC) $(CFLAGS) -DD75 -c walk.c -o walk_d75.o
	$(CC) $(CFLAGS) -DD75 -c aprskiss.c -o aprskiss_d75.o
	$(CC) -mcpu=arm926ej-s -mthumb -nostdlib -T link_d75.ld -Wl,--no-warn-rwx-segments -o callerid_d75.elf callerid_d75.o ui_d75.o sdlook_d75.o menu_d75.o trim_d75.o walk_d75.o aprskiss_d75.o -lgcc
	python3 ../../tools/arm_patch.py $(D75_BASE) callerid_d75.elf $(D75_OUT) --ptr c0140394=dmr_dsp_handler:c00d37e1 \
	    --bl c00d6540=tx_freq:c006dda4 $(D75_MENU) \
	    --ptr c0140480=beep_on:c00d3839 --ptr c0140484=beep_off:c00d384b $(D75_UI) \
	    --bl c0192884=fs_hook:c008d8cc $(D75_KISS)
.PHONY: d75
