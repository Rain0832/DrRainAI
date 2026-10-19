package main

import (
	"context"
	"encoding/json"
	"net/http"
	"net/url"
)

// handleListConversations 会话列表（分页参数由 Core 校验）。
func (a *app) handleListConversations(w http.ResponseWriter, r *http.Request) {
	requestID := r.Header.Get(requestIDHeader)
	path := "/internal/v1/conversations"
	if raw := r.URL.RawQuery; raw != "" {
		path += "?" + raw
	}
	ctx, cancel := context.WithTimeout(r.Context(), coreRequestTimeout)
	defer cancel()
	resp := a.up.core(ctx, http.MethodGet, path, nil, a.sessionHeaders(r))
	passthrough(w, requestID, resp)
}

// handleCreateConversation 创建会话（幂等，需 CSRF）。
func (a *app) handleCreateConversation(w http.ResponseWriter, r *http.Request) {
	requestID := r.Header.Get(requestIDHeader)
	if !a.csrfOK(w, r) {
		return
	}
	idemKey := r.Header.Get(idemKeyHeader)
	if !validIdempotencyKey(idemKey) {
		writeProblem(w, requestID, http.StatusBadRequest, "INVALID_REQUEST", "Idempotency-Key 过长")
		return
	}
	body, ok := readBody(w, r)
	if !ok {
		return
	}
	headers := a.sessionHeaders(r)
	if idemKey != "" {
		headers[idemKeyHeader] = idemKey
	}
	ctx, cancel := context.WithTimeout(r.Context(), coreWriteTimeout)
	defer cancel()
	resp := a.up.core(ctx, http.MethodPost, "/internal/v1/conversations", body, headers)
	passthrough(w, requestID, resp)
}

// handleListMessages 会话消息分页。
func (a *app) handleListMessages(w http.ResponseWriter, r *http.Request) {
	requestID := r.Header.Get(requestIDHeader)
	conversationID := r.PathValue("conversation_id")
	path := "/internal/v1/conversations/" + url.PathEscape(conversationID) + "/messages"
	if raw := r.URL.RawQuery; raw != "" {
		path += "?" + raw
	}
	ctx, cancel := context.WithTimeout(r.Context(), coreRequestTimeout)
	defer cancel()
	resp := a.up.core(ctx, http.MethodGet, path, nil, a.sessionHeaders(r))
	passthrough(w, requestID, resp)
}

// handleCreateRun 创建运行：Core 返回 202 + agent_request 后由 Gateway 向 Agent 注册。
// Agent 注册失败时向 Core 提交 failed 终态并返回 500 INTERNAL。
func (a *app) handleCreateRun(w http.ResponseWriter, r *http.Request) {
	requestID := r.Header.Get(requestIDHeader)
	if !a.csrfOK(w, r) {
		return
	}
	conversationID := r.PathValue("conversation_id")
	idemKey := r.Header.Get(idemKeyHeader)
	if !validIdempotencyKey(idemKey) {
		writeProblem(w, requestID, http.StatusBadRequest, "INVALID_REQUEST", "Idempotency-Key 过长")
		return
	}
	body, ok := readBody(w, r)
	if !ok {
		return
	}
	headers := a.sessionHeaders(r)
	if idemKey != "" {
		headers[idemKeyHeader] = idemKey
	}
	ctx, cancel := context.WithTimeout(r.Context(), coreWriteTimeout)
	defer cancel()
	resp := a.up.core(ctx, http.MethodPost, "/internal/v1/conversations/"+url.PathEscape(conversationID)+"/runs", body, headers)
	if resp.err != nil {
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "")
		return
	}
	if resp.status != http.StatusAccepted {
		passthrough(w, requestID, resp)
		return
	}
	var accepted struct {
		RunID        string          `json:"run_id"`
		EventsURL    string          `json:"events_url"`
		Status       string          `json:"status"`
		AgentRequest json.RawMessage `json:"agent_request"`
	}
	if err := json.Unmarshal(resp.body, &accepted); err != nil || accepted.RunID == "" || len(accepted.AgentRequest) == 0 {
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "")
		return
	}
	registerCtx, registerCancel := context.WithTimeout(r.Context(), agentRequestTimeout)
	registerResp := a.up.agent(registerCtx, http.MethodPost, "/internal/v1/runs", accepted.AgentRequest, nil)
	registerCancel()
	if registerResp.err != nil || (registerResp.status != http.StatusAccepted && registerResp.status != http.StatusOK) {
		finalizeCtx, finalizeCancel := context.WithTimeout(context.Background(), coreWriteTimeout)
		a.coreFinalize(finalizeCtx, accepted.RunID, finalizeRequest{Outcome: "failed", ErrorCode: "INTERNAL"})
		finalizeCancel()
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "运行启动失败")
		return
	}
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(http.StatusAccepted)
	_ = json.NewEncoder(w).Encode(map[string]string{
		"run_id":     accepted.RunID,
		"events_url": accepted.EventsURL,
		"status":     "accepted",
	})
}

// handleCancelRun 取消运行：Core 置终态；成功后尽力通知 Agent 停止生成。
func (a *app) handleCancelRun(w http.ResponseWriter, r *http.Request) {
	requestID := r.Header.Get(requestIDHeader)
	if !a.csrfOK(w, r) {
		return
	}
	runID := r.PathValue("run_id")
	ctx, cancel := context.WithTimeout(r.Context(), coreWriteTimeout)
	defer cancel()
	resp := a.up.core(ctx, http.MethodPost, "/internal/v1/runs/"+url.PathEscape(runID)+"/cancel", nil, a.sessionHeaders(r))
	if resp.err == nil && resp.status == http.StatusAccepted {
		go a.agentCancelBestEffort(runID)
	}
	passthrough(w, requestID, resp)
}
