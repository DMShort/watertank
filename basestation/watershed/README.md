# Watershed base station (Raspberry Pi + E22 LoRa HAT)

Receives readings from the tank node(s) over LoRa, stores them, and shows a dashboard:

- on the Pi's own desktop as the **Watershed** app: a desktop icon and a menu entry (menu > Accessories) that open it in its own window, and full screen automatically at login
- on any phone/PC on the same Wi-Fi: `http://<pi-address>:8080/`

## Install / update

From the Windows PC (PowerShell), with the repo in `E:\WaterTank`:

```powershell
scp -r E:\WaterTank\basestation\watershed n30vek@192.168.1.228:~/
ssh -t n30vek@192.168.1.228 "sudo bash ~/watershed/install.sh"
```

Running the installer again updates the program and keeps all stored readings and settings.

The installer:

- copies the program to `/opt/watershed`
- keeps data in `/var/lib/watershed` (`watershed.db`, `config.json`)
- runs it as the `watershed` systemd service, which restarts it automatically
- adds the Watershed app (desktop icon and menu entry), opens it full screen at login, and turns on auto-login and no screen blanking

## Automatic updates

Once installed, the Pi checks GitHub 10 minutes after it starts, then every 6 hours. When there's a newer **release**, it downloads that release's Pi package (`watershed-base-<arch>.tar.gz`: this folder, the version number, and the Tank Tool built for the Pi) and installs it. Releases share one version number across the tank node firmware, the Windows tool and the Pi. Readings and settings are kept, and open dashboards reload themselves.

If the dashboard doesn't come back after an update, the Pi puts the previous version back and skips that release until a newer one appears. The dashboard's **Base station** box shows the installed version and the last check.

```bash
journalctl -u watershed-update                        # what the updater did
sudo python3 /opt/watershed/watershed_update.py       # check now
sudo python3 /opt/watershed/watershed_update.py --force   # reinstall the latest
sudo systemctl disable --now watershed-update.timer   # turn auto-update off
```

## Handy commands (on the Pi)

```bash
systemctl status watershed          # is it running?
journalctl -u watershed -f          # live log (each received packet)
sudo systemctl restart watershed
```

To leave full screen, press `Alt+F4`. Double-click the **Watershed** desktop icon to open it in a normal window, where tank settings can be edited. Right-click the menu entry and choose "Open full screen" to go back to full screen.

## Settings

Tank names, low-level alarm % and capacity are set with **Edit** on each tank card. Open the dashboard from a PC or phone to use it; the Pi's own screen hides editing.

The radio settings live in `/var/lib/watershed/config.json`:

- `e22_channel`: 66 = 916.125 MHz, and must match the node's `RADIO CHANNEL`
- `serial_port`

After changing them, restart the service.

The node must be in **E22 mode** (the firmware default). The air format is documented in `../E22_PROTOCOL.md`.

## Tank Tool on the Pi

Each release's Pi package includes the Tank Tool. It runs on the Pi as the `watershed-tool` service. Plug the tank node into one of the Pi's USB ports and open **Watershed Tank Tool** from the desktop or the menu. It's the same tool as on Windows: live readings, tank setup and names, local tests, and installing firmware (using `esptool`, which the installer adds). It only opens on the Pi itself, at http://localhost:47615.

## Tank names

Set a tank's name in the Tank Tool (**Tank name**). It's stored on the sensor and sent to the Pi with the readings, so it shows up by itself. A name set with **Edit** on the dashboard overrides the sensor's name; clear it there to go back to the sensor's name.

## From outside the house (Tailscale)

Tailscale is a free private network: only phones and PCs signed in to your account can see the dashboard. Nothing is opened to the internet.

1. On the Pi: `ssh -t n30vek@192.168.1.228 "sudo bash ~/watershed/remote_access.sh"`, then open the sign-in link it prints.
2. On Dad's phone: install **Tailscale** from the app store and sign in to the same account.
3. Open **http://watershed:8080** on the phone, then add it to the home screen.

You can also keep the Pi in your own account and use **Share** in the Tailscale admin page to give Dad's account access to just the Pi.

## Online dashboard (no app needed)

The Pi can also send its dashboard to Cloudflare, where family members open it
in any browser and sign in with an emailed code: see [../../cloud/README.md](../../cloud/README.md).
Link the Pi once with `sudo bash /opt/watershed/cloud_link.sh <address> <key>`.
