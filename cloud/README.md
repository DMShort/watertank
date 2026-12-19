# Watershed online dashboard (Cloudflare)

The Pi's dashboard, reachable from any phone or PC with no app and no VPN:

**https://watershed.iso-drawer.workers.dev** – sign in with an approved email
address; Cloudflare emails a one-time code. Sign-ins last 30 days.

## How it works

- `worker.js` runs as the Cloudflare Worker `watershed`, with a D1 database
  `watershed` (`schema.sql`).
- The Pi (`basestation/watershed/watershed_base.py`, `cloud_link`) sends its
  dashboard state to `POST /push` every 30 s, chart history every 10 minutes
  (or sooner when someone is looking), and its own dashboard page whenever it
  changes, so the online page always matches the Pi's version.
- Buttons pressed online (tank settings, Install now) are queued and handed to
  the Pi in the reply to its next check-in; the Pi runs them on its own local
  API. They take up to ~30 s to show.
- If the Pi stops checking in, the page says when it last did and the readings
  show as old.

## Security

- Cloudflare Access (Zero Trust team `watershed-short`) sits in front of the
  whole address: app "Watershed dashboard", login by email one-time code, policy
  "Family" lists the allowed email addresses. The Worker also checks the Access
  token itself.
- `/push` bypasses the login (app "Watershed Pi push") and is protected by the
  push key instead (Worker secret `PUSH_KEY`, kept on the Pi in
  `/var/lib/watershed/config.json`, readable by the service user only).

## Adding someone

Cloudflare dashboard → Zero Trust → Access → Applications → Watershed dashboard
→ Policies → Family → add their email address.

## Linking a Pi

    sudo bash /opt/watershed/cloud_link.sh https://watershed.iso-drawer.workers.dev <push key>
    sudo bash /opt/watershed/cloud_link.sh off

A new key: set a new `PUSH_KEY` secret on the Worker, then run cloud_link.sh
again with it.
