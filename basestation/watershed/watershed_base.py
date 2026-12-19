#!/usr/bin/env python3
"""
Watershed base station
======================
Runs on the Raspberry Pi with the Waveshare SX1262 LoRa HAT (Ebyte E22-900T22S).

 - sets the HAT up to match the tank nodes (channel 66 = 916.125 MHz, "2.4k",
   transparent mode, RSSI byte on) - see ../E22_PROTOCOL.md
 - receives tank readings, decodes them and keeps the history in SQLite
 - serves the dashboard on http://<pi>:8080 (and full-screen on the Pi's own
   desktop, see install.sh)

Standard library + pyserial + gpiozero only (both come with Raspberry Pi OS).
"""
import json
import os
import signal
import sqlite3
import struct
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

# release version, stamped into VERSION by the release build ("dev" for a copy from the repo)
try:
    VERSION = (Path(__file__).resolve().parent / "VERSION").read_text().strip() or "dev"
except OSError:
    VERSION = "dev"
TOOL = Path("/opt/watershed/tool/WatershedTankTool")
HERE = Path(__file__).resolve().parent
# changes whenever the program files change; open dashboards reload when it does
BUILD = str(int(max((HERE / f).stat().st_mtime for f in ("watershed_base.py", "dashboard.html"))))


LATEST = {"tag": None, "date": None, "notes": "", "checked": None, "error": ""}
UPDATE_REQUEST = Path(os.environ.get("WATERSHED_DATA", "/var/lib/watershed")) / "update-request"


def release_checker():
    """What's the newest release on GitHub? (for the dashboard; installing
    is done by watershed-update, which runs as root)"""
    import urllib.request
    repo = os.environ.get("WATERSHED_REPO", "DMShort/watertank")
    while True:
        try:
            req = urllib.request.Request(f"https://api.github.com/repos/{repo}/releases/latest",
                                         headers={"User-Agent": "watershed-base/" + VERSION,
                                                  "Accept": "application/vnd.github+json"})
            with urllib.request.urlopen(req, timeout=20) as r:
                rel = json.loads(r.read())
            LATEST.update(tag=rel["tag_name"], date=rel.get("published_at"),
                          notes=(rel.get("body") or "")[:2000], error="")
        except Exception as e:
            LATEST["error"] = str(e)[:200]
        LATEST["checked"] = time.time()
        time.sleep(3600)


def update_info():
    try:
        u = json.loads((Path(os.environ.get("WATERSHED_DATA", "/var/lib/watershed")) / "update.json").read_text())
        return {k: u.get(k) for k in ("tag", "latest", "date", "installed", "last_check", "status")}
    except Exception:
        return None
DATA = Path(os.environ.get("WATERSHED_DATA", "/var/lib/watershed"))
CONFIG_PATH = DATA / "config.json"
DB_PATH = DATA / "watershed.db"

DEFAULT_CONFIG = {
    "serial_port": "/dev/serial0",
    "e22_channel": 66,          # 850.125 + 66 = 916.125 MHz
    "e22_air_rate": 2,          # 2 = "2.4k" (what the nodes use)
    "http_port": 8080,
    "nodes": {},                # "1": {"name": "House tank", "low_pct": 20, "capacity_l": 0}
}

# ---- tank packet v2 (firmware tank_node.ino): "WS" + 15 bytes, little-endian
MAGIC = b"WS"
PKT = struct.Struct("<BBBhHHHI")   # node, type, level%, temp*10, batt mV, seq, level mm, volume L
MSG_TYPE_READING_V2 = 0x02

# ---- E22 registers (config mode M0=0, M1=1), Waveshare HAT pins
M0_PIN, M1_PIN = 22, 27


def log(msg):
    line = time.strftime("%Y-%m-%d %H:%M:%S ") + msg
    print(line, flush=True)
    EVENTS.append((time.time(), msg))
    del EVENTS[:-200]


EVENTS = []


# ---------------------------------------------------------------- config / db
def load_config():
    cfg = json.loads(json.dumps(DEFAULT_CONFIG))
    if CONFIG_PATH.exists():
        try:
            cfg.update(json.loads(CONFIG_PATH.read_text()))
        except Exception as e:
            log(f"config.json unreadable ({e}), using defaults")
    return cfg


def save_config(cfg):
    DATA.mkdir(parents=True, exist_ok=True)
    tmp = CONFIG_PATH.with_suffix(".tmp")
    tmp.write_text(json.dumps(cfg, indent=2))
    tmp.chmod(0o600)          # holds the online-access key
    tmp.replace(CONFIG_PATH)


def db():
    con = sqlite3.connect(DB_PATH, timeout=10)
    con.row_factory = sqlite3.Row
    return con


def init_db():
    DATA.mkdir(parents=True, exist_ok=True)
    with db() as con:
        con.execute("""CREATE TABLE IF NOT EXISTS readings(
            ts REAL, node INTEGER, seq INTEGER, level_pct REAL, level_mm INTEGER,
            volume_l INTEGER, temp_c REAL, batt_mv INTEGER, rssi INTEGER)""")
        con.execute("CREATE INDEX IF NOT EXISTS readings_node_ts ON readings(node, ts)")


# ---------------------------------------------------------------- the HAT
class Hat:
    def __init__(self, cfg):
        self.cfg = cfg
        self.ok = False
        self.regs = None
        self.error = ""
        self.ser = None
        self.lock = threading.Lock()
        try:
            from gpiozero import OutputDevice
            self.m0, self.m1 = OutputDevice(M0_PIN), OutputDevice(M1_PIN)
        except Exception as e:
            self.m0 = self.m1 = None
            self.error = f"GPIO unavailable: {e}"

    def mode(self, m0, m1):
        if self.m0:
            (self.m0.on() if m0 else self.m0.off())
            (self.m1.on() if m1 else self.m1.off())
        time.sleep(0.5)

    def open(self):
        import serial
        self.ser = serial.Serial(self.cfg["serial_port"], 9600, timeout=0.05)

    def read_regs(self):
        self.ser.reset_input_buffer()
        self.ser.write(bytes([0xC1, 0x00, 0x07]))
        self.ser.flush()
        time.sleep(0.3)
        r = self.ser.read(64)
        i = r.find(bytes([0xC1, 0x00, 0x07]))   # skip any radio data that arrived first
        if i >= 0 and len(r) >= i + 10:
            return list(r[i + 3:i + 10])
        raise RuntimeError(f"no config reply ({r.hex(' ') if r else 'nothing'}) - are the M0/M1 jumper caps removed?")

    def configure(self):
        """Match the nodes: channel, air rate, transparent mode, RSSI byte on."""
        with self.lock:
            try:
                if not self.ser:
                    self.open()
                self.mode(0, 1)
                reg = self.read_regs()
                r0 = (reg[3] & 0xF8) | (self.cfg["e22_air_rate"] & 7)
                r3 = (reg[6] & ~0x40) | 0x80        # transparent, RSSI byte after each packet
                want = [r0, reg[4], self.cfg["e22_channel"] & 0xFF, r3 & 0xFF]
                if want != reg[3:7]:
                    self.ser.write(bytes([0xC0, 0x03, 0x04] + want))
                    self.ser.flush()
                    time.sleep(0.4)
                    self.ser.read(64)
                    reg = self.read_regs()
                    log(f"HAT configured: channel {reg[5]} ({850.125 + reg[5]:.3f} MHz), regs {bytes(reg).hex(' ')}")
                self.regs = reg
                self.ok = True
                self.error = ""
            except Exception as e:
                self.ok = False
                self.error = str(e)
                log(f"HAT setup failed: {e}")
            finally:
                try:
                    self.mode(0, 0)
                    if self.ser:
                        self.ser.reset_input_buffer()
                except Exception:
                    pass

    def status(self):
        st = {"ok": self.ok, "error": self.error, "port": self.cfg["serial_port"]}
        if self.regs:
            ch = self.regs[5]
            st.update(channel=ch, freq_mhz=round(850.125 + ch, 3),
                      air_rate=["0.3k", "1.2k", "2.4k", "4.8k", "9.6k", "19.2k", "38.4k", "62.5k"][self.regs[3] & 7],
                      rssi_byte=bool(self.regs[6] & 0x80), regs=bytes(self.regs).hex(" "))
        return st


# ---------------------------------------------------------------- receiving
STATS = {"packets": 0, "bad": 0, "started": time.time(), "last_rx": None}


COMPACT_MAGIC = 0xC9   # 9-byte reading: C9 node seq mm(2) litres(2) pct temp*2


def decode_compact(chunk, rssi_on):
    node, seq = chunk[1], chunk[2]
    mm = chunk[3] | chunk[4] << 8
    vol = chunk[5] | chunk[6] << 8
    pct, t2 = chunk[7], struct.unpack("b", chunk[8:9])[0]
    rssi = -(256 - chunk[9]) if rssi_on and len(chunk) >= 10 else None
    if not 1 <= node <= 255:
        return []
    return [{
        "node": node, "seq": seq,
        "level_pct": None if pct == 255 else pct,
        "level_mm": None if mm == 0xFFFF else mm,
        "volume_l": None if vol == 0xFFFF else vol,
        "temp_c": None if t2 == -128 else t2 / 2.0,
        "batt_mv": 0, "rssi": rssi,
    }]


def decode_name(chunk):
    """Name message from a node: 'WN' node len name..."""
    if len(chunk) < 4 or chunk[:2] != b"WN":
        return None
    node, n = chunk[2], chunk[3]
    raw = chunk[4:4 + n]
    if not 1 <= node <= 255 or len(raw) != n:
        return None
    name = raw.decode("utf-8", "replace").strip()
    fw = None
    if len(chunk) > 4 + n:                      # firmware 0.4.13+: vlen version
        vn = chunk[4 + n]
        v = chunk[5 + n:5 + n + vn]
        if len(v) == vn and all(48 <= b <= 57 or b == 46 for b in v):
            fw = v.decode()
    return {"type": "name", "node": node, "name": name, "fw": fw}


def decode(chunk, rssi_on):
    """Pull tank packets out of one burst from the HAT's serial port."""
    nm = decode_name(chunk)
    if nm:
        return [nm]
    if len(chunk) in (9, 10) and chunk[0] == COMPACT_MAGIC:
        return decode_compact(chunk, rssi_on)
    out = []
    i = chunk.find(MAGIC)
    while i >= 0 and len(chunk) - i >= 2 + PKT.size:
        body = chunk[i + 2:i + 2 + PKT.size]
        node, mtype, lvl, t10, batt, seq, mm, vol = PKT.unpack(body)
        rssi = None
        end = i + 2 + PKT.size
        if rssi_on and end < len(chunk):
            rssi = -(256 - chunk[end])
            end += 1
        if mtype == MSG_TYPE_READING_V2 and 1 <= node <= 255:
            out.append({
                "node": node, "seq": seq,
                "level_pct": None if lvl == 255 else lvl,
                "level_mm": None if mm == 0xFFFF else mm,
                "volume_l": None if vol == 0xFFFFFFFF else vol,
                "temp_c": None if t10 == -32768 else t10 / 10.0,
                "batt_mv": batt, "rssi": rssi,
            })
        else:
            STATS["bad"] += 1
        i = chunk.find(MAGIC, end)
    return out


def receiver(hat, cfg):
    while True:
        if not hat.ok:
            time.sleep(10)
            hat.configure()
            continue
        try:
            buf = b""
            last = time.time()
            while True:
                with hat.lock:
                    data = hat.ser.read(256)
                if data:
                    buf += data
                    last = time.time()
                elif buf and time.time() - last > 0.08:  # gap = end of a packet
                    handle(buf, hat)
                    buf = b""
                else:
                    time.sleep(0.02)
        except Exception as e:
            log(f"serial error: {e} - retrying")
            hat.ok = False
            try:
                hat.ser.close()
            except Exception:
                pass
            hat.ser = None
            time.sleep(3)


def handle(chunk, hat):
    rssi_on = bool(hat.regs and hat.regs[6] & 0x80)
    pkts = decode(chunk, rssi_on)
    if not pkts:
        STATS["bad"] += 1
        log(f"unrecognised data from HAT ({len(chunk)} bytes): {chunk[:40].hex(' ')}")
        return
    now = time.time()
    for p in [p for p in pkts if p.get("type") == "name"]:
        meta = hat.cfg["nodes"].setdefault(str(p["node"]), {})
        STATS["last_rx"] = now
        changed = False
        if meta.get("node_name") != p["name"]:
            meta["node_name"] = p["name"]
            changed = True
            log(f"node {p['node']} is named \"{p['name']}\"")
        if p.get("fw") and meta.get("fw") != p["fw"]:
            meta["fw"] = p["fw"]
            changed = True
            log(f"node {p['node']} runs firmware v{p['fw']}")
        if changed:
            save_config(hat.cfg)
    pkts = [p for p in pkts if p.get("type") != "name"]
    with db() as con:
        for p in pkts:
            con.execute("INSERT INTO readings VALUES (?,?,?,?,?,?,?,?,?)",
                        (now, p["node"], p["seq"], p["level_pct"], p["level_mm"], p["volume_l"],
                         p["temp_c"], p["batt_mv"], p["rssi"]))
            STATS["packets"] += 1
            STATS["last_rx"] = now
            t = "" if p['temp_c'] is None else f", {p['temp_c']} C"
            b = f", {p['batt_mv']} mV" if p['batt_mv'] else ""
            log(f"node {p['node']}: {p['level_pct']}% {p['volume_l']} L{t}{b}, "
                f"seq {p['seq']}, RSSI {p['rssi']} dBm")


# ---------------------------------------------------------------- web
def node_state(cfg):
    nodes = []
    with db() as con:
        ids = [r[0] for r in con.execute("SELECT DISTINCT node FROM readings ORDER BY node")]
        for k in cfg["nodes"]:
            if int(k) not in ids:
                ids.append(int(k))
        for n in sorted(ids):
            last = con.execute("SELECT * FROM readings WHERE node=? ORDER BY ts DESC LIMIT 1", (n,)).fetchone()
            day = con.execute("SELECT COUNT(*), MIN(seq), MAX(seq) FROM readings WHERE node=? AND ts>?",
                              (n, time.time() - 86400)).fetchone()
            first24 = con.execute("SELECT volume_l FROM readings WHERE node=? AND ts>? AND volume_l IS NOT NULL ORDER BY ts LIMIT 1",
                                  (n, time.time() - 86400)).fetchone()
            meta = cfg["nodes"].get(str(n), {})
            # a name set here on the Pi wins; otherwise the name set on the node (Tank Tool)
            item = {"node": n, "name": meta.get("name") or meta.get("node_name") or f"Tank {n}",
                    "pi_name": meta.get("name") or "", "node_name": meta.get("node_name") or "",
                    "fw": meta.get("fw") or "",
                    "low_pct": meta.get("low_pct", 20), "capacity_l": meta.get("capacity_l") or 0}
            if last:
                item["last"] = dict(last)
                if last["level_pct"] and last["volume_l"]:
                    item["est_capacity_l"] = round(last["volume_l"] * 100 / last["level_pct"])
                if first24 and first24[0] is not None and last["volume_l"] is not None:
                    item["change_24h_l"] = last["volume_l"] - first24[0]
            cnt, smin, smax = day
            if cnt and smin is not None and smax is not None and smax >= smin:
                expected = smax - smin + 1
                item["received_24h"] = cnt
                item["delivery_pct"] = round(100 * cnt / expected) if expected else None
            nodes.append(item)
    return nodes


def history(node, hours):
    since = time.time() - hours * 3600
    with db() as con:
        rows = con.execute("SELECT ts, level_pct, volume_l, temp_c, batt_mv, rssi FROM readings "
                           "WHERE node=? AND ts>? ORDER BY ts", (node, since)).fetchall()
    # thin to about 400 points
    step = max(1, len(rows) // 400)
    return [dict(r) for r in rows[::step]]


def state_payload(cfg, hat):
    return {
        "version": VERSION, "build": BUILD, "update": update_info(), "tool": TOOL.exists(),
        "latest": LATEST, "update_requested": UPDATE_REQUEST.exists(),
        "now": time.time(), "nodes": node_state(cfg),
        "hat": hat.status(), "stats": STATS,
        "cloud_link": {k: CLOUD[k] for k in ("url", "last_ok", "error")},
        "events": [{"ts": t, "msg": m} for t, m in EVENTS[-40:]],
    }


# ---------------------------------------------------------------- online access
# Pushes the dashboard to the Watershed Worker on Cloudflare (cloud/worker.js),
# which serves it behind an email login. Set up with cloud_link.sh, which puts
# cloud_url and cloud_key in config.json. Buttons pressed online come back as
# commands in the reply and are run against this Pi's own local API.
CLOUD = {"url": "", "last_ok": None, "error": ""}
CLOUD_EVERY = 30          # seconds between check-ins
HISTORY_EVERY = 600       # chart data at least this often (and when someone is looking)


def cloud_link(cfg, hat):
    import base64
    import urllib.error
    import urllib.request
    sent_build, last_hist, want_page, want_hist = None, 0.0, True, True
    while True:
        url, key = (cfg.get("cloud_url") or "").rstrip("/"), cfg.get("cloud_key") or ""
        CLOUD["url"] = url
        if not url or not key:
            time.sleep(CLOUD_EVERY)
            continue
        delay = CLOUD_EVERY
        try:
            body = {"state": state_payload(cfg, hat)}
            if want_page or sent_build != BUILD:
                body["page"] = (HERE / "dashboard.html").read_text()
                body["icon"] = base64.b64encode((HERE / "watershed.png").read_bytes()).decode()
            if want_hist or time.time() - last_hist > HISTORY_EVERY:
                body["history"] = {str(n["node"]): {str(h): history(n["node"], h) for h in (24, 168, 720)}
                                   for n in body["state"]["nodes"]}
            req = urllib.request.Request(url + "/push", data=json.dumps(body).encode(), method="POST",
                                         headers={"Content-Type": "application/json",
                                                  "Authorization": "Bearer " + key,
                                                  "User-Agent": "watershed-base/" + VERSION})
            with urllib.request.urlopen(req, timeout=30) as r:
                reply = json.loads(r.read())
            if "page" in body:
                sent_build = BUILD
            if "history" in body:
                last_hist = time.time()
            want_page, want_hist = bool(reply.get("send_page")), bool(reply.get("send_history"))
            if CLOUD["error"] or CLOUD["last_ok"] is None:
                log(f"online access: connected to {url}")
            CLOUD.update(last_ok=time.time(), error="")
            for c in reply.get("commands") or []:
                run_local(cfg, c)
                delay = 3              # show the result online quickly
        except Exception as e:
            msg = str(getattr(e, "reason", None) or e)[:160]
            if isinstance(e, urllib.error.HTTPError) and e.code == 401:
                msg = "the cloud key doesn't match (run cloud_link.sh again)"
            if msg != CLOUD["error"]:
                log(f"online access: {msg}")
            CLOUD["error"] = msg
            delay = 60
        time.sleep(delay)


def run_local(cfg, c):
    """carry out a button pressed on the online dashboard, through this Pi's own API"""
    import urllib.request
    path = str(c.get("path", ""))
    if not path.startswith("/api/"):
        return
    try:
        req = urllib.request.Request(f"http://127.0.0.1:{int(cfg['http_port'])}{path}",
                                     data=json.dumps(c.get("body") or {}).encode(), method="POST",
                                     headers={"Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=20):
            pass
        log(f"online: {path} by {c.get('who') or 'someone'}")
    except Exception as e:
        log(f"online: {path} failed ({e})")


class Web(BaseHTTPRequestHandler):
    server_version = "Watershed/" + VERSION

    def log_message(self, *a):
        pass

    def send(self, code, body, ctype="application/json"):
        if not isinstance(body, (bytes, bytearray)):
            body = json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        u = urlparse(self.path)
        q = parse_qs(u.query)
        cfg, hat = self.server.cfg, self.server.hat
        if u.path in ("/", "/index.html"):
            return self.send(200, (HERE / "dashboard.html").read_bytes(), "text/html; charset=utf-8")
        if u.path in ("/icon.png", "/favicon.ico"):
            return self.send(200, (HERE / "watershed.png").read_bytes(), "image/png")
        if u.path == "/api/state":
            return self.send(200, state_payload(cfg, hat))
        if u.path == "/api/history":
            try:
                node = int(q.get("node", ["1"])[0])
                hours = min(24 * 90, max(1, float(q.get("hours", ["24"])[0])))
            except ValueError:
                return self.send(400, {"error": "bad parameters"})
            return self.send(200, history(node, hours))
        self.send(404, {"error": "not found"})

    def do_POST(self):
        u = urlparse(self.path)
        cfg = self.server.cfg
        try:
            n = int(self.headers.get("Content-Length", "0"))
            body = json.loads(self.rfile.read(min(n, 65536)) or b"{}")
        except Exception:
            return self.send(400, {"error": "bad JSON"})
        if u.path.startswith("/api/node/"):
            try:
                node = int(u.path.rsplit("/", 1)[1])
                assert 1 <= node <= 255
            except Exception:
                return self.send(400, {"error": "bad node"})
            meta = cfg["nodes"].setdefault(str(node), {})
            if "name" in body:
                meta["name"] = str(body["name"])[:40].strip()
            for key, lo, hi in (("low_pct", 0, 100), ("capacity_l", 0, 10_000_000)):
                if key in body:
                    try:
                        v = float(body[key])
                        assert lo <= v <= hi
                        meta[key] = v
                    except Exception:
                        return self.send(400, {"error": f"{key} out of range"})
            save_config(cfg)
            return self.send(200, {"ok": True})
        if u.path == "/api/update/install":
            # picked up by watershed-update.path, which runs the updater as root
            UPDATE_REQUEST.write_text(str(time.time()))
            log("update requested from the dashboard")
            return self.send(200, {"ok": True})
        if u.path == "/api/hat/reconfigure":
            self.server.hat.configure()
            return self.send(200, self.server.hat.status())
        self.send(404, {"error": "not found"})


def main():
    init_db()
    cfg = load_config()
    save_config(cfg)
    log(f"Watershed base station {VERSION} starting, data in {DATA}")
    hat = Hat(cfg)
    hat.configure()
    threading.Thread(target=receiver, args=(hat, cfg), daemon=True).start()
    threading.Thread(target=release_checker, daemon=True).start()
    threading.Thread(target=cloud_link, args=(cfg, hat), daemon=True).start()
    srv = ThreadingHTTPServer(("0.0.0.0", int(cfg["http_port"])), Web)
    srv.cfg, srv.hat = cfg, hat
    # SystemExit unwinds serve_forever cleanly (calling srv.shutdown() from this
    # same thread would deadlock and keep the port busy)
    signal.signal(signal.SIGTERM, lambda *a: sys.exit(0))
    log(f"dashboard on http://0.0.0.0:{cfg['http_port']}/")
    try:
        srv.serve_forever()
    finally:
        srv.server_close()
        log("stopped")


if __name__ == "__main__":
    main()
