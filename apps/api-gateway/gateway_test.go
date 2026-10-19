package main

import (
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

const testOrigin = "http://localhost:5173"

func startStub(t *testing.T, handler http.HandlerFunc) *httptest.Server {
	t.Helper()
	srv := httptest.NewServer(handler)
	t.Cleanup(srv.Close)
	return srv
}

func newTestApp(t *testing.T, core, agent *httptest.Server) *app {
	t.Helper()
	cfg := config{CoreURL: core.URL, AgentURL: agent.URL, AllowedOrigins: []string{testOrigin}}
	return newApp(cfg)
}

func emptyAgent(t *testing.T) *httptest.Server {
	return startStub(t, func(w http.ResponseWriter, _ *http.Request) { w.WriteHeader(http.StatusNotFound) })
}

// authedRequest 构造带会话/CSRF/Origin 的通过写校验的请求。
func authedRequest(method, target string, body io.Reader) *http.Request {
	req := httptest.NewRequest(method, target, body)
	req.AddCookie(&http.Cookie{Name: sessionCookieName, Value: "sess-1"})
	req.AddCookie(&http.Cookie{Name: csrfCookieName, Value: "csrf-1"})
	req.Header.Set(csrfHeaderName, "csrf-1")
	req.Header.Set("Origin", testOrigin)
	if body != nil {
		req.Header.Set("Content-Type", "application/json")
	}
	return req
}

func decodeProblem(t *testing.T, rec *httptest.ResponseRecorder) problemBody {
	t.Helper()
	var body problemBody
	if err := json.Unmarshal(rec.Body.Bytes(), &body); err != nil {
		t.Fatalf("problem decode: %v (body=%q)", err, rec.Body.String())
	}
	return body
}

func TestCSRFRejection(t *testing.T) {
	core := startStub(t, func(w http.ResponseWriter, _ *http.Request) { w.WriteHeader(http.StatusCreated) })
	a := newTestApp(t, core, emptyAgent(t))

	cases := []struct {
		name   string
		mutate func(r *http.Request)
	}{
		{"missing csrf cookie", func(r *http.Request) {
			r.Header.Del(csrfHeaderName)
			r.Header.Set(csrfHeaderName, "x")
		}},
		{"missing csrf header", func(r *http.Request) { r.Header.Del(csrfHeaderName) }},
		{"mismatched csrf", func(r *http.Request) { r.Header.Set(csrfHeaderName, "other") }},
		{"origin not allowed", func(r *http.Request) { r.Header.Set("Origin", "http://evil.example") }},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			req := authedRequest(http.MethodPost, "/v1/conversations", strings.NewReader(`{"title":null}`))
			tc.mutate(req)
			rec := httptest.NewRecorder()
			a.routes().ServeHTTP(rec, req)
			if rec.Code != http.StatusForbidden {
				t.Fatalf("code = %d, want 403", rec.Code)
			}
			if problem := decodeProblem(t, rec); problem.Code != "FORBIDDEN" || problem.RequestID == "" {
				t.Fatalf("problem = %+v", problem)
			}
		})
	}
}

func TestLoginSetsCookiesAndStripsTokens(t *testing.T) {
	core := startStub(t, func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/internal/v1/auth/login" {
			w.WriteHeader(http.StatusNotFound)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		_, _ = w.Write([]byte(`{"principal":{"id":"u1","username":"alice"},"session_token":"sess-1","csrf_token":"csrf-1"}`))
	})
	a := newTestApp(t, core, emptyAgent(t))

	req := httptest.NewRequest(http.MethodPost, "/v1/auth/login", strings.NewReader(`{"identifier":"alice","password":"secret"}`))
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, req)

	if rec.Code != http.StatusOK {
		t.Fatalf("code = %d, body=%s", rec.Code, rec.Body.String())
	}
	if strings.Contains(rec.Body.String(), "session_token") || strings.Contains(rec.Body.String(), "csrf_token") {
		t.Fatalf("tokens leaked: %s", rec.Body.String())
	}
	var principal map[string]any
	if err := json.Unmarshal(rec.Body.Bytes(), &principal); err != nil || principal["id"] != "u1" {
		t.Fatalf("principal = %v err=%v", principal, err)
	}
	cookies := rec.Result().Cookies()
	if len(cookies) != 2 {
		t.Fatalf("cookies = %v", cookies)
	}
	for _, cookie := range cookies {
		if !cookie.Secure || cookie.Path != "/" {
			t.Fatalf("cookie attributes = %+v", cookie)
		}
		if cookie.Name == sessionCookieName && !cookie.HttpOnly {
			t.Fatal("session cookie must be HttpOnly")
		}
	}
}

func TestLoginRateLimited(t *testing.T) {
	core := startStub(t, func(w http.ResponseWriter, _ *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusUnauthorized)
		_, _ = w.Write([]byte(`{"type":"about:blank","title":"x","status":401,"code":"AUTH_INVALID_CREDENTIALS","request_id":"r"}`))
	})
	a := newTestApp(t, core, emptyAgent(t))

	last := 0
	for i := 0; i < 11; i++ {
		req := httptest.NewRequest(http.MethodPost, "/v1/auth/login", strings.NewReader(`{"identifier":"alice","password":"bad"}`))
		rec := httptest.NewRecorder()
		a.routes().ServeHTTP(rec, req)
		last = rec.Code
		if i < 10 && rec.Code != http.StatusUnauthorized {
			t.Fatalf("attempt %d code = %d, want 401", i+1, rec.Code)
		}
	}
	if last != http.StatusTooManyRequests {
		t.Fatalf("11th code = %d, want 429", last)
	}
}

func TestRequestIDEchoAndRegenerate(t *testing.T) {
	core := startStub(t, func(w http.ResponseWriter, _ *http.Request) { w.WriteHeader(http.StatusOK) })
	a := newTestApp(t, core, emptyAgent(t))

	req := httptest.NewRequest(http.MethodGet, "/v1/auth/me", nil)
	req.Header.Set(requestIDHeader, "rid-123")
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, req)
	if got := rec.Header().Get(requestIDHeader); got != "rid-123" {
		t.Fatalf("request id = %q", got)
	}

	req = httptest.NewRequest(http.MethodGet, "/v1/auth/me", nil)
	req.Header.Set(requestIDHeader, "bad id with spaces")
	rec = httptest.NewRecorder()
	a.routes().ServeHTTP(rec, req)
	got := rec.Header().Get(requestIDHeader)
	if got == "" || got == "bad id with spaces" {
		t.Fatalf("regenerated request id = %q", got)
	}
}

func TestLoadConfigOrigins(t *testing.T) {
	t.Setenv("GATEWAY_ALLOWED_ORIGINS", " http://a.example , http://b.example ,")
	cfg := loadConfig()
	if len(cfg.AllowedOrigins) != 2 || cfg.AllowedOrigins[0] != "http://a.example" || cfg.AllowedOrigins[1] != "http://b.example" {
		t.Fatalf("origins = %v", cfg.AllowedOrigins)
	}
}

func sseFrames(t *testing.T, body string) []envelope {
	t.Helper()
	var frames []envelope
	for _, block := range strings.Split(body, "\n\n") {
		block = strings.TrimSpace(block)
		if block == "" || strings.HasPrefix(block, ":") {
			continue
		}
		var frame envelope
		for _, line := range strings.Split(block, "\n") {
			if data, ok := strings.CutPrefix(line, "data: "); ok {
				if err := json.Unmarshal([]byte(data), &frame); err != nil {
					t.Fatalf("frame decode: %v (%q)", err, data)
				}
			}
		}
		if frame.Type == "" {
			t.Fatalf("frame without type: %q", block)
		}
		frames = append(frames, frame)
	}
	return frames
}

func frameData[T any](t *testing.T, frame envelope) T {
	t.Helper()
	var out T
	if err := json.Unmarshal(frame.Data, &out); err != nil {
		t.Fatalf("data decode: %v", err)
	}
	return out
}
