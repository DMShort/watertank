#!/usr/bin/env python3
"""Watershed base station auto-update.

Run by watershed-update.timer (as root) a few times a day. It looks at the
latest GitHub release (the same version numbers as the tank node firmware
and the Windows tool). If it's newer than what's installed, it downloads
that release's Pi package (the dashboard/receiver plus the Tank Tool for
this Pi), runs its install.sh, and checks the dashboard comes back. If it
doesn't, the previous version is put back.

  sudo python3 /opt/watershed/watershed_update.py           check and update
  sudo python3 /opt/watershed/watershed_update.py --force   reinstall latest
"""
import json
import os
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request
from pathlib import Path

REPO = os.environ.get("WATERSHED_REPO", "DMShort/watertank")
APP = Path("/opt/watershed")
PREV = Path("/opt/watershed.prev")
DATA = Path(os.environ.get("WATERSHED_DATA", "/var/lib/watershed"))
STATE = DATA / "update.json"
UA = {"User-Agent": "watershed-base-updater"}


def log(msg):
    print(time.strftime("%Y-%m-%d %H:%M:%S"), msg, flush=True)


def install_user():
    try:
        return (DATA / "install_user").read_text().strip() or "pi"
    except Exception:
        return "pi"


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


def get(url, timeout=30, accept="application/vnd.github+json"):
    req = urllib.request.Request(url, headers=dict(UA, Accept=accept))
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def pi_arch():
    m = platform.machine().lower()
    if m in ("aarch64", "arm64"):
        return "arm64"
    if m.startswith("armv7") or m.startswith("armv8"):
        return "armv7"
    if m in ("x86_64", "amd64"):
        return "amd64"
    return m


def installed_version():
    try:
        return (APP / "VERSION").read_text().strip()
    except OSError:
        return ""


def latest_release():
    r = json.loads(get(f"https://api.github.com/repos/{REPO}/releases/latest"))
    want = f"watershed-base-{pi_arch()}.tar.gz"
    asset = next((a for a in r.get("assets", []) if a["name"] == want), None)
    return r["tag_name"], r.get("published_at", ""), asset


def dashboard_ok(wait_s=40):
    end = time.time() + wait_s
    while time.time() < end:
        try:
            d = json.loads(get("http://127.0.0.1:8080/api/state", timeout=3, accept="application/json"))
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


def extract(tgz, out):
    """Unpack the release's watershed/ folder (nothing outside it)."""
    with tarfile.open(tgz) as tf:
        for m in tf.getmembers():
            parts = m.name.split("/", 1)
            if parts[0] != "watershed" or len(parts) < 2 or not parts[1]:
                continue
            rel = parts[1]
            if rel.startswith("/") or ".." in rel.split("/") or not (m.isfile() or m.isdir()):
                continue
            dest = out / rel
            if m.isdir():
                dest.mkdir(parents=True, exist_ok=True)
                continue
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(tf.extractfile(m).read())
            os.chmod(dest, 0o755 if m.mode & 0o111 else 0o644)


def main():
    force = "--force" in sys.argv
    (DATA / "update-request").unlink(missing_ok=True)   # "Install now" on the dashboard
    st = load_state()
    st["last_check"] = time.time()
    current = installed_version()
    try:
        tag, date, asset = latest_release()
    except Exception as e:
        st["status"] = f"couldn't check GitHub: {e}"
        save_state(st)
        log(st["status"])
        return 1
    version = tag.lstrip("v")
    if asset is None:
        st["status"] = f"{tag} has no package for this Pi ({pi_arch()})"
        save_state(st)
        log(st["status"])
        return 0
    if version == current and not force:
        st.update(status="up to date", latest=tag)
        save_state(st)
        log(f"up to date ({tag})")
        return 0
    if tag == st.get("failed_tag") and not force:
        st["status"] = f"{tag} failed to install, kept {current or 'the current version'}"
        save_state(st)
        log(f"{tag} failed before - waiting for a newer release")
        return 0

    log(f"updating {current or 'unversioned copy'} -> {tag}")
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        tgz = tmp / "pkg.tar.gz"
        tgz.write_bytes(get(asset["browser_download_url"], timeout=300, accept="application/octet-stream"))
        out = tmp / "watershed"
        out.mkdir()
        extract(tgz, out)
        if not (out / "install.sh").exists() or not (out / "watershed_base.py").exists():
            st["status"] = f"download of {tag} looked incomplete - not installed"
            save_state(st)
            log(st["status"])
            return 1

        # keep the running version so a bad update can be undone
        if PREV.exists():
            shutil.rmtree(PREV)
        if APP.exists():
            shutil.copytree(APP, PREV, symlinks=True)
        ok = run_install(out) and dashboard_ok()

    if ok:
        st.update(tag=tag, date=date, installed=time.time(), status="updated", latest=tag)
        st.pop("failed_tag", None)
        save_state(st)
        log(f"updated to {tag}")
        return 0

    log("update failed - putting the previous version back")
    if PREV.exists():
        shutil.rmtree(APP, ignore_errors=True)
        shutil.copytree(PREV, APP, symlinks=True)
        subprocess.run(["systemctl", "restart", "watershed.service"])
        subprocess.run(["systemctl", "restart", "watershed-tool.service"])
    st.update(status=f"update to {tag} failed, kept the previous version", failed_tag=tag)
    save_state(st)
    return 1


if __name__ == "__main__":
    if os.geteuid() != 0:
        sys.exit("run with sudo")
    DATA.mkdir(parents=True, exist_ok=True)
    sys.exit(main())
