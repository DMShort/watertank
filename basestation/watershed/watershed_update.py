#!/usr/bin/env python3
"""Watershed base station auto-update.

Run by watershed-update.timer (as root) a few times a day. It looks at the
latest commit on GitHub that changed basestation/watershed/. If that's newer
than what's installed, it downloads it, runs its install.sh, and checks the
dashboard comes back. If it doesn't, the previous version is put back.

  sudo python3 /opt/watershed/watershed_update.py           check and update
  sudo python3 /opt/watershed/watershed_update.py --force   reinstall latest
"""
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request
from pathlib import Path

REPO = os.environ.get("WATERSHED_REPO", "DMShort/watertank")
BRANCH = os.environ.get("WATERSHED_BRANCH", "main")
SUBDIR = "basestation/watershed"
APP = Path("/opt/watershed")
PREV = Path("/opt/watershed.prev")
DATA = Path(os.environ.get("WATERSHED_DATA", "/var/lib/watershed"))
STATE = DATA / "update.json"
UA = {"User-Agent": "watershed-base-updater", "Accept": "application/vnd.github+json"}


def log(msg):
    print(time.strftime("%Y-%m-%d %H:%M:%S"), msg, flush=True)


def load_state():
    try:
        return json.loads(STATE.read_text())
    except Exception:
        return {}


def save_state(st):
    tmp = STATE.with_suffix(".tmp")
    tmp.write_text(json.dumps(st, indent=1))
    os.replace(tmp, STATE)
    try:  # the service (not root) reads it for the dashboard
        shutil.chown(STATE, user=install_user(), group=install_user())
    except Exception:
        pass


def install_user():
    try:
        return (DATA / "install_user").read_text().strip() or "pi"
    except Exception:
        return "pi"


def get(url, timeout=30):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def latest_commit():
    url = f"https://api.github.com/repos/{REPO}/commits?sha={BRANCH}&path={SUBDIR}&per_page=1"
    c = json.loads(get(url))[0]
    return c["sha"], c["commit"]["committer"]["date"], c["commit"]["message"].splitlines()[0]


def dashboard_ok(wait_s=40):
    end = time.time() + wait_s
    while time.time() < end:
        try:
            d = json.loads(get("http://127.0.0.1:8080/api/state", timeout=3))
            if "nodes" in d:
                return True
        except Exception:
            pass
        time.sleep(2)
    return False


def run_install(folder):
    env = dict(os.environ, SUDO_USER=install_user(), WATERSHED_UPDATE="1")
    r = subprocess.run(["bash", str(folder / "install.sh")], env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=1800)
    print(r.stdout[-4000:], flush=True)
    return r.returncode == 0


def main():
    force = "--force" in sys.argv
    st = load_state()
    st["last_check"] = time.time()
    try:
        sha, date, msg = latest_commit()
    except Exception as e:
        st["status"] = f"couldn't check GitHub: {e}"
        save_state(st)
        log(st["status"])
        return 1
    if sha == st.get("failed_sha") and not force:
        log(f"{sha[:7]} failed to install before - waiting for a newer one")
        save_state(st)
        return 0
    if sha == st.get("sha") and not force:
        st["status"] = "up to date"
        save_state(st)
        log(f"up to date ({sha[:7]})")
        return 0

    log(f"updating to {sha[:7]} ({date}): {msg}")
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        tgz = tmp / "src.tar.gz"
        tgz.write_bytes(get(f"https://codeload.github.com/{REPO}/tar.gz/{sha}", timeout=120))
        out = tmp / "new"
        out.mkdir()
        with tarfile.open(tgz) as tf:
            for m in tf.getmembers():
                parts = m.name.split("/", 1)
                if len(parts) < 2 or not parts[1].startswith(SUBDIR + "/"):
                    continue
                rel = parts[1][len(SUBDIR) + 1:]
                if not rel or ".." in rel.split("/") or not (m.isfile() or m.isdir()):
                    continue
                dest = out / rel
                if m.isdir():
                    dest.mkdir(parents=True, exist_ok=True)
                    continue
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(tf.extractfile(m).read())
        if not (out / "install.sh").exists() or not (out / "watershed_base.py").exists():
            st["status"] = f"download of {sha[:7]} looked incomplete - not installed"
            save_state(st)
            log(st["status"])
            return 1

        # keep the running version so a bad update can be undone
        if PREV.exists():
            shutil.rmtree(PREV)
        if APP.exists():
            shutil.copytree(APP, PREV)
        ok = run_install(out) and dashboard_ok()

    if ok:
        st.update(sha=sha, date=date, message=msg, installed=time.time(), status="updated")
        st.pop("failed_sha", None)
        save_state(st)
        log(f"updated to {sha[:7]}")
        return 0

    log("update failed - putting the previous version back")
    if PREV.exists():
        shutil.rmtree(APP, ignore_errors=True)
        shutil.copytree(PREV, APP)
        subprocess.run(["systemctl", "restart", "watershed.service"])
    st["status"] = f"update to {sha[:7]} failed, kept the previous version"
    st["failed_sha"] = sha
    save_state(st)
    return 1


if __name__ == "__main__":
    if os.geteuid() != 0:
        sys.exit("run with sudo")
    DATA.mkdir(parents=True, exist_ok=True)
    sys.exit(main())
