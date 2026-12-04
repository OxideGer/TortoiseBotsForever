//go:build unix

package mapart

import (
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"syscall"
	"testing"
	"time"
)

// A FIFO named like a listed picture is refused before the open, so the route answers 404 instead of blocking on
// a read that has no writer.
func TestMapArtImageRefusesFIFO(t *testing.T) {
	dir := t.TempDir()
	writeManifest(t, dir, "0.json", oneTile("fifo.png", 0, 0, 1, 1), "fifo.png")
	path := filepath.Join(dir, "fifo.png")
	if err := os.Remove(path); err != nil {
		t.Fatal(err)
	}
	if err := syscall.Mkfifo(path, 0o600); err != nil {
		t.Skipf("cannot make a FIFO here: %v", err)
	}
	d := newDir(t, dir)
	done := make(chan int, 1)
	go func() {
		rec := httptest.NewRecorder()
		d.HandleImage(rec, httptest.NewRequest(http.MethodGet, ImagePrefix+"0/fifo.png", nil))
		done <- rec.Code
	}()
	select {
	case code := <-done:
		if code != http.StatusNotFound {
			t.Fatalf("FIFO = %d, want 404", code)
		}
	case <-time.After(2 * time.Second):
		t.Fatal("the request hung on a FIFO named like a picture")
	}
}
