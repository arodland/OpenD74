#!/usr/bin/env python3
"""Run the KISS-in-APRS-mode hooks (dmr/arm/aprskiss.c) of a built D75 image in an ARM emulator. No radio.

  d75_kiss_emu.py [build/d75_fw_cid.bin]        needs: pip install unicorn, arm-none-eabi-nm, dmr/arm/callerid_d75.elf

The received-packet event goes through the stock handler at 0xC0049E4C, set-mode through 0xC003E1EA. Stubbed: settings
access, serial output, port-owner message, the APRS parser after the AX.25 -> text step, and display calls.
"""
import subprocess
import sys
from unicorn import Uc, UcError, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_R3, UC_ARM_REG_SP)

img = open(sys.argv[1] if len(sys.argv) > 1 else 'build/d75_fw_cid.bin', 'rb').read()
syms = {p[2]: int(p[0], 16) for p in (l.split() for l in subprocess.run(
    ['arm-none-eabi-nm', 'dmr/arm/callerid_d75.elf'], capture_output=True, text=True, check=True).stdout.splitlines())
    if len(p) == 3}
MODE, STOP, MSG, CTX, BUF = 0xC23E59A4, 0xC3000000, 0xC3001000, 0xC3002000, 0xC23A33AC
RELEASE = [(2, 0, 2), (2, 0, 0)]       # what the stock port arbiter sends: owner kind 2 off, then off on port 0
R = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)


class Radio:
    def __init__(self):
        self.u = u = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        u.mem_map(0xC0000000, 0x400000); u.mem_write(0xC0000000, img)
        u.mem_map(0xC2000000, 0x1100000)
        u.mem_write(0xC23E596C, bytes([0, 0, 0, 0] * 3 + [3, 3]))       # port arbiter: nothing claimed, menu 983 = USB
        self.cfg = {}; self.serial = []; self.owner = []; self.text = []
        ret = lambda *a: 0
        self.stub = {0xC0011610: self.rd, 0xC00116C6: self.wr, 0xC004A6F4: self.out, 0xC004A6A8: self.own,
                     0xC003E724: ret, 0xC008B53A: self.aprs}
        # display, state and TNC-parameter calls of set-mode
        for a in (0xC008AF0C, 0xC008B088, 0xC003E9DC, 0xC0024896, 0xC003E26E, 0xC003E2A8, 0xC003E2E6, 0xC00282F4,
                  0xC003EDCC, 0xC003EE34, 0xC003EE60, 0xC0089736, 0xC008B528):
            self.stub[a] = ret
        u.hook_add(UC_HOOK_CODE, self.step)

    def step(self, u, pc, size, _):
        if pc in self.stub:
            u.reg_write(UC_ARM_REG_R0, self.stub[pc](*(u.reg_read(r) for r in R)) or 0)
            u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))

    def rd(self, a, n, dst, _): self.u.mem_write(dst, bytes(self.cfg.get(a + i, 0xFF) for i in range(n)))
    def wr(self, a, n, src, _): self.cfg.update({a + i: b for i, b in enumerate(self.u.mem_read(src, n))})
    def own(self, src, kind, on, port): self.owner.append((kind, on, port))
    def aprs(self, p, *_): self.text.append(bytes(self.u.mem_read(BUF + 0x10D8, 0x200)).split(b'\0')[0])

    def out(self, d, *_):
        h = self.u.mem_read(d, 11); p = int.from_bytes(h[:4], 'little')
        self.serial.append((h[8], bytes(self.u.mem_read(p, int.from_bytes(h[4:6], 'little')))))

    def call(self, fn, *args):
        for r, v in zip(R, args): self.u.reg_write(r, v)
        self.u.reg_write(UC_ARM_REG_SP, 0xC30F0000); self.u.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.u.emu_start(fn | 1, STOP, count=2000000)
        assert self.u.reg_read(UC_ARM_REG_PC) == STOP, 'did not return'
        return self.u.reg_read(UC_ARM_REG_R0)

    def rx(self, frame):
        self.serial, self.text = [], []
        self.u.mem_write(MSG, (MSG + 16).to_bytes(4, 'little'))
        self.u.mem_write(MSG + 16, bytes(14) + len(frame).to_bytes(2, 'little') + frame)
        self.call(0xC0049E4C, MSG, CTX)
        return self.serial, self.text

    def setmode(self, m): self.owner = []; self.call(0xC003E1EA, m, 0); return self.owner
    def setting(self, v): self.owner = []; self.call(syms['kiss_aprs_set'], v); return self.owner


def addr(c, ssid, last=0): return bytes(ord(x) << 1 for x in c.ljust(6)) + bytes([0x60 | ssid << 1 | last])


def kiss(f): return b'\xc0\x00' + f.replace(b'\xdb', b'\xdb\xdd').replace(b'\xc0', b'\xdb\xdc') + b'\xc0'


HDR = addr('APRS', 0) + addr('N0CALL', 7) + addr('WIDE1', 1, 1) + b'\x03\xf0'
FRAMES = [HDR + b'!4903.50N/07201.75W-Test', HDR + b'>\xc0\xdb\xdb\xdc end', HDR + b'>' + bytes(range(32, 127)) * 2]


def main():
    r = Radio()
    assert r.call(syms['kiss_aprs']) == 0                               # erased settings: off
    assert r.setmode(1) == []                                           # APRS on, setting off: port untouched
    base = []
    for f in FRAMES:
        s, t = r.rx(f); assert s == [] and len(t) == 1; base.append(t)  # stock behaviour
    assert base[0][0].startswith(b'N0CALL-7>APRS,WIDE1-1:!4903.50N'), base[0]
    assert r.setting(1) == [(2, 1, 0)]                                  # claims the port for KISS
    for f, b in zip(FRAMES, base):
        s, t = r.rx(f); assert s == [(3, kiss(f))], s; assert t == b    # KISS frame, and the same APRS text
    assert r.setmode(2) == []                                           # stock KISS: claim carries over
    s, t = r.rx(FRAMES[1]); assert s == [(3, kiss(FRAMES[1]))] and t == []     # once only, no APRS parse
    assert r.setmode(1) == RELEASE + [(2, 1, 0)], r.owner              # stock releases, we claim again
    assert r.setting(0) == RELEASE
    assert r.rx(FRAMES[0])[0] == []
    r.setting(1)
    assert r.setmode(0) == RELEASE                                  # TNC off releases the port
    assert r.rx(FRAMES[0]) == ([], [])
    b = Radio(); b.cfg = dict(r.cfg); assert b.setmode(1) == [(2, 1, 0)]      # boot with the setting stored
    c = dict(r.cfg); r.call(syms['nxdnid_set'], MSG)                    # other users of the word keep the bit
    r.call(syms['p25_nac_heard'], 0x123); assert r.call(syms['kiss_aprs']) == 1 and r.call(syms['p25_tx_nac']) == 0x123
    assert c != r.cfg
    print('PASS')


if __name__ == '__main__':
    main()
