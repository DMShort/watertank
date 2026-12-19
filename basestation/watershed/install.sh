#!/bin/bash
# Watershed base station installer - run on the Pi with:  sudo bash install.sh
#  - installs the service to /opt/watershed (starts on boot, restarts if it stops)
#  - keeps data in /var/lib/watershed (history database + config.json)
#  - adds a "Watershed" app to the Pi's desktop and menu (opens in its own window)
#  - opens it full screen on the Pi's screen at login (always-on display)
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
if [ "$SRC" != /opt/watershed ]; then
  rm -f /opt/watershed/VERSION              # a copy from the repo has none ("dev")
  # a running program can't be overwritten ("Text file busy"): stop the Tank
  # Tool and unlink the old binary first (the service is restarted below)
  systemctl stop watershed-tool.service 2>/dev/null || true
  rm -f /opt/watershed/tool/WatershedTankTool
  cp -a "$SRC"/. /opt/watershed/
  rm -rf /opt/watershed/__pycache__
fi
chmod 755 /opt/watershed/watershed-app /opt/watershed/watershed_update.py /opt/watershed/cloud_link.sh
VERSION=$(cat /opt/watershed/VERSION 2>/dev/null || echo dev)
install -d -m 755 -o "$USER_NAME" -g "$USER_NAME" /var/lib/watershed
echo "installed Watershed $VERSION to /opt/watershed, data in /var/lib/watershed"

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
echo "$USER_NAME" > /var/lib/watershed/install_user

# auto-update from GitHub: 10 min after boot, then every 6 hours
cat > /etc/systemd/system/watershed-update.service <<EOF
[Unit]
Description=Watershed base station auto-update from GitHub
After=network-online.target
Wants=network-online.target

[Service]
Type=oneshot
Environment=WATERSHED_DATA=/var/lib/watershed
ExecStart=/usr/bin/python3 /opt/watershed/watershed_update.py
EOF
cat > /etc/systemd/system/watershed-update.timer <<EOF
[Unit]
Description=Check GitHub for Watershed base station updates

[Timer]
OnBootSec=10min
OnUnitActiveSec=6h
RandomizedDelaySec=20min
Persistent=true

[Install]
WantedBy=timers.target
EOF

# "Install now" on the dashboard drops a file; this starts the updater for it
cat > /etc/systemd/system/watershed-update.path <<EOF
[Unit]
Description=Watershed update requested from the dashboard

[Path]
PathExists=/var/lib/watershed/update-request
Unit=watershed-update.service

[Install]
WantedBy=multi-user.target
EOF

systemctl daemon-reload
systemctl enable watershed.service >/dev/null
systemctl restart watershed.service
systemctl enable --now watershed-update.timer >/dev/null 2>&1 || true
systemctl enable --now watershed-update.path >/dev/null 2>&1 || true
echo "service installed and started (systemctl status watershed)"
echo "auto-update on: checks GitHub every 6 hours (journalctl -u watershed-update)"

# ---- the Tank Tool (comes with each release's Pi package) ----
TOOL_OK=0
if [ -x /opt/watershed/tool/WatershedTankTool ]; then
  command -v esptool >/dev/null || command -v esptool.py >/dev/null || {
    echo "installing esptool (for putting firmware on the tank node)..."
    apt-get install -y esptool >/dev/null 2>&1 || { apt-get update -q >/dev/null && apt-get install -y esptool >/dev/null 2>&1; } || echo "!! couldn't install esptool - firmware installs from the Pi won't work"
  }
  cat > /etc/systemd/system/watershed-tool.service <<EOF
[Unit]
Description=Watershed Tank Tool (plug the tank node into the Pi's USB)
After=network-online.target

[Service]
User=$USER_NAME
Group=$USER_NAME
SupplementaryGroups=dialout
Environment=HOME=$USER_HOME
Environment=WATERSHED_NO_WINDOW=1
Environment=WATERSHED_NO_AUTOEXIT=1
WorkingDirectory=/opt/watershed/tool
ExecStart=/opt/watershed/tool/WatershedTankTool
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
EOF
  systemctl daemon-reload
  systemctl enable watershed-tool.service >/dev/null
  systemctl restart watershed-tool.service
  TOOL_OK=1
  echo "Tank Tool installed (http://localhost:47615 on the Pi)"
else
  echo "Tank Tool: comes with the next automatic update (release package)"
fi

# time zone, so the dashboard's times are local
if [ -n "$TZ_WANTED" ] && [ "$(timedatectl show -p Timezone --value 2>/dev/null)" != "$TZ_WANTED" ]; then
  timedatectl set-timezone "$TZ_WANTED" && echo "time zone set to $TZ_WANTED"
fi

# ---- the Pi's own desktop: Watershed app (menu + desktop icon), full screen at login ----
# Is there a desktop? (Raspberry Pi OS "Lite" has none)
HAS_DESKTOP=0
for p in labwc wayfire lxsession pcmanfm lightdm; do command -v "$p" >/dev/null 2>&1 && HAS_DESKTOP=1; done
[ -d /usr/share/xsessions ] || [ -d /usr/share/wayland-sessions ] || [ -d /etc/xdg/labwc ] && HAS_DESKTOP=1
if [ "$HAS_DESKTOP" = 0 ] && [ "${WATERSHED_INSTALL_DESKTOP:-0}" = 1 ]; then
  echo "installing the Raspberry Pi desktop (large download - this can take 20-40 minutes)..."
  apt-get update -q
  # trixie: rpd-* packages; bookworm and older: raspberrypi-ui-mods
  apt-get install -y rpd-wayland-core rpd-theme rpd-preferences || apt-get install -y raspberrypi-ui-mods || true
  NEED_REBOOT=1
  HAS_DESKTOP=1
fi
BROWSER=$(command -v chromium || command -v chromium-browser || true)
if [ "$HAS_DESKTOP" = 1 ] && [ -z "$BROWSER" ]; then
  echo "installing the Chromium browser (used for the Watershed window)..."
  apt-get install -y chromium 2>/dev/null || { apt-get update -q && apt-get install -y chromium; } || apt-get install -y chromium-browser || true
  BROWSER=$(command -v chromium || command -v chromium-browser || true)
fi
echo "desktop: $([ "$HAS_DESKTOP" = 1 ] && echo yes || echo no), browser: ${BROWSER:-none}"
if [ "$HAS_DESKTOP" = 1 ] && [ -n "$BROWSER" ]; then
  APP=/opt/watershed/watershed-app
  # app launcher: shows in the menu (Accessories) and on the desktop
  cat > /usr/share/applications/watershed.desktop <<EOF
[Desktop Entry]
Type=Application
Name=Watershed
GenericName=Water tank monitor
Comment=Water tank levels, history and base station settings
Exec=$APP
Icon=/opt/watershed/watershed.png
Terminal=false
Categories=Utility;
StartupWMClass=Watershed
Actions=fullscreen;

[Desktop Action fullscreen]
Name=Open full screen
Exec=$APP --fullscreen
EOF
  chmod 644 /usr/share/applications/watershed.desktop
  if [ "$TOOL_OK" = 1 ]; then
    cat > /usr/share/applications/watershed-tool.desktop <<EOF
[Desktop Entry]
Type=Application
Name=Watershed Tank Tool
Comment=Set up, test and update a tank sensor plugged into the Pi's USB
Exec=$APP --tool
Icon=/opt/watershed/watershed.png
Terminal=false
Categories=Utility;
StartupWMClass=WatershedTool
EOF
    chmod 644 /usr/share/applications/watershed-tool.desktop
  fi
  if [ -d "$USER_HOME/Desktop" ]; then
    install -m 755 -o "$USER_NAME" -g "$USER_NAME" /usr/share/applications/watershed.desktop "$USER_HOME/Desktop/watershed.desktop"
    if [ "$TOOL_OK" = 1 ]; then
      install -m 755 -o "$USER_NAME" -g "$USER_NAME" /usr/share/applications/watershed-tool.desktop "$USER_HOME/Desktop/watershed-tool.desktop"
      sudo -u "$USER_NAME" gio set "$USER_HOME/Desktop/watershed-tool.desktop" metadata::trusted true 2>/dev/null || true
    fi
    sudo -u "$USER_NAME" gio set "$USER_HOME/Desktop/watershed.desktop" metadata::trusted true 2>/dev/null || true
  fi
  # double-clicking the desktop icon opens it straight away (no "Execute?" question)
  LIBFM="$USER_HOME/.config/libfm/libfm.conf"
  install -d -o "$USER_NAME" -g "$USER_NAME" "$USER_HOME/.config" "$USER_HOME/.config/libfm"
  [ -f "$LIBFM" ] || printf '[config]\n' > "$LIBFM"
  if grep -q '^quick_exec=' "$LIBFM"; then sed -i 's/^quick_exec=.*/quick_exec=1/' "$LIBFM"
  elif grep -q '^\[config\]' "$LIBFM"; then sed -i '/^\[config\]/a quick_exec=1' "$LIBFM"
  else printf '\n[config]\nquick_exec=1\n' >> "$LIBFM"; fi
  chown "$USER_NAME:$USER_NAME" "$LIBFM"

  # full screen on the Pi's screen at login
  AUTO="$USER_HOME/.config/autostart"
  install -d -o "$USER_NAME" -g "$USER_NAME" "$AUTO"
  cat > "$AUTO/watershed-kiosk.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Watershed (full screen at login)
Exec=$APP --fullscreen
X-GNOME-Autostart-enabled=true
EOF
  chown "$USER_NAME:$USER_NAME" "$AUTO/watershed-kiosk.desktop"
  # labwc (Raspberry Pi OS desktop) without the XDG autostart hook: add it there
  if [ -f /etc/xdg/labwc/autostart ] && ! grep -q "xdg-autostart" /etc/xdg/labwc/autostart; then
    LW="$USER_HOME/.config/labwc"
    install -d -o "$USER_NAME" -g "$USER_NAME" "$LW"
    touch "$LW/autostart"
    sed -i '/# watershed$/d' "$LW/autostart"   # replace the line from older installs
    echo "$APP --fullscreen &  # watershed" >> "$LW/autostart"
    chown "$USER_NAME:$USER_NAME" "$LW/autostart"
  fi
  # log in to the desktop automatically and never blank the screen
  if command -v raspi-config >/dev/null; then
    raspi-config nonint do_boot_behaviour B4 >/dev/null 2>&1 && echo "desktop auto-login on"
    raspi-config nonint do_blanking 1 >/dev/null 2>&1 && echo "screen blanking off"
  fi
  echo "Watershed app added to the desktop and menu; opens full screen at login"
  # open it now too if a desktop session is running (closing any older copy first)
  if [ "${WATERSHED_UPDATE:-0}" != 1 ] && { pgrep -u "$USER_NAME" -x labwc >/dev/null || pgrep -u "$USER_NAME" -f wayfire >/dev/null || pgrep -u "$USER_NAME" -x lxsession >/dev/null; }; then
    pkill -u "$USER_NAME" -f 'chromium.*localhost:8080' 2>/dev/null || true
    sleep 1
    RUNTIME="/run/user/$(id -u "$USER_NAME")"
    WD=$(ls "$RUNTIME" 2>/dev/null | grep -m1 '^wayland-[0-9]$' || true)
    sudo -u "$USER_NAME" HOME="$USER_HOME" XDG_RUNTIME_DIR="$RUNTIME" WAYLAND_DISPLAY="$WD" DISPLAY=:0 \
      nohup "$APP" --fullscreen >/dev/null 2>&1 &
    echo "opened Watershed full screen on the Pi's screen"
  fi
else
  if [ "$HAS_DESKTOP" = 0 ]; then
    echo "!! This Pi has no desktop installed (Raspberry Pi OS Lite), so there's nowhere to put the app."
    echo "!! The web dashboard still works from any phone or PC. To add the desktop and the app, run:"
    echo "!!    sudo WATERSHED_INSTALL_DESKTOP=1 bash ~/watershed/install.sh"
  else
    echo "!! Couldn't install the Chromium browser, so the desktop app was skipped. Check the Pi's internet connection and run this again."
  fi
fi

sleep 2
systemctl --no-pager --lines=8 status watershed.service || true
IP=$(hostname -I | awk '{print $1}')
echo
# a copy from the repo (scp): fetch the latest release now (adds the Tank Tool and the version)
if [ "${WATERSHED_UPDATE:-0}" != 1 ]; then
  systemctl start --no-block watershed-update.service 2>/dev/null && echo "checking GitHub for the latest release now (takes a minute)"
fi
echo "== done ($VERSION) =="
[ "${NEED_REBOOT:-0}" = 1 ] && echo ">> Desktop installed: reboot the Pi now (sudo reboot) and it will start on the Watershed screen."
echo "Dashboard:  http://$IP:8080   or   http://$(hostname).local:8080"
echo "On the Pi: Alt+F4 leaves full screen; the Watershed icon (desktop, or menu > Accessories) opens it in a window."
[ "${TOOL_OK:-0}" = 1 ] && echo "Tank Tool: plug the tank node into the Pi's USB and open 'Watershed Tank Tool' (desktop or menu)."
