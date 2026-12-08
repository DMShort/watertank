package main

// Writes Windows shortcut (.lnk) files directly, following Microsoft's
// [MS-SHLLINK] format. This replaces the old approach of running PowerShell
// with WScript.Shell, which Microsoft Defender treats as malware behaviour.

import (
	"bytes"
	"encoding/binary"
	"os"
	"syscall"
	"unicode/utf16"
	"unsafe"
)

var (
	shell32              = syscall.NewLazyDLL("shell32.dll")
	procSHGetFolderPathW = shell32.NewProc("SHGetFolderPathW")
)

const (
	csidlPrograms         = 0x0002 // Start Menu\Programs
	csidlDesktopDirectory = 0x0010 // the real Desktop folder (follows OneDrive redirection)
)

// shellFolder returns a user shell folder such as the Desktop
func shellFolder(csidl int) string {
	buf := make([]uint16, 260)
	r, _, _ := procSHGetFolderPathW.Call(0, uintptr(csidl), 0, 0, uintptr(unsafe.Pointer(&buf[0])))
	if r != 0 {
		return ""
	}
	return syscall.UTF16ToString(buf)
}

func utf16z(s string) []byte {
	u := utf16.Encode([]rune(s))
	b := make([]byte, 2*len(u)+2)
	for i, c := range u {
		binary.LittleEndian.PutUint16(b[2*i:], c)
	}
	return b
}

// buildShortcut returns the bytes of a .lnk that opens target
func buildShortcut(target, workDir, icon, desc string) []byte {
	le := binary.LittleEndian
	var out bytes.Buffer
	w := func(v any) { binary.Write(&out, le, v) }

	const (
		hasLinkInfo     = 0x02
		hasName         = 0x04
		hasWorkingDir   = 0x10
		hasIconLocation = 0x40
		isUnicode       = 0x80
	)
	flags := uint32(hasLinkInfo | hasWorkingDir | isUnicode)
	if desc != "" {
		flags |= hasName
	}
	if icon != "" {
		flags |= hasIconLocation
	}

	// ShellLinkHeader (76 bytes)
	w(uint32(0x4C))
	w([16]byte{0x01, 0x14, 0x02, 0x00, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46}) // CLSID 00021401-0000-0000-C000-000000000046
	w(flags)
	w(uint32(0x20)) // FILE_ATTRIBUTE_ARCHIVE
	w([3]uint64{})  // creation, access, write times
	w(uint32(0))    // file size
	w(int32(0))     // icon index
	w(uint32(1))    // SW_SHOWNORMAL
	w(uint16(0))    // no hotkey
	w([10]byte{})   // reserved

	// LinkInfo: the target's local path (ANSI and Unicode versions)
	const hdr = 0x24
	volume := []byte{0x11, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0x10, 0, 0, 0, 0} // size 17, DRIVE_FIXED, serial 0, empty label
	ansi := make([]byte, 0, len(target)+1)
	for _, r := range target {
		if r < 0x80 {
			ansi = append(ansi, byte(r))
		} else {
			ansi = append(ansi, '?')
		}
	}
	ansi = append(ansi, 0)
	uni := utf16z(target)
	volOff := hdr
	baseOff := volOff + len(volume)
	suffixOff := baseOff + len(ansi)
	baseUniOff := suffixOff + 1
	if baseUniOff%2 == 1 { // keep the UTF-16 strings 2-byte aligned
		baseUniOff++
	}
	suffixUniOff := baseUniOff + len(uni)
	size := suffixUniOff + 2
	w(uint32(size))
	w(uint32(hdr))
	w(uint32(1)) // VolumeIDAndLocalBasePath
	w(uint32(volOff))
	w(uint32(baseOff))
	w(uint32(0)) // no network path
	w(uint32(suffixOff))
	w(uint32(baseUniOff))
	w(uint32(suffixUniOff))
	out.Write(volume)
	out.Write(ansi)
	out.WriteByte(0) // empty common path suffix
	for out.Len()-76 < baseUniOff {
		out.WriteByte(0)
	}
	out.Write(uni)
	out.Write([]byte{0, 0}) // empty Unicode suffix

	// StringData, in the order the format requires
	str := func(s string) {
		u := utf16.Encode([]rune(s))
		w(uint16(len(u)))
		w(u)
	}
	if desc != "" {
		str(desc)
	}
	str(workDir)
	if icon != "" {
		str(icon)
	}

	w(uint32(0)) // TerminalBlock
	return out.Bytes()
}

// writeShortcut saves a .lnk, replacing any existing one
func writeShortcut(lnk, target, workDir, icon, desc string) error {
	tmp := lnk + ".tmp"
	if err := os.WriteFile(tmp, buildShortcut(target, workDir, icon, desc), 0o644); err != nil {
		return err
	}
	if err := os.Rename(tmp, lnk); err != nil {
		os.Remove(tmp)
		return err
	}
	return nil
}

// shortcutDirs: where the tool puts its shortcuts
func shortcutDirs() []string {
	var dirs []string
	for _, c := range []int{csidlDesktopDirectory, csidlPrograms} {
		if d := shellFolder(c); d != "" {
			dirs = append(dirs, d)
		}
	}
	return dirs
}
