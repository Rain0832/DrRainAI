package main

import (
	"encoding/json"
	"net/http"
)

// requestIDHeader 由 Gateway 校验/生成（≤128 字符），全链路透传并回显。
const requestIDHeader = "X-Request-ID"

type problemBody struct {
	Type      string `json:"type"`
	Title     string `json:"title"`
	Status    int    `json:"status"`
	Code      string `json:"code"`
	Detail    string `json:"detail,omitempty"`
	RequestID string `json:"request_id"`
}

// 错误码与标题见 contracts/ERROR_CODES.md；标题为稳定英文短文案。
var problemTitles = map[string]string{
	"AUTH_REQUIRED":            "Authentication required",
	"AUTH_INVALID_CREDENTIALS": "Invalid credentials",
	"AUTH_LOCKED":              "Account locked",
	"FORBIDDEN":                "Forbidden",
	"NOT_FOUND":                "Not found",
	"INVALID_REQUEST":          "Invalid request",
	"RATE_LIMITED":             "Rate limited",
	"IDEMPOTENCY_CONFLICT":     "Idempotency conflict",
	"RUN_NOT_FOUND":            "Run not found",
	"RUN_ALREADY_TERMINAL":     "Run already terminal",
	"INTERNAL":                 "Internal server error",
}

func problemTitle(code string) string {
	if title, ok := problemTitles[code]; ok {
		return title
	}
	return "Internal server error"
}

func writeProblem(w http.ResponseWriter, requestID string, status int, code, detail string) {
	if requestID != "" {
		w.Header().Set(requestIDHeader, requestID)
	}
	w.Header().Set("Content-Type", "application/problem+json; charset=utf-8")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(problemBody{
		Type:      "about:blank",
		Title:     problemTitle(code),
		Status:    status,
		Code:      code,
		Detail:    detail,
		RequestID: requestID,
	})
}
