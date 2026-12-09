#!/usr/bin/env bash
# Watershed: reach the dashboard from anywhere (phone on 4G, another house)
# using Tailscale, a free private network. Nothing is opened to the internet:
# only devices signed in to your Tailscale network can see the dashboard.
#
# Run on the Pi:   sudo bash ~/watershed/remote_access.sh
# It prints a sign-in link the first time; open it on any device and sign in.
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run with sudo: sudo bash $0"; exit 1; }

if ! command -v tailscale >/dev/null; then
  echo "== installing Tailscale =="
  curl -fsSL https://tailscale.com/install.sh | sh
fi
systemctl enable --now tailscaled >/dev/null 2>&1 || true

if ! tailscale status >/dev/null 2>&1; then
  echo
  echo "== sign in =="
  echo "Open the link below on your phone or PC and sign in (Google, Microsoft or Apple account)."
  echo "Use the account you'll also sign in to on Dad's phone."
  tailscale up --hostname=watershed --ssh=false
fi

IP=$(tailscale ip -4 2>/dev/null | head -1)
echo
echo "== done =="
echo "On any phone or PC signed in to the same Tailscale account, open:"
echo "   http://watershed:8080"
echo "   (if that name doesn't work: http://$IP:8080)"
