#!/usr/bin/env python3
"""Run the KISS-in-APRS-mode hooks (dmr/arm/aprskiss.c) of a built D75 image in an ARM emulator. No radio.

  d75_kiss_emu.py [build/d75_fw_cid.bin]        needs: pip install unicorn, arm-none-eabi-nm, dmr/arm/callerid_d75.elf

The received-packet event goes through the stock handler at 0xC0049E4C, set-mode through 0xC003E1EA. Stubbed: settings
access, serial output, port-owner message, the APRS parser after the AX.25 -> text step, and display calls.

Transmit is checked with a small model of the radio task (key-up ack or refusal, frames sent, end of transmission,
timers) and random mixes of host frames, beacons, messages and channel activity. Not modelled: the DSP, the real event
timing (a host frame crossing with "all sent"), and the stock screens that can refuse a key-up.
"""
import random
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


APTX, KS = 0xC23E56AC, 0xC23E50DC
BEACON, MESSAGE = 2, 3                  # pending flags in APTX, 0 = due


class TxRadio(Radio):
    """The UI task's TX code against a model of the radio task. One transmission = [source, frames]."""

    def __init__(self, rng, refuse=0.0):
        super().__init__()
        self.rng, self.refuse = rng, refuse
        self.tx = None; self.log = []; self.ev = []; self.timers = {}; self.beacons = 0; self.tailtx = 0
        ret = lambda *a: 0
        self.stub.update({a: ret for a in (
            0xC004AD42, 0xC0013CBC, 0xC0012A38, 0xC004A596, 0xC008846C, 0xC004B14C, 0xC008A010, 0xC004B1A0, 0xC00885D2,
            0xC0049070, 0xC00883CE, 0xC0028320, 0xC008A020, 0xC0088410, 0xC0025286, 0xC004B8C0, 0xC004B90C, 0xC004B97C,
            0xC004B940, 0xC00472FE, 0xC0087FD4, 0xC002B808, 0xC004CB14, 0xC002517C, 0xC00885EC, 0xC008952E)})
        del self.stub[0xC008AF0C]
        self.stub.update({0xC004AD64: lambda *a: 1, 0xC0087B66: lambda *a: 2, 0xC008861A: lambda *a: 0x6F,
                          0xC008A034: lambda *a: 0x5F, 0xC0025FDC: lambda *a: 0, 0xC00115A4: lambda *a: self.rng.randrange(256),
                          0xC002B68C: lambda *a: self.key('kiss'), 0xC00880D0: lambda *a: int(self.key('aprs') == 0),
                          0xC00251B8: self.append, 0xC004958C: self.arm('clear'), 0xC00495D4: self.arm('slot'),
                          0xC00495B0: self.arm('msg')})
        self.u.mem_write(APTX, bytes([0, 0] + [0x5F] * 12))
        self.call(0xC008AF0C); self.u.mem_write(KS, bytes([20, 128, 10, 1, 0, 0]))
        self.in_end = False

    def b(self, a): return self.u.mem_read(a, 1)[0]
    def arm(self, name): return lambda t, *a: self.timers.__setitem__(name, max(1, t))

    def key(self, src):
        assert not self.in_end, 'key-up inside the end handler'
        if self.tx: return 3
        if src == 'kiss' and self.rng.random() < self.refuse / 2: return 1     # refused at once
        self.tx = [src, []]
        if src == 'aprs': self.tx[1].append('aprs')
        self.state = 'req'
        return 0

    def append(self, band, n, p, _):
        assert self.tx, 'frame without a transmission'
        assert self.tx[0] == 'kiss', 'KISS frame on an APRS transmission'
        assert self.state in ('req', 'air'), 'frame after the DSP had finished'
        self.tx[1].append(bytes(self.u.mem_read(p, n)))

    def event(self, fn, *b):
        self.u.mem_write(MSG, (MSG + 16).to_bytes(4, 'little')); self.u.mem_write(MSG + 16 + 12, bytes(b))
        self.call(fn, MSG, CTX)

    def host(self, frame):
        k = kiss(frame); self.u.mem_write(MSG, (MSG + 16).to_bytes(4, 'little'))
        self.u.mem_write(MSG + 16 + 12, len(k).to_bytes(2, 'little') + bytes([0, 2]) + k)
        self.call(0xC018DA2E, MSG, CTX)

    def ack(self, nack):
        self.u.mem_write(MSG, bytes([0, nack, 0, 5])); self.in_end = bool(nack); self.call(0xC003E7F4, MSG); self.in_end = False

    def step_radio(self):
        """One step of the transmission: ack, on air, sent, released."""
        r = self.rng
        if self.state == 'req':
            if self.tx[0] == 'kiss' and r.random() < self.refuse / 2:
                self.refused = self.tx; self.tx = None; self.lost += self.refused[1]; self.ack(1); return
            self.state = 'air'; self.ack(0); self.event(0xC008BFC8, 0, 1)
        elif self.state == 'air':
            if r.random() < .5: self.event(0xC008BF9A, 0, 0); return            # append acknowledged, more may come
            self.state = 'sent'; self.late = r.random() < .3                    # "finished" before or after the end
            if not self.late: self.event(0xC008BFC8, 0, 0)
            else: self.event(0xC003E7BE, 0, 0); self.state = 'rel'
        elif self.state == 'sent':
            self.event(0xC003E7BE, 0, 0); self.state = 'rel'
        else:
            self.log.append(self.tx); self.tx = None
            self.in_end = True; self.call(r.choice((0xC003E82A, 0xC003E840)), CTX); self.in_end = False
            if self.late: self.event(0xC008BFC8, 0, 0)

    def step_timers(self):
        for t in list(self.timers):
            self.timers[t] -= 10
            if self.timers[t] <= 0:
                del self.timers[t]
                if t != 'msg': self.call({'clear': 0xC003E8F4, 'slot': 0xC003E994}[t], CTX)
                else: self.u.mem_write(APTX + 3, b'\0'); self.call(0xC0087DE4, CTX)

    def carrier(self, on): self.u.mem_write(0xC23E59A5, bytes([on, on])); self.call(0xC003DD98)


def tx_run(seed, refuse):
    rng = random.Random(seed); r = TxRadio(rng, refuse); r.lost = []
    r.setmode(1); r.setting(1)
    want, beacons = [], 0
    for i in range(600):
        x = rng.random()
        if i < 300:
            if x < .12:
                f = HDR + b'>%d ' % len(want) + bytes(rng.choice(b'\xc0\xdb\xdc\xddxyz') for _ in range(rng.randrange(40)))
                want.append(f); r.host(f)
            elif x < .16 and r.b(APTX + 2) == 0x5F and r.b(APTX + 1) == 0: beacons += 1; r.call(0xC0087BFC, CTX)    # beacon due
            elif x < .20: r.carrier(1)
            elif x < .28: r.carrier(0)
            elif x < .29: r.host(b'')                                           # empty frame: must be ignored
            elif x < .30: r.event(0xC018DA2E, 3, 0, 0, 2, 0xC0, 0xFF, 0xC0)                     # KISS exit: likewise
        elif i == 300: r.carrier(0)
        if r.tx and rng.random() < .6: r.step_radio()
        r.step_timers()
        assert r.b(MODE) == 1
    sent = [f for t in r.log if t[0] == 'kiss' for f in t[1]]
    assert not r.tx and all(t[1] for t in r.log), 'seed %d: stuck or empty transmission' % seed
    assert sorted(sent + r.lost) == sorted(want), 'seed %d: %d of %d frames' % (seed, len(sent), len(want))
    assert sent == [f for f in want if f in sent], 'seed %d: order' % seed
    done = sum(t[0] == 'aprs' for t in r.log)
    assert done == beacons, 'seed %d: %d of %d beacons' % (seed, done, beacons)
    return len(sent), done, sum(len(t[1]) > 1 for t in r.log)


def tx_message_kept():
    """A message waiting to retry must survive a KISS transmission."""
    r = TxRadio(random.Random(1)); r.lost = []; r.setmode(1); r.setting(1)
    r.u.mem_write(APTX + 1, bytes([MESSAGE]))
    seen = []; r.stub[0xC008A020] = lambda *a: seen.append(1) or 0      # the "message sent, next one" step
    r.host(FRAMES[0])
    for _ in range(40):
        if r.tx: assert r.b(APTX + 1) == 0; r.step_radio()              # hidden from stock code meanwhile
        elif r.log: break
        r.step_timers()
    assert r.log == [['kiss', [FRAMES[0]]]], r.log
    assert r.b(APTX + 1) == MESSAGE and not seen


def tx_stock_kiss():
    """Mode 2 still sends."""
    r = TxRadio(random.Random(2)); r.lost = []; r.setmode(2); r.u.mem_write(KS, bytes([20, 255, 10, 1, 0, 0]))
    r.host(FRAMES[1]); r.host(FRAMES[0])
    for _ in range(200):
        if r.tx: r.step_radio()
        r.step_timers()
    assert [f for t in r.log for f in t[1]] == [FRAMES[1], FRAMES[0]], r.log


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
    print('receive: PASS')
    tx_message_kept(); tx_stock_kiss()
    for refuse in (0, .3):
        n = [tx_run(s, refuse) for s in range(60)]
        print('transmit, refusals %d%%: %d frames, %d beacons, %d shared key-ups: PASS'
              % (refuse * 100, *(sum(c) for c in zip(*n))))


if __name__ == '__main__':
    main()
