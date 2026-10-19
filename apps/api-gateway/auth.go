package main

import (
	"context"
	"encoding/json"
	"net"
	"net/http"
	"strings"
)

// handleLogin 登录：校验 Origin（浏览器请求）与双维度限流；成功后下发会话与 CSRF Cookie。
func (a *app) handleLogin(w http.ResponseWriter, r *http.Request) {
	requestID := r.Header.Get(requestIDHeader)
	if origin := r.Header.Get("Origin"); origin != "" && !a.originAllowed(origin) {
		writeProblem(w, requestID, http.StatusForbidden, "FORBIDDEN", "来源不被允许")
		return
	}
	ip, _, err := net.SplitHostPort(r.RemoteAddr)
	if err != nil {
		ip = r.RemoteAddr
	}
	if !a.logins.allow("ip:" + ip) {
		writeProblem(w, requestID, http.StatusTooManyRequests, "RATE_LIMITED", "请求过于频繁，请稍后再试")
		return
	}
	body, ok := readBody(w, r)
	if !ok {
		return
	}
	var credentials struct {
		Identifier string `json:"identifier"`
	}
	if err := json.Unmarshal(body, &credentials); err != nil || strings.TrimSpace(credentials.Identifier) == "" {
		writeProblem(w, requestID, http.StatusBadRequest, "INVALID_REQUEST", "请求体格式不正确")
		return
	}
	if !a.logins.allow("identifier:" + strings.ToLower(credentials.Identifier)) {
		writeProblem(w, requestID, http.StatusTooManyRequests, "RATE_LIMITED", "请求过于频繁，请稍后再试")
		return
	}
	ctx, cancel := context.WithTimeout(r.Context(), coreRequestTimeout)
	defer cancel()
	resp := a.up.core(ctx, http.MethodPost, "/internal/v1/auth/login", body, nil)
	if resp.err != nil {
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "")
		return
	}
	if resp.status != http.StatusOK {
		passthrough(w, requestID, resp)
		return
	}
	var session struct {
		Principal    json.RawMessage `json:"principal"`
		SessionToken string          `json:"session_token"`
		CSRFToken    string          `json:"csrf_token"`
	}
	if err := json.Unmarshal(resp.body, &session); err != nil || session.SessionToken == "" || session.CSRFToken == "" || len(session.Principal) == 0 {
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "")
		return
	}
	setSessionCookies(w, session.SessionToken, session.CSRFToken)
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(http.StatusOK)
	_, _ = w.Write(session.Principal)
}

// handleLogout 登出：无论 Core 结果如何都清除本地 Cookie。
func (a *app) handleLogout(w http.ResponseWriter, r *http.Request) {
	requestID := r.Header.Get(requestIDHeader)
	if !a.csrfOK(w, r) {
		return
	}
	ctx, cancel := context.WithTimeout(r.Context(), coreRequestTimeout)
	defer cancel()
	resp := a.up.core(ctx, http.MethodPost, "/internal/v1/auth/logout", nil, a.sessionHeaders(r))
	clearSessionCookies(w)
	if resp.err != nil {
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "")
		return
	}
	passthrough(w, requestID, resp)
}

// handleMe 当前用户信息（未登录由 Core 返回 401）。
func (a *app) handleMe(w http.ResponseWriter, r *http.Request) {
	requestID := r.Header.Get(requestIDHeader)
	ctx, cancel := context.WithTimeout(r.Context(), coreRequestTimeout)
	defer cancel()
	resp := a.up.core(ctx, http.MethodGet, "/internal/v1/auth/me", nil, a.sessionHeaders(r))
	passthrough(w, requestID, resp)
}
