package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// TestMain lets the test binary act as the daemon for the process-level startup test: the child re-executes itself with
// this variable set and parses only the arguments the test hands it.
func TestMain(m *testing.M) {
	if os.Getenv("TBDASH_TEST_RUN_DAEMON") == "1" {
		main()
		os.Exit(0)
	}
	os.Exit(m.Run())
}

// envWithout returns env without every entry of key.
func envWithout(env []string, key string) []string {
	kept := make([]string, 0, len(env))
	for _, kv := range env {
		if strings.HasPrefix(kv, key+"=") {
			continue
		}
		kept = append(kept, kv)
	}
	return kept
}

// TestStopOnStdinEOFFlagAloneStopsAtStartup runs the daemon with stdin at its end and only the command-line flag (the
// environment variable is removed): a flag read after parsing reaches the reader, so the daemon takes the startup stop and
// exits cleanly. Read before parsing it would ignore the flag, keep serving, and this test would time out.
func TestStopOnStdinEOFFlagAloneStopsAtStartup(t *testing.T) {
	dir := t.TempDir()
	cmd := exec.Command(os.Args[0],
		"-stop-on-stdin-eof",
		"-http-port", "0",
		"-udp-port", "0",
		"-fight-history-dir", filepath.Join(dir, "history"),
		"-activity-state-file", filepath.Join(dir, "activity.json"),
	)
	cmd.Env = append(
		envWithout(envWithout(os.Environ(), "TBDASH_STOP_ON_STDIN_EOF"), "TBDASH_READY_HANDLE"),
		"TBDASH_TEST_RUN_DAEMON=1",
		"ICON_CACHE_DIR="+filepath.Join(dir, "icons"),
	)
	cmd.Stdin = nil // the null device: stdin is at its end before the reader starts
	var out strings.Builder
	cmd.Stdout, cmd.Stderr = &out, &out
	if err := cmd.Start(); err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- cmd.Wait() }()
	select {
	case err := <-done:
		if err != nil {
			t.Fatalf("daemon exit: %v\n%s", err, out.String())
		}
	case <-time.After(30 * time.Second):
		_ = cmd.Process.Kill()
		<-done
		t.Fatalf("the daemon kept running with -stop-on-stdin-eof and stdin at its end\n%s", out.String())
	}
	if !strings.Contains(out.String(), "Stopping before ingestion") {
		t.Fatalf("the daemon did not take the startup stop:\n%s", out.String())
	}
}
