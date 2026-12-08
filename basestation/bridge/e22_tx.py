#!/usr/bin/env python3
"""
Watershed - configure the Waveshare SX1262 LoRa HAT (Ebyte E22-900T22S) and
send test messages, for finding out which radio settings it really uses.

  python3 e22_tx.py --show                    # just print the current settings
  python3 e22_tx.py --minutes 25              # set 916.125 MHz / 10 dBm, send "WSHEDnnnn" every second
  python3 e22_tx.py --listen --minutes 10     # don't send, just print anything received

The HAT's M0/M1 jumper caps must be removed so the Pi can switch it into
config mode (M0 = GPIO22, M1 = GPIO27). Settings written here are saved in
the module and survive power-off.
"""
import argparse, sys, time
from datetime import datetime
import serial
from gpiozero import OutputDevice

PORT, BAUD = "/dev/serial0", 9600
M0, M1 = OutputDevice(22), OutputDevice(27)
AIR = {"0.3k": 0, "1.2k": 1, "2.4k": 2, "4.8k": 3, "9.6k": 4, "19.2k": 5, "38.4k": 6, "62.5k": 7}
POWER = {22: 0b00, 17: 0b01, 13: 0b10, 10: 0b11}


def log(msg):
    print(f"{datetime.now():%H:%M:%S.%f}"[:-3] + "  " + msg, flush=True)


def mode(m0, m1):
    (M0.on() if m0 else M0.off())
    (M1.on() if m1 else M1.off())
    time.sleep(0.5)


def read_regs(s):
    s.reset_input_buffer()
    s.write(bytes([0xC1, 0x00, 0x07]))
    s.flush()
    time.sleep(0.3)
    r = s.read(64)
    if len(r) >= 10 and r[0] == 0xC1:
        return r[3:10]
    raise SystemExit(f"no config reply ({r.hex(' ') if r else 'nothing'}) - are the M0/M1 jumper caps removed?")


def describe(reg):
    _, _, _, r0, r1, ch, r3 = reg
    rate = [k for k, v in AIR.items() if v == r0 & 7][0]
    pw = [k for k, v in POWER.items() if v == r1 & 3][0]
    return (f"channel {ch} = {850.125 + ch:.3f} MHz, air rate {rate}, power {pw} dBm, "
            f"{'fixed-point' if r3 & 0x40 else 'transparent'} mode, regs {bytes(reg).hex(' ')}")


ap = argparse.ArgumentParser()
ap.add_argument("--channel", type=int, default=66, help="850.125 + channel MHz (66 = 916.125)")
ap.add_argument("--air", default="2.4k", choices=AIR)
ap.add_argument("--power", type=int, default=10, choices=POWER, help="dBm (10 is plenty on a bench)")
ap.add_argument("--minutes", type=float, default=25)
ap.add_argument("--interval", type=float, default=1.0)
ap.add_argument("--listen", action="store_true", help="receive only")
ap.add_argument("--show", action="store_true", help="print settings and exit")
a = ap.parse_args()

s = serial.Serial(PORT, BAUD, timeout=0.2)
mode(0, 1)  # config mode
reg = read_regs(s)
log("HAT now:  " + describe(reg))
if not a.show:
    r0 = (reg[3] & 0xF8) | AIR[a.air]
    r1 = (reg[4] & 0xFC) | POWER[a.power]
    r3 = reg[6] & ~0x40  # transparent
    new = [r0, r1, a.channel, r3]
    if new != list(reg[3:7]):
        s.reset_input_buffer()
        s.write(bytes([0xC0, 0x03, 0x04] + new))
        s.flush()
        time.sleep(0.4)
        s.read(64)
        reg = read_regs(s)
        log("HAT set:  " + describe(reg))
mode(0, 0)  # normal mode
s.reset_input_buffer()
if a.show:
    sys.exit()

log(("listening" if a.listen else f"sending every {a.interval:g} s") + f" for {a.minutes:g} min")
end = time.time() + a.minutes * 60
n, nxt = 0, time.time()
while time.time() < end:
    if not a.listen and time.time() >= nxt:
        msg = f"WSHED{n:04d}".encode()
        s.write(msg)
        s.flush()
        log(f"sent {msg.decode()}")
        n += 1
        nxt += a.interval
    data = s.read(256)
    if data:
        log(f"RECEIVED {len(data)} bytes: {data.hex(' ')}  {data!r}")
log("done")
