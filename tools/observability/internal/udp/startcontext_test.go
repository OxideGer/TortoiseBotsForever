package udp

import (
	"context"
	"errors"
	"net"
	"testing"
	"time"

	"tortoise-observability/internal/ringbuf"
	"tortoise-observability/internal/state"
)

// TestStartContextDoesNotOpenIngestionWhenCancelled pins the startup stop: a caller that is already stopping must get the
// cancellation back, no socket left open and no read loop running, so a daemon on its way out accepts no telemetry.
func TestStartContextDoesNotOpenIngestionWhenCancelled(t *testing.T) {
	probe, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 0})
	if err != nil {
		t.Fatal(err)
	}
	port := probe.LocalAddr().(*net.UDPAddr).Port
	if err := probe.Close(); err != nil {
		t.Fatal(err)
	}

	l := NewListener("127.0.0.1", port, state.New(state.Config{RosterTTL: 30 * time.Second}, ringbuf.New(16)), testMetrics, nil, &recordingHub{})
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	if err := l.StartContext(ctx); !errors.Is(err, context.Canceled) {
		t.Fatalf("StartContext = %v, want context.Canceled", err)
	}
	if l.conn != nil {
		t.Fatal("a cancelled start kept the socket")
	}
	again, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port})
	if err != nil {
		t.Fatalf("the cancelled start left the port bound: %v", err)
	}
	_ = again.Close()
}

// TestStartContextRunsNormallyWithoutAStop keeps the ordinary path: a live context opens ingestion like Start does.
func TestStartContextRunsNormallyWithoutAStop(t *testing.T) {
	l, _, _ := newTestListener()
	if err := l.StartContext(context.Background()); err != nil {
		t.Fatalf("StartContext: %v", err)
	}
	t.Cleanup(l.Stop)
	if l.conn == nil {
		t.Fatal("a live context did not open the socket")
	}
}
