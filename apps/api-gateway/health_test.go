package main

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"testing"
)

func newStub(t *testing.T, status int) *httptest.Server {
	t.Helper()
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, _ *http.Request) {
		w.WriteHeader(status)
	}))
	t.Cleanup(srv.Close)
	return srv
}

func decodeHealth(t *testing.T, rec *httptest.ResponseRecorder) healthResponse {
	t.Helper()
	var resp healthResponse
	if err := json.NewDecoder(rec.Body).Decode(&resp); err != nil {
		t.Fatalf("decode: %v", err)
	}
	return resp
}

func TestHealthAggregatesUpstreams(t *testing.T) {
	cfg := config{CoreURL: newStub(t, http.StatusOK).URL, AgentURL: newStub(t, http.StatusOK).URL}

	rec := httptest.NewRecorder()
	healthHandler(healthClient(), cfg)(rec, httptest.NewRequest(http.MethodGet, "/healthz", nil))

	if rec.Code != http.StatusOK {
		t.Fatalf("code = %d, want 200", rec.Code)
	}
	resp := decodeHealth(t, rec)
	if resp.Status != "ok" || resp.Core != "ok" || resp.Agent != "ok" {
		t.Fatalf("resp = %+v", resp)
	}
}

func TestHealthDegradedWhenUpstreamFails(t *testing.T) {
	cfg := config{CoreURL: newStub(t, http.StatusInternalServerError).URL, AgentURL: newStub(t, http.StatusOK).URL}

	rec := httptest.NewRecorder()
	healthHandler(healthClient(), cfg)(rec, httptest.NewRequest(http.MethodGet, "/healthz", nil))

	if rec.Code != http.StatusServiceUnavailable {
		t.Fatalf("code = %d, want 503", rec.Code)
	}
	resp := decodeHealth(t, rec)
	if resp.Status != "degraded" || resp.Core != "unavailable" {
		t.Fatalf("resp = %+v", resp)
	}
}

func TestHealthUnreachableUpstream(t *testing.T) {
	cfg := config{CoreURL: "http://127.0.0.1:1", AgentURL: "http://127.0.0.1:1"}

	rec := httptest.NewRecorder()
	healthHandler(healthClient(), cfg)(rec, httptest.NewRequest(http.MethodGet, "/healthz", nil))

	if rec.Code != http.StatusServiceUnavailable {
		t.Fatalf("code = %d, want 503", rec.Code)
	}
}

func TestHealthRejectsNonGet(t *testing.T) {
	cfg := config{CoreURL: "http://127.0.0.1:1", AgentURL: "http://127.0.0.1:1"}

	rec := httptest.NewRecorder()
	healthHandler(healthClient(), cfg)(rec, httptest.NewRequest(http.MethodPost, "/healthz", nil))

	if rec.Code != http.StatusMethodNotAllowed {
		t.Fatalf("code = %d, want 405", rec.Code)
	}
}

func TestLoadConfigDefaults(t *testing.T) {
	t.Setenv("GATEWAY_LISTEN", "")
	t.Setenv("GATEWAY_CORE_URL", "")
	t.Setenv("GATEWAY_AGENT_URL", "")

	cfg := loadConfig()
	if cfg.Listen != "127.0.0.1:8080" {
		t.Fatalf("Listen = %q", cfg.Listen)
	}
	if cfg.CoreURL != "http://127.0.0.1:8081" {
		t.Fatalf("CoreURL = %q", cfg.CoreURL)
	}
	if cfg.AgentURL != "http://127.0.0.1:8082" {
		t.Fatalf("AgentURL = %q", cfg.AgentURL)
	}
}
