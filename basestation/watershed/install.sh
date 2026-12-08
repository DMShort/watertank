#!/bin/bash
# Watershed base station installer - run on the Pi with:  sudo bash install.sh
#  - installs the service to /opt/watershed (starts on boot, restarts if it stops)
#  - keeps data in /var/lib/watershed (history database + config.json)
#  - shows the dashboard full-screen on the Pi's desktop at login (kiosk)
#  - adds a "Watershed" icon to the desktop
# Safe to run again to update.
set -e
[ "$(id -u)" = 0 ] || { echo "Run with sudo:  sudo bash install.sh"; exit 1; }
USER_NAME="${SUDO_USER:-$(logname 2>/dev/null || echo pi)}"
USER_HOME=$(getent passwd "$USER_NAME" | cut -d: -f6)
SRC="$(cd "$(dirname "$0")" && pwd)"
TZ_WANTED="${WATERSHED_TZ:-Australia/Perth}"
echo "== Watershed base station install for user $USER_NAME =="

# anything else using the HAT's serial port (e.g. the test sender) must stop
pkill -f e22_tx.py 2>/dev/null || true

install -d -m 755 /opt/watershed
install -m 644 "$SRC/watershed_base.py" "$SRC/dashboard.html" /opt/watershed/
install -d -m 755 -o "$USER_NAME" -g "$USER_NAME" /var/lib/watershed
echo "installed program to /opt/watershed, data in /var/lib/watershed"

python3 -c "import serial, gpiozero" 2>/dev/null || {
  echo "installing python3-serial and python3-gpiozero..."
  apt-get install -y python3-serial python3-gpiozero
}

cat > /etc/systemd/system/watershed.service <<EOF
[Unit]
Description=Watershed water tank base station
After=network-online.target
Wants=network-online.target

[Service]
User=$USER_NAME
Group=$USER_NAME
SupplementaryGroups=dialout gpio
Environment=WATERSHED_DATA=/var/lib/watershed
Environment=PYTHONUNBUFFERED=1
ExecStart=/usr/bin/python3 /opt/watershed/watershed_base.py
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
EOF
systemctl daemon-reload
systemctl enable watershed.service >/dev/null
systemctl restart watershed.service
echo "service installed and started (systemctl status watershed)"

# time zone, so the dashboard's times are local
if [ -n "$TZ_WANTED" ] && [ "$(timedatectl show -p Timezone --value 2>/dev/null)" != "$TZ_WANTED" ]; then
  timedatectl set-timezone "$TZ_WANTED" && echo "time zone set to $TZ_WANTED"
fi

# ---- the Pi's own screen: full-screen dashboard at login ----
BROWSER=$(command -v chromium || command -v chromium-browser || true)
if [ -n "$BROWSER" ] && [ -d /usr/share/xsessions -o -d /usr/share/wayland-sessions ]; then
  URL="http://localhost:8080/?kiosk=1"
  LAUNCH="sh -c 'sleep 12; exec $BROWSER --kiosk --noerrdialogs --disable-infobars --no-first-run --password-store=basic --check-for-update-interval=31536000 \"$URL\"'"
  AUTO="$USER_HOME/.config/autostart"
  install -d -o "$USER_NAME" -g "$USER_NAME" "$USER_HOME/.config" "$AUTO"
  cat > "$AUTO/watershed-kiosk.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Watershed dashboard (full screen)
Exec=$LAUNCH
X-GNOME-Autostart-enabled=true
EOF
  chown "$USER_NAME:$USER_NAME" "$AUTO/watershed-kiosk.desktop"
  # labwc (Raspberry Pi OS desktop) without the XDG autostart hook: add it there
  if [ -f /etc/xdg/labwc/autostart ] && ! grep -q "xdg-autostart" /etc/xdg/labwc/autostart; then
    LW="$USER_HOME/.config/labwc"
    install -d -o "$USER_NAME" -g "$USER_NAME" "$LW"
    touch "$LW/autostart"
    grep -q "watershed" "$LW/autostart" || echo "$LAUNCH &  # watershed" >> "$LW/autostart"
    chown "$USER_NAME:$USER_NAME" "$LW/autostart"
  fi
  # desktop icon to bring it back if it's closed
  if [ -d "$USER_HOME/Desktop" ]; then
    cat > "$USER_HOME/Desktop/watershed.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Watershed
Comment=Water tank dashboard
Exec=$BROWSER --app=$URL
Icon=dialog-information
Terminal=false
EOF
    chown "$USER_NAME:$USER_NAME" "$USER_HOME/Desktop/watershed.desktop"
    chmod +x "$USER_HOME/Desktop/watershed.desktop"
  fi
  # log in to the desktop automatically and never blank the screen
  if command -v raspi-config >/dev/null; then
    raspi-config nonint do_boot_behaviour B4 >/dev/null 2>&1 && echo "desktop auto-login on"
    raspi-config nonint do_blanking 1 >/dev/null 2>&1 && echo "screen blanking off"
  fi
  echo "full-screen dashboard set up for the Pi's desktop (starts at next login/reboot)"
  # start it now too if a desktop session is running
  if pgrep -u "$USER_NAME" -x labwc >/dev/null || pgrep -u "$USER_NAME" -f wayfire >/dev/null || pgrep -u "$USER_NAME" -x lxsession >/dev/null; then
    RUNTIME="/run/user/$(id -u "$USER_NAME")"
    WD=$(ls "$RUNTIME" 2>/dev/null | grep -m1 '^wayland-[0-9]$' || true)
    sudo -u "$USER_NAME" XDG_RUNTIME_DIR="$RUNTIME" WAYLAND_DISPLAY="$WD" DISPLAY=:0 \
      nohup sh -c "sleep 3; exec $BROWSER --kiosk --noerrdialogs --disable-infobars --no-first-run --password-store=basic '$URL'" >/dev/null 2>&1 &
    echo "opened the dashboard on the Pi's screen"
  fi
else
  echo "no desktop/Chromium found - skipping the on-screen dashboard (the web dashboard still works)"
fi

sleep 2
systemctl --no-pager --lines=8 status watershed.service || true
IP=$(hostname -I | awk '{print $1}')
echo
echo "== done =="
echo "Dashboard:  http://$IP:8080   or   http://$(hostname).local:8080"
echo "To leave full screen on the Pi: press Alt+F4 (the Watershed desktop icon reopens it)."
