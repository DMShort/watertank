#!/bin/bash
# Watershed base station - read-only health check for the Pi + LoRa HAT.
# Changes nothing permanently: it only reads settings, and briefly puts the
# HAT in config mode (via GPIO) to read its registers, then back to normal.
exec 2>&1
section() { echo; echo "===== $1 ====="; }

section "Pi"
cat /proc/device-tree/model 2>/dev/null; echo
. /etc/os-release 2>/dev/null && echo "$PRETTY_NAME"
uname -r
echo "user: $(whoami)  groups: $(id -Gn)"
uptime

section "Serial port setup"
ls -l /dev/serial* /dev/ttyS0 /dev/ttyAMA0 2>/dev/null
for f in /boot/firmware/cmdline.txt /boot/cmdline.txt; do [ -f "$f" ] && { echo "$f:"; cat "$f"; }; done
for f in /boot/firmware/config.txt /boot/config.txt; do [ -f "$f" ] && { echo "$f (uart/serial lines):"; grep -nE "uart|serial|dtoverlay" "$f"; }; done
systemctl is-active serial-getty@ttyS0.service serial-getty@serial0.service 2>/dev/null | paste -sd' '

section "Software"
python3 --version
for m in serial RPi.GPIO gpiozero lgpio; do python3 -c "import $m" 2>/dev/null && echo "python: $m OK" || echo "python: $m MISSING"; done
command -v pinctrl >/dev/null && echo "pinctrl present" || echo "pinctrl missing"
command -v docker >/dev/null && { docker ps --format '{{.Names}}  {{.Status}}' 2>&1 || sudo -n docker ps --format '{{.Names}}  {{.Status}}' 2>&1; } || echo "docker not installed"
ls -d ~/WaterTank* ~/watertank* ~/basestation 2>/dev/null

section "LoRa HAT (E22) registers"
PORT=$(readlink -f /dev/serial0 2>/dev/null || echo /dev/ttyS0)
echo "port: $PORT"
python3 - "$PORT" <<'PY'
import sys, time
port = sys.argv[1]
try:
    import serial
except ImportError:
    print("pyserial missing - install with: sudo apt install python3-serial"); sys.exit()

# Waveshare SX1262 HAT: M0 = GPIO22, M1 = GPIO27 (only works with the
# M0/M1 jumper caps REMOVED; with caps fitted the pins are tied to GND)
M0, M1 = 22, 27
gp = None
try:
    from gpiozero import OutputDevice
    m0, m1 = OutputDevice(M0), OutputDevice(M1)
    def setmode(a, b):
        (m0.on() if a else m0.off()); (m1.on() if b else m1.off())
    gp = "gpiozero"
except Exception as e:
    import subprocess, shutil
    if shutil.which("pinctrl"):
        def setmode(a, b):
            subprocess.run(["pinctrl", "set", str(M0), "op", "dh" if a else "dl"])
            subprocess.run(["pinctrl", "set", str(M1), "op", "dh" if b else "dl"])
        gp = "pinctrl"
    else:
        print("no GPIO library:", e)
        def setmode(a, b): pass
print("gpio via:", gp)

try:
    s = serial.Serial(port, 9600, timeout=1)
except Exception as e:
    print("can't open", port, ":", e); sys.exit()

setmode(0, 1)          # config mode: M0=0, M1=1
time.sleep(0.6)
s.reset_input_buffer()
s.write(bytes([0xC1, 0x00, 0x09])); s.flush(); time.sleep(0.4)
r = s.read(64)
setmode(0, 0)          # back to normal mode
time.sleep(0.3)
s.close()
print("reply:", r.hex(" ") if r else "(nothing)")
if len(r) >= 9 and r[0] == 0xC1:
    d = r[3:]
    names = ["ADDH", "ADDL", "NETID", "REG0", "REG1", "REG2 (channel)", "REG3", "CRYPT_H", "CRYPT_L"]
    for n, b in zip(names, d):
        print(f"  {n:15} 0x{b:02X}  {b:08b}")
    ch = d[5]
    rates = ["0.3k", "1.2k", "2.4k", "4.8k", "9.6k", "19.2k", "38.4k", "62.5k"]
    bauds = [1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200]
    print(f"  => channel {ch} = {850.125 + ch:.3f} MHz (for 916.125 MHz we want channel 66)")
    print(f"  => air rate {rates[d[3] & 7]}, UART {bauds[d[3] >> 5]} baud")
    print(f"  => REG3: RSSI byte {'on' if d[6] & 0x80 else 'off'}, {'fixed-point' if d[6] & 0x40 else 'transparent'} mode")
elif r:
    print("  unexpected reply - module may not be in config mode")
else:
    print("  no reply: check the HAT's jumpers - M0/M1 caps removed, UART selector on the Pi position (B),")
    print("  and that the Pi's serial login console is off (raspi-config > Interface > Serial).")
PY
echo; echo "done $(date)"
