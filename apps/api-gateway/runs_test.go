package main

import (
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"testing"
	"time"
)

// runStubCore 提供 createRun/finalize/cancel 三个内部端点并记录调用。
type runStubCore struct {
	mu            sync.Mutex
	runCreateCode int
	runCreateBody string
	finalizeCalls []finalizeRequest
	finalizeCode  int
	finalizeBody  string
	cancelCode    int
}

func (s *runStubCore) handler() http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		body, _ := io.ReadAll(r.Body)
		s.mu.Lock()
		defer s.mu.Unlock()
		switch {
		case strings.HasSuffix(r.URL.Path, "/runs") && r.Method == http.MethodPost:
			if s.runCreateCode == 0 {
				s.runCreateCode = http.StatusAccepted
			}
			w.Header().Set("Content-Type", "application/json")
			w.WriteHeader(s.runCreateCode)
			_, _ = w.Write([]byte(s.runCreateBody))
		case strings.HasSuffix(r.URL.Path, "/authorize"):
			http.Error(w, "unexpected authorize call", http.StatusInternalServerError)
		case strings.HasSuffix(r.URL.Path, "/finalize"):
			var req finalizeRequest
			_ = json.Unmarshal(body, &req)
			s.finalizeCalls = append(s.finalizeCalls, req)
			if s.finalizeCode == 0 {
				s.finalizeCode = http.StatusOK
			}
			w.Header().Set("Content-Type", "application/json")
			w.WriteHeader(s.finalizeCode)
			_, _ = w.Write([]byte(s.finalizeBody))
		case strings.HasSuffix(r.URL.Path, "/cancel"):
			if s.cancelCode == 0 {
				s.cancelCode = http.StatusAccepted
			}
			w.WriteHeader(s.cancelCode)
		default:
			w.WriteHeader(http.StatusNotFound)
		}
	}
}

func TestCreateRunOrchestration(t *testing.T) {
	core := &runStubCore{
		runCreateBody: `{"run_id":"run-1","events_url":"/v1/runs/run-1/events","status":"accepted","agent_request":{"run_id":"run-1","messages":[{"role":"user","content":"你好"}]}}`,
	}
	coreSrv := startStub(t, core.handler())

	var agentBody []byte
	agentSrv := startStub(t, func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path == "/internal/v1/runs" && r.Method == http.MethodPost {
			agentBody, _ = io.ReadAll(r.Body)
			w.WriteHeader(http.StatusAccepted)
			return
		}
		w.WriteHeader(http.StatusNotFound)
	})

	a := newTestApp(t, coreSrv, agentSrv)
	req := authedRequest(http.MethodPost, "/v1/conversations/conv-1/runs", strings.NewReader(`{"content":"你好"}`))
	req.Header.Set(idemKeyHeader, "key-1")
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, req)

	if rec.Code != http.StatusAccepted {
		t.Fatalf("code = %d body=%s", rec.Code, rec.Body.String())
	}
	var accepted map[string]any
	if err := json.Unmarshal(rec.Body.Bytes(), &accepted); err != nil {
		t.Fatalf("decode: %v", err)
	}
	if accepted["run_id"] != "run-1" || accepted["status"] != "accepted" {
		t.Fatalf("accepted = %v", accepted)
	}
	if _, leaked := accepted["agent_request"]; leaked {
		t.Fatalf("agent_request leaked to client: %v", accepted)
	}
	if !strings.Contains(string(agentBody), `"content":"你好"`) {
		t.Fatalf("agent body = %s", agentBody)
	}
}

func TestCreateRunAgentFailureFinalizes(t *testing.T) {
	core := &runStubCore{
		runCreateBody: `{"run_id":"run-2","events_url":"/v1/runs/run-2/events","status":"accepted","agent_request":{"run_id":"run-2"}}`,
		finalizeBody:  `{"status":"failed"}`,
	}
	coreSrv := startStub(t, core.handler())
	agentSrv := startStub(t, func(w http.ResponseWriter, _ *http.Request) { w.WriteHeader(http.StatusInternalServerError) })

	a := newTestApp(t, coreSrv, agentSrv)
	req := authedRequest(http.MethodPost, "/v1/conversations/conv-1/runs", strings.NewReader(`{"content":"hi"}`))
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, req)

	if rec.Code != http.StatusInternalServerError {
		t.Fatalf("code = %d body=%s", rec.Code, rec.Body.String())
	}
	if problem := decodeProblem(t, rec); problem.Code != "INTERNAL" {
		t.Fatalf("problem = %+v", problem)
	}
	core.mu.Lock()
	defer core.mu.Unlock()
	if len(core.finalizeCalls) != 1 || core.finalizeCalls[0].Outcome != "failed" || core.finalizeCalls[0].ErrorCode != "INTERNAL" {
		t.Fatalf("finalize calls = %+v", core.finalizeCalls)
	}
}

func TestCreateRunCoreErrorPassthrough(t *testing.T) {
	core := &runStubCore{
		runCreateCode: http.StatusConflict,
		runCreateBody: `{"type":"about:blank","title":"Idempotency conflict","status":409,"code":"IDEMPOTENCY_CONFLICT","request_id":"r"}`,
	}
	coreSrv := startStub(t, core.handler())
	a := newTestApp(t, coreSrv, emptyAgent(t))

	req := authedRequest(http.MethodPost, "/v1/conversations/conv-1/runs", strings.NewReader(`{"content":"hi"}`))
	req.Header.Set(idemKeyHeader, "key-1")
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, req)

	if rec.Code != http.StatusConflict {
		t.Fatalf("code = %d", rec.Code)
	}
	if problem := decodeProblem(t, rec); problem.Code != "IDEMPOTENCY_CONFLICT" {
		t.Fatalf("problem = %+v", problem)
	}
}

func TestCancelRunNotifiesAgent(t *testing.T) {
	core := &runStubCore{}
	coreSrv := startStub(t, core.handler())

	agentCanceled := make(chan []byte, 1)
	agentSrv := startStub(t, func(w http.ResponseWriter, r *http.Request) {
		if strings.HasSuffix(r.URL.Path, "/cancel") {
			body, _ := io.ReadAll(r.Body)
			select {
			case agentCanceled <- body:
			default:
			}
			w.WriteHeader(http.StatusAccepted)
			return
		}
		w.WriteHeader(http.StatusNotFound)
	})

	a := newTestApp(t, coreSrv, agentSrv)
	req := authedRequest(http.MethodPost, "/v1/runs/run-3/cancel", nil)
	rec := httptest.NewRecorder()
	a.routes().ServeHTTP(rec, req)

	if rec.Code != http.StatusAccepted {
		t.Fatalf("code = %d", rec.Code)
	}
	select {
	case body := <-agentCanceled:
		if !strings.Contains(string(body), "client") {
			t.Fatalf("agent cancel body = %s", body)
		}
	case <-time.After(2 * time.Second):
		t.Fatal("agent cancel not received")
	}
}
