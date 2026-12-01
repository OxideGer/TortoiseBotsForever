package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestIconCacheDirIsCreatedPrivate(t *testing.T) {
	dir := filepath.Join(t.TempDir(), "icons")
	t.Setenv("ICON_CACHE_DIR", dir)
	if got := iconCacheDir(); got != dir {
		t.Fatalf("iconCacheDir() = %q, want %q", got, dir)
	}
	info, err := os.Stat(dir)
	if err != nil {
		t.Fatal(err)
	}
	if perm := info.Mode().Perm(); perm != 0700 {
		t.Fatalf("cache dir mode = %o, want 700", perm)
	}
}

func TestIconCacheDirRefusesSymlink(t *testing.T) {
	root := t.TempDir()
	real := filepath.Join(root, "real")
	if err := os.Mkdir(real, 0700); err != nil {
		t.Fatal(err)
	}
	link := filepath.Join(root, "icons")
	if err := os.Symlink(real, link); err != nil {
		t.Skipf("symlinks unavailable: %v", err)
	}
	t.Setenv("ICON_CACHE_DIR", link)
	if got := iconCacheDir(); got != "" {
		t.Fatalf("iconCacheDir() followed a symlink: %q", got)
	}
}

func TestIconFileSymlinkIsNeitherReadNorWritten(t *testing.T) {
	dir := t.TempDir()
	target := filepath.Join(dir, "victim")
	if err := os.WriteFile(target, []byte("keep"), 0600); err != nil {
		t.Fatal(err)
	}
	link := filepath.Join(dir, "spell.jpg")
	if err := os.Symlink(target, link); err != nil {
		t.Skipf("symlinks unavailable: %v", err)
	}
	if iconFileIsRegular(link) {
		t.Fatal("a symlink was accepted as a cached icon")
	}
	if writeIconFile(dir, "spell", []byte("replaced")) {
		t.Fatal("writeIconFile wrote through a symlink")
	}
	if data, err := os.ReadFile(target); err != nil || string(data) != "keep" {
		t.Fatalf("the link target changed: %q, %v", data, err)
	}
}

func TestWriteIconFileReplacesWithoutLeftovers(t *testing.T) {
	dir := t.TempDir()
	if !writeIconFile(dir, "spell", []byte("first")) {
		t.Fatal("first write failed")
	}
	if !writeIconFile(dir, "spell", []byte("second")) {
		t.Fatal("second write failed")
	}
	info, err := os.Lstat(filepath.Join(dir, "spell.jpg"))
	if err != nil {
		t.Fatal(err)
	}
	if !info.Mode().IsRegular() {
		t.Fatal("cached icon is not a regular file")
	}
	if data, err := os.ReadFile(filepath.Join(dir, "spell.jpg")); err != nil || string(data) != "second" {
		t.Fatalf("content = %q, %v", data, err)
	}
	entries, err := os.ReadDir(dir)
	if err != nil {
		t.Fatal(err)
	}
	for _, entry := range entries {
		if strings.HasSuffix(entry.Name(), ".tmp") {
			t.Fatalf("temporary file left behind: %s", entry.Name())
		}
	}
}
