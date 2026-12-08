# Watershed base station (Raspberry Pi + E22 LoRa HAT)

Receives readings from the tank node(s) over LoRa, stores them, and shows a dashboard:

- on the Pi's own screen (full-screen, starts automatically at login)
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
- sets up the full-screen dashboard on the desktop, auto-login and no screen blanking

## Handy commands (on the Pi)

```bash
systemctl status watershed          # is it running?
journalctl -u watershed -f          # live log (each received packet)
sudo systemctl restart watershed
```

To leave the full-screen dashboard, press `Alt+F4`. To bring it back, use the **Watershed** icon on the desktop.

## Settings

Tank names, low-level alarm % and capacity are set with **Edit** on each tank card. Open the dashboard from a PC or phone to use it; the Pi's own screen hides editing.

The radio settings live in `/var/lib/watershed/config.json`:

- `e22_channel`: 66 = 916.125 MHz, and must match the node's `RADIO CHANNEL`
- `serial_port`

After changing them, restart the service.

The node must be in **E22 mode** (the firmware default). The air format is documented in `../E22_PROTOCOL.md`.
