//go:build !windows

package main

// Linux build: runs on the Raspberry Pi base station (as a service, shown in
// a Chromium app window) and for development against a simulated node on a
// pty. Extra port paths can be supplied in WATERSHED_PORTS (comma separated).

import (
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"sort"
	"strings"
	"syscall"
	"time"
)

type unixPort struct{ f *os.File }

func openPort(name string) (Port, error) {
	exec.Command("stty", "-F", name, "115200", "raw", "-echo", "-hupcl").Run()
	f, err := os.OpenFile(name, os.O_RDWR|syscall.O_NOCTTY|syscall.O_NONBLOCK, 0)
	if err != nil {
		return nil, fmt.Errorf("open %s: %v", name, err)
	}
	return &unixPort{f}, nil
}

func (p *unixPort) Read(b []byte) (int, error) {
	p.f.SetReadDeadline(time.Now().Add(200 * time.Millisecond))
	n, err := p.f.Read(b)
	if err != nil && errors.Is(err, os.ErrDeadlineExceeded) {
		return n, nil
	}
	return n, err
}
func (p *unixPort) Write(b []byte) (int, error) { return p.f.Write(b) }
func (p *unixPort) Close() error                { return p.f.Close() }

func listPorts() []PortInfo {
	var names []string
	for _, g := range []string{"/dev/ttyUSB*", "/dev/ttyACM*"} {
		m, _ := filepath.Glob(g)
		names = append(names, m...)
	}
	if extra := os.Getenv("WATERSHED_PORTS"); extra != "" {
		for _, e := range strings.Split(extra, ",") {
			if _, err := os.Stat(e); err == nil {
				names = append(names, e)
			}
		}
	}
	sort.Strings(names)
	var out []PortInfo
	for _, n := range names {
		pi := PortInfo{Name: n, Desc: "serial device"}
		usbInfoSysfs(&pi)
		classify(&pi)
		if strings.Contains(n, "pts") {
			pi.Likely = true
		}
		out = append(out, pi)
	}
	return out
}

// usbInfoSysfs fills in the USB vendor/product of /dev/ttyUSBn from sysfs
func usbInfoSysfs(p *PortInfo) {
	dev, err := filepath.EvalSymlinks("/sys/class/tty/" + filepath.Base(p.Name) + "/device")
	if err != nil {
		return
	}
	for d := dev; d != "/" && d != "."; d = filepath.Dir(d) {
		vid, e1 := os.ReadFile(filepath.Join(d, "idVendor"))
		pid, e2 := os.ReadFile(filepath.Join(d, "idProduct"))
		if e1 != nil || e2 != nil {
			continue
		}
		p.VID = strings.ToUpper(strings.TrimSpace(string(vid)))
		p.PID = strings.ToUpper(strings.TrimSpace(string(pid)))
		if prod, err := os.ReadFile(filepath.Join(d, "product")); err == nil {
			p.Desc = strings.TrimSpace(string(prod))
		}
		if drv, err := filepath.EvalSymlinks(dev + "/driver"); err == nil {
			p.Device = filepath.Base(drv)
		}
		return
	}
}

// esptool on Linux: the system's (apt install esptool) or pip's
func systemEsptool() string {
	for _, n := range []string{"esptool", "esptool.py"} {
		if p, err := exec.LookPath(n); err == nil {
			return p
		}
	}
	return ""
}

func openWindow(url string) {
	for _, b := range []string{"chromium", "chromium-browser"} {
		if p, err := exec.LookPath(b); err == nil {
			home, _ := os.UserHomeDir()
			exec.Command(p, "--app="+url, "--user-data-dir="+filepath.Join(home, ".config", "watershed-tool"),
				"--class=WatershedTool", "--window-size=1280,860", "--no-first-run").Start()
			return
		}
	}
	exec.Command("xdg-open", url).Start()
}
func openFolder(path string) { exec.Command("xdg-open", path).Start() }

func hideWindow(c *exec.Cmd) {}

func revealFile(path string) { openFolder(filepath.Dir(path)) }

func showMessage(title, text string) { fmt.Println(title + ": " + text) }

func ensureShortcuts(a *App) {}

func missingDrivers() []string { return nil }
