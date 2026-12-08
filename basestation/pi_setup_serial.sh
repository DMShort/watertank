#!/bin/bash
# Watershed base station - give the LoRa HAT the Pi's serial port.
#  - turns the UART on (enable_uart=1)
#  - moves Bluetooth off the good UART so the HAT gets it (disable-bt),
#    which makes /dev/serial0 the stable PL011 port on GPIO14/15
#  - stops the Linux login console using the serial port
# Backs up both boot files first, then reboots. Run with sudo.
set -e
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
BOOT=/boot/firmware
STAMP=$(date +%Y%m%d_%H%M%S)
cp $BOOT/cmdline.txt $BOOT/cmdline.txt.bak_$STAMP
cp $BOOT/config.txt  $BOOT/config.txt.bak_$STAMP
echo "backed up cmdline.txt and config.txt (.bak_$STAMP)"

# 1. no login console on the serial port
sed -i -E 's/console=(serial0|ttyAMA0|ttyS0),[0-9]+ ?//g' $BOOT/cmdline.txt
echo "cmdline.txt now: $(cat $BOOT/cmdline.txt)"

# 2. UART on, Bluetooth off the PL011
add_line() { grep -qxF "$1" $BOOT/config.txt || { printf '\n# Watershed LoRa HAT\n%s\n' "$1" >> $BOOT/config.txt; echo "added: $1"; }; }
add_line "enable_uart=1"
add_line "dtoverlay=disable-bt"

# 3. stop services that would grab the port
for s in serial-getty@ttyAMA0.service serial-getty@ttyS0.service serial-getty@serial0.service hciuart.service; do
  systemctl disable --now "$s" >/dev/null 2>&1 || true
done
echo "serial login console and Bluetooth UART service disabled"

echo "rebooting in 3 s - wait about a minute, then run the check again"
sleep 3
systemctl reboot
