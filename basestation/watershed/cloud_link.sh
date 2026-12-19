#!/usr/bin/env bash
# Watershed: link this Pi to the online dashboard (Cloudflare Worker, see cloud/).
#
#   sudo bash /opt/watershed/cloud_link.sh <dashboard address> <key>
#   sudo bash /opt/watershed/cloud_link.sh off        # stop sending
#
# The key is kept in /var/lib/watershed/config.json (readable by root only).
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run with sudo: sudo bash $0 $*"; exit 1; }
CFG=${WATERSHED_DATA:-/var/lib/watershed}/config.json
URL=${1:-}; KEY=${2:-}
if [ "$URL" = off ]; then URL=""; KEY=""
elif [ -z "$URL" ] || [ -z "$KEY" ]; then
  echo "usage: sudo bash $0 https://watershed.<name>.workers.dev <key>    (or: $0 off)"; exit 1
fi
python3 - "$CFG" "$URL" "$KEY" <<'PY'
import json, os, sys
path, url, key = sys.argv[1:4]
cfg = json.load(open(path)) if os.path.exists(path) else {}
cfg["cloud_url"], cfg["cloud_key"] = url.rstrip("/"), key
tmp = path + ".tmp"
with open(tmp, "w") as f:
    json.dump(cfg, f, indent=2)
os.chmod(tmp, 0o600)
os.replace(tmp, path)
PY
OWNER=$(cat "$(dirname "$CFG")/install_user" 2>/dev/null || echo root)
chown "$OWNER:$OWNER" "$CFG"      # the service runs as this user
systemctl restart watershed.service
if [ -n "$URL" ]; then
  echo "linked: the Pi now sends the dashboard to $URL every 30 seconds"
  sleep 8
  journalctl -u watershed --since "-20s" --no-pager | grep -i "online access" || echo "(no reply yet: check the Pi's dashboard, More info > Online access)"
else
  echo "online access switched off"
fi
