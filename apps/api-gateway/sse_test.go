package main

import (
	"bufio"
	"context"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

type sseStubCore struct {
	mu                sync.Mutex
	authorizeCode     int
	authorizeBody     string
	finalizeCalls     []finalizeRequest
	finalizeMessageID string
}

func (s *sseStubCore) handler() http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		switch {
		case strings.HasSuffix(r.URL.Path, "/authorize"):
			s.mu.Lock()
			code := s.authorizeCode
			body := s.authorizeBody
			s.mu.Unlock()
			if code == 0 {
				code = http.StatusOK
			}
			w.Header().Set("Content-Type", "application/json")
			w.WriteHeader(code)
			_, _ = w.Write([]byte(body))
		case strings.HasSuffix(r.URL.Path, "/finalize"):
			var req finalizeRequest
			_ = json.NewDecoder(r.Body).Decode(&req)
			s.mu.Lock()
			s.finalizeCalls = append(s.finalizeCalls, req)
			messageID := s.finalizeMessageID
			s.mu.Unlock()
			resp := map[string]any{"status": "terminal"}
			if req.Outcome == "completed" {
				resp["message_id"] = messageID
			}
			w.Header().Set("Content-Type", "application/json")
			_ = json.NewEncoder(w).Encode(resp)
		case strings.HasSuffix(r.URL.Path, "/cancel"):
			w.WriteHeader(http.StatusAccepted)
		default:
			w.WriteHeader(http.StatusNotFound)
		}
	}
}

func (s *sseStubCore) finalizes() []finalizeRequest {
	s.mu.Lock()
	defer s.mu.Unlock()
	return append([]finalizeRequest(nil), s.finalizeCalls...)
}

func envelopeText(t *testing.T, eventID, runID, kind string, data map[string]any) string {
	t.Helper()
	payload, err := json.Marshal(map[string]any{
		"event_id":    eventID,
		"run_id":      runID,
		"request_id":  "req-1",
		"occurred_at": "2026-01-01T00:00:00.000Z",
		"type":        kind,
		"data":        data,
	})
	if err != nil {
		t.Fatalf("marshal: %v", err)
	}
	return "event: " + kind + "\ndata: " + string(payload)
}

// agentSSEStub 提供事件流与取消端点；hits/cancelHits 记录调用次数。
func agentSSEStub(t *testing.T, frames []string, hits, cancelHits *int32) *httptest.Server {
	t.Helper()
	return startStub(t, func(w http.ResponseWriter, r *http.Request) {
		switch {
		case strings.HasSuffix(r.URL.Path, "/cancel"):
			increment(cancelHits)
			w.WriteHeader(http.StatusAccepted)
		case strings.HasSuffix(r.URL.Path, "/events"):
			increment(hits)
			w.Header().Set("Content-Type", "text/event-stream")
			flusher, _ := w.(http.Flusher)
			for _, frame := range frames {
				_, _ = io.WriteString(w, frame+"\n\n")
				if flusher != nil {
					flusher.Flush()
				}
			}
		default:
			w.WriteHeader(http.StatusNotFound)
		}
	})
}

func increment(counter *int32) {
	if counter != nil {
		atomic.AddInt32(counter, 1)
	}
}

func count(counter *int32) int32 {
	if counter == nil {
		return 0
	}
	return atomic.LoadInt32(counter)
}

func sseRequest(target string) *http.Request {
	req := httptest.NewRequest(http.MethodGet, target, nil)
	req.AddCookie(&http.Cookie{Name: sessionCookieName, Value: "sess-1"})
	return req
}

func TestSSETranslatesCompletedAfterPersist(t *testing.T) {
	core := &sseStubCore{
		authorizeBody:     `{"status":"running","request_id":"req-1"}`,
		finalizeMessageID: "msg-9",
	}
	coreSrv := startStub(t, core.handler())
	hits := int32(0)
	agentSrv := agentSSEStub(t, []string{
		envelopeText(t, "e1", "run-1", "run.started", map[string]any{"status": "running"}),
		envelopeText(t, "e2", "run-1", "message.delta", map[string]any{"text": "你好"}),
		envelopeText(t, "e3", "run-1", "run.result", map[string]any{"status": "completed", "content": "你好"}),
	}, &hits, nil)

	a := newTestApp(t, coreSrv, agentSrv)
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, sseRequest("/v1/runs/run-1/events"))

	if rec.Code != http.StatusOK {
		t.Fatalf("code = %d body=%s", rec.Code, rec.Body.String())
	}
	frames := sseFrames(t, rec.Body.String())
	if len(frames) != 3 {
		t.Fatalf("frames = %d: %s", len(frames), rec.Body.String())
	}
	if frames[0].Type != "run.started" || frames[1].Type != "message.delta" || frames[2].Type != "run.completed" {
		t.Fatalf("types = %s %s %s", frames[0].Type, frames[1].Type, frames[2].Type)
	}
	completed := frameData[struct {
		MessageID string `json:"message_id"`
	}](t, frames[2])
	if completed.MessageID != "msg-9" {
		t.Fatalf("message_id = %q", completed.MessageID)
	}
	delta := frameData[struct {
		Text string `json:"text"`
	}](t, frames[1])
	if delta.Text != "你好" {
		t.Fatalf("delta = %q", delta.Text)
	}
	finals := core.finalizes()
	if len(finals) != 1 || finals[0].Outcome != "completed" || finals[0].Content != "你好" {
		t.Fatalf("finalizes = %+v", finals)
	}
	if count(&hits) != 1 {
		t.Fatalf("agent hits = %d", count(&hits))
	}
}

func TestSSETerminalSynthesis(t *testing.T) {
	cases := []struct {
		name  string
		body  string
		want  string
		check func(t *testing.T, frame envelope)
	}{
		{"completed", `{"status":"completed","request_id":"req-1","message_id":"msg-5"}`, "run.completed", func(t *testing.T, frame envelope) {
			data := frameData[struct {
				MessageID string `json:"message_id"`
			}](t, frame)
			if data.MessageID != "msg-5" {
				t.Fatalf("message_id = %q", data.MessageID)
			}
		}},
		{"failed", `{"status":"failed","request_id":"req-1","error_code":"MODEL_TIMEOUT"}`, "run.failed", func(t *testing.T, frame envelope) {
			data := frameData[struct {
				Error struct {
					Code string `json:"code"`
				} `json:"error"`
			}](t, frame)
			if data.Error.Code != "MODEL_TIMEOUT" {
				t.Fatalf("code = %q", data.Error.Code)
			}
		}},
		{"cancelled", `{"status":"cancelled","request_id":"req-1"}`, "run.cancelled", func(t *testing.T, frame envelope) {
			data := frameData[struct {
				Reason string `json:"reason"`
			}](t, frame)
			if data.Reason != "already_terminal" {
				t.Fatalf("reason = %q", data.Reason)
			}
		}},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			core := &sseStubCore{authorizeBody: tc.body}
			coreSrv := startStub(t, core.handler())
			hits := int32(0)
			agentSrv := agentSSEStub(t, nil, &hits, nil)

			a := newTestApp(t, coreSrv, agentSrv)
			rec := httptest.NewRecorder()
			a.routes().ServeHTTP(rec, sseRequest("/v1/runs/run-1/events"))

			if rec.Code != http.StatusOK {
				t.Fatalf("code = %d", rec.Code)
			}
			frames := sseFrames(t, rec.Body.String())
			if len(frames) != 1 || frames[0].Type != tc.want {
				t.Fatalf("frames = %+v", frames)
			}
			tc.check(t, frames[0])
			if count(&hits) != 0 {
				t.Fatalf("agent must not be contacted, hits = %d", count(&hits))
			}
			if len(core.finalizes()) != 0 {
				t.Fatalf("terminal run must not be finalized again")
			}
		})
	}
}

func TestSSEAuthorizePassThrough(t *testing.T) {
	core := &sseStubCore{
		authorizeCode: http.StatusNotFound,
		authorizeBody: `{"type":"about:blank","title":"Run not found","status":404,"code":"RUN_NOT_FOUND","request_id":"req-1"}`,
	}
	coreSrv := startStub(t, core.handler())
	agentSrv := agentSSEStub(t, nil, nil, nil)

	a := newTestApp(t, coreSrv, agentSrv)
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, sseRequest("/v1/runs/run-x/events"))

	if rec.Code != http.StatusNotFound {
		t.Fatalf("code = %d", rec.Code)
	}
	if problem := decodeProblem(t, rec); problem.Code != "RUN_NOT_FOUND" {
		t.Fatalf("problem = %+v", problem)
	}
}

func TestSSEUnknownEventTypeFails(t *testing.T) {
	core := &sseStubCore{authorizeBody: `{"status":"running","request_id":"req-1"}`}
	coreSrv := startStub(t, core.handler())
	cancelHits := int32(0)
	agentSrv := agentSSEStub(t, []string{
		envelopeText(t, "e1", "run-1", "run.started", map[string]any{"status": "running"}),
		envelopeText(t, "e2", "run-1", "log.line", map[string]any{"text": "x"}),
	}, nil, &cancelHits)

	a := newTestApp(t, coreSrv, agentSrv)
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, sseRequest("/v1/runs/run-1/events"))

	frames := sseFrames(t, rec.Body.String())
	if len(frames) != 2 || frames[1].Type != "run.failed" {
		t.Fatalf("frames = %+v", frames)
	}
	data := frameData[struct {
		Error struct {
			Code string `json:"code"`
		} `json:"error"`
	}](t, frames[1])
	if data.Error.Code != "INTERNAL" {
		t.Fatalf("code = %q", data.Error.Code)
	}
	finals := core.finalizes()
	if len(finals) != 1 || finals[0].Outcome != "failed" || finals[0].ErrorCode != "INTERNAL" {
		t.Fatalf("finalizes = %+v", finals)
	}
	if count(&cancelHits) == 0 {
		t.Fatal("agent cancel not called")
	}
}

func TestSSEUpstreamEndsWithoutTerminal(t *testing.T) {
	core := &sseStubCore{authorizeBody: `{"status":"running","request_id":"req-1"}`}
	coreSrv := startStub(t, core.handler())
	agentSrv := agentSSEStub(t, []string{
		envelopeText(t, "e1", "run-1", "run.started", map[string]any{"status": "running"}),
	}, nil, nil)

	a := newTestApp(t, coreSrv, agentSrv)
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, sseRequest("/v1/runs/run-1/events"))

	frames := sseFrames(t, rec.Body.String())
	if len(frames) != 2 || frames[1].Type != "run.failed" {
		t.Fatalf("frames = %+v", frames)
	}
	data := frameData[struct {
		Error struct {
			Code string `json:"code"`
		} `json:"error"`
	}](t, frames[1])
	if data.Error.Code != "UPSTREAM_TIMEOUT" {
		t.Fatalf("code = %q", data.Error.Code)
	}
	finals := core.finalizes()
	if len(finals) != 1 || finals[0].Outcome != "failed" || finals[0].ErrorCode != "UPSTREAM_TIMEOUT" {
		t.Fatalf("finalizes = %+v", finals)
	}
}

func TestSSEFirstEventTimeoutIgnoresComments(t *testing.T) {
	firstEventTimeout, idleTimeout := sseFirstEventTimeout, sseIdleTimeout
	sseFirstEventTimeout = 25 * time.Millisecond
	sseIdleTimeout = 250 * time.Millisecond
	defer func() {
		sseFirstEventTimeout, sseIdleTimeout = firstEventTimeout, idleTimeout
	}()

	core := &sseStubCore{authorizeBody: `{"status":"running","request_id":"req-1"}`}
	coreSrv := startStub(t, core.handler())
	cancelHits := int32(0)
	agentSrv := startStub(t, func(w http.ResponseWriter, r *http.Request) {
		switch {
		case strings.HasSuffix(r.URL.Path, "/cancel"):
			increment(&cancelHits)
			w.WriteHeader(http.StatusAccepted)
		case strings.HasSuffix(r.URL.Path, "/events"):
			w.Header().Set("Content-Type", "text/event-stream")
			w.WriteHeader(http.StatusOK)
			if flusher, ok := w.(http.Flusher); ok {
				flusher.Flush()
			}
			_, _ = io.WriteString(w, ": ping\n\n")
			if flusher, ok := w.(http.Flusher); ok {
				flusher.Flush()
			}
			<-r.Context().Done()
		default:
			w.WriteHeader(http.StatusNotFound)
		}
	})

	a := newTestApp(t, coreSrv, agentSrv)
	rec := httptest.NewRecorder()
	start := time.Now()
	a.routes().ServeHTTP(rec, sseRequest("/v1/runs/run-1/events"))
	elapsed := time.Since(start)

	frames := sseFrames(t, rec.Body.String())
	if len(frames) != 1 || frames[0].Type != "run.failed" {
		t.Fatalf("frames = %+v", frames)
	}
	data := frameData[struct {
		Error struct {
			Code string `json:"code"`
		} `json:"error"`
	}](t, frames[0])
	if data.Error.Code != "UPSTREAM_TIMEOUT" {
		t.Fatalf("code = %q", data.Error.Code)
	}
	if elapsed >= idleTimeout {
		t.Fatalf("first event timeout took %s, expected less than idle timeout %s", elapsed, idleTimeout)
	}
	finals := core.finalizes()
	if len(finals) != 1 || finals[0].Outcome != "failed" || finals[0].ErrorCode != "UPSTREAM_TIMEOUT" {
		t.Fatalf("finalizes = %+v", finals)
	}
	if count(&cancelHits) == 0 {
		t.Fatal("agent cancel not called")
	}
}

func TestSSEResponseHeaderTimeoutFinalizesRun(t *testing.T) {
	core := &sseStubCore{authorizeBody: `{"status":"running","request_id":"req-1"}`}
	coreSrv := startStub(t, core.handler())
	cancelHits := int32(0)
	agentSrv := startStub(t, func(w http.ResponseWriter, r *http.Request) {
		switch {
		case strings.HasSuffix(r.URL.Path, "/cancel"):
			increment(&cancelHits)
			w.WriteHeader(http.StatusAccepted)
		case strings.HasSuffix(r.URL.Path, "/events"):
			<-r.Context().Done()
		default:
			w.WriteHeader(http.StatusNotFound)
		}
	})

	a := newTestApp(t, coreSrv, agentSrv)
	a.up.streamClient = newHTTPClient(agentConnectTimeout, 20*time.Millisecond)
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, sseRequest("/v1/runs/run-1/events"))

	if rec.Code != http.StatusInternalServerError {
		t.Fatalf("status = %d, body = %s", rec.Code, rec.Body.String())
	}
	if problem := decodeProblem(t, rec); problem.Code != "INTERNAL" {
		t.Fatalf("problem = %+v", problem)
	}
	finals := core.finalizes()
	if len(finals) != 1 || finals[0].Outcome != "failed" || finals[0].ErrorCode != "UPSTREAM_TIMEOUT" {
		t.Fatalf("finalizes = %+v", finals)
	}
	if count(&cancelHits) == 0 {
		t.Fatal("agent cancel not called")
	}
}

func TestSSERejectedStreamFinalizesRun(t *testing.T) {
	core := &sseStubCore{authorizeBody: `{"status":"running","request_id":"req-1"}`}
	coreSrv := startStub(t, core.handler())
	cancelHits := int32(0)
	agentSrv := startStub(t, func(w http.ResponseWriter, r *http.Request) {
		switch {
		case strings.HasSuffix(r.URL.Path, "/cancel"):
			increment(&cancelHits)
			w.WriteHeader(http.StatusAccepted)
		case strings.HasSuffix(r.URL.Path, "/events"):
			w.WriteHeader(http.StatusServiceUnavailable)
		default:
			w.WriteHeader(http.StatusNotFound)
		}
	})

	a := newTestApp(t, coreSrv, agentSrv)
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, sseRequest("/v1/runs/run-1/events"))

	if rec.Code != http.StatusInternalServerError {
		t.Fatalf("status = %d, body = %s", rec.Code, rec.Body.String())
	}
	if problem := decodeProblem(t, rec); problem.Code != "INTERNAL" {
		t.Fatalf("problem = %+v", problem)
	}
	finals := core.finalizes()
	if len(finals) != 1 || finals[0].Outcome != "failed" || finals[0].ErrorCode != "INTERNAL" {
		t.Fatalf("finalizes = %+v", finals)
	}
	if count(&cancelHits) == 0 {
		t.Fatal("agent cancel not called")
	}
}

func TestSSEClientDisconnectBeforeHeadersCancelsRun(t *testing.T) {
	core := &sseStubCore{authorizeBody: `{"status":"running","request_id":"req-1"}`}
	coreSrv := startStub(t, core.handler())
	cancelHits := int32(0)
	agentStarted := make(chan struct{})
	agentSrv := startStub(t, func(w http.ResponseWriter, r *http.Request) {
		switch {
		case strings.HasSuffix(r.URL.Path, "/cancel"):
			increment(&cancelHits)
			w.WriteHeader(http.StatusAccepted)
		case strings.HasSuffix(r.URL.Path, "/events"):
			close(agentStarted)
			<-r.Context().Done()
		default:
			w.WriteHeader(http.StatusNotFound)
		}
	})

	a := newTestApp(t, coreSrv, agentSrv)
	srv := startStub(t, a.routes().ServeHTTP)
	defer srv.Close()
	ctx, cancel := context.WithCancel(context.Background())
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, srv.URL+"/v1/runs/run-1/events", nil)
	if err != nil {
		t.Fatalf("new request: %v", err)
	}
	req.AddCookie(&http.Cookie{Name: sessionCookieName, Value: "sess-1"})
	done := make(chan error, 1)
	go func() {
		resp, err := srv.Client().Do(req)
		if resp != nil {
			_ = resp.Body.Close()
		}
		done <- err
	}()

	select {
	case <-agentStarted:
	case <-time.After(time.Second):
		cancel()
		t.Fatal("Agent stream request did not start")
	}
	cancel()
	select {
	case <-done:
	case <-time.After(time.Second):
		t.Fatal("browser request did not stop after disconnect")
	}

	deadline := time.Now().Add(3 * time.Second)
	for time.Now().Before(deadline) {
		if len(core.finalizes()) > 0 && count(&cancelHits) > 0 {
			break
		}
		time.Sleep(20 * time.Millisecond)
	}
	finals := core.finalizes()
	if len(finals) != 1 || finals[0].Outcome != "cancelled" {
		t.Fatalf("finalizes = %+v", finals)
	}
	if count(&cancelHits) == 0 {
		t.Fatal("agent cancel not called")
	}
}

func TestSSEClientDisconnectCancels(t *testing.T) {
	core := &sseStubCore{authorizeBody: `{"status":"running","request_id":"req-1"}`}
	coreSrv := startStub(t, core.handler())
	cancelHits := int32(0)
	agentSrv := startStub(t, func(w http.ResponseWriter, r *http.Request) {
		switch {
		case strings.HasSuffix(r.URL.Path, "/cancel"):
			increment(&cancelHits)
			w.WriteHeader(http.StatusAccepted)
		case strings.HasSuffix(r.URL.Path, "/events"):
			w.Header().Set("Content-Type", "text/event-stream")
			flusher, _ := w.(http.Flusher)
			_, _ = io.WriteString(w, envelopeText(t, "e1", "run-1", "run.started", map[string]any{"status": "running"})+"\n\n")
			if flusher != nil {
				flusher.Flush()
			}
			<-r.Context().Done()
		default:
			w.WriteHeader(http.StatusNotFound)
		}
	})

	a := newTestApp(t, coreSrv, agentSrv)
	srv := startStub(t, a.routes().ServeHTTP)

	req, err := http.NewRequest(http.MethodGet, srv.URL+"/v1/runs/run-1/events", nil)
	if err != nil {
		t.Fatalf("new request: %v", err)
	}
	req.AddCookie(&http.Cookie{Name: sessionCookieName, Value: "sess-1"})
	resp, err := srv.Client().Do(req)
	if err != nil {
		t.Fatalf("do: %v", err)
	}
	reader := bufio.NewReader(resp.Body)
	for {
		line, err := reader.ReadString('\n')
		if err != nil {
			t.Fatalf("read: %v", err)
		}
		if strings.TrimSpace(line) == "" {
			break
		}
	}
	_ = resp.Body.Close()

	deadline := time.Now().Add(3 * time.Second)
	for time.Now().Before(deadline) {
		if len(core.finalizes()) > 0 && count(&cancelHits) > 0 {
			break
		}
		time.Sleep(20 * time.Millisecond)
	}
	finals := core.finalizes()
	if len(finals) != 1 || finals[0].Outcome != "cancelled" {
		t.Fatalf("finalizes = %+v", finals)
	}
	if count(&cancelHits) == 0 {
		t.Fatal("agent cancel not called")
	}
}
