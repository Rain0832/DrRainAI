package main

import (
	"crypto/rand"
	"crypto/subtle"
	"encoding/hex"
	"io"
	"net/http"
	"strings"
)

const (
	sessionCookieName = "__Host-drrain_session"
	csrfCookieName    = "__Host-drrain_csrf"
	csrfHeaderName    = "X-CSRF-Token"
	sessionHeaderName = "X-Session-Token"
	idemKeyHeader     = "Idempotency-Key"
	maxBodyBytes      = 128 << 10
)

// newTokenID 生成 16 字节随机十六进制串（事件 ID 等）。
func newTokenID() string {
	buf := make([]byte, 16)
	if _, err := rand.Read(buf); err != nil {
		panic("crypto/rand unavailable: " + err.Error())
	}
	return hex.EncodeToString(buf)
}

// validRequestID 校验外部传入的 X-Request-ID（≤128 且为安全可见字符）。
func validRequestID(id string) bool {
	if len(id) == 0 || len(id) > 128 {
		return false
	}
	for _, r := range id {
		if r >= 'a' && r <= 'z' || r >= 'A' && r <= 'Z' || r >= '0' && r <= '9' {
			continue
		}
		if r == '-' || r == '_' || r == '.' {
			continue
		}
		return false
	}
	return true
}

// withRequestID 校验或生成请求 ID，并回显到响应头。
func withRequestID(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		id := r.Header.Get(requestIDHeader)
		if !validRequestID(id) {
			id = newTokenID()
		}
		r.Header.Set(requestIDHeader, id)
		w.Header().Set(requestIDHeader, id)
		next.ServeHTTP(w, r)
	})
}

// sessionTokenOf 读取会话 Cookie（不存在时返回空串）。
func sessionTokenOf(r *http.Request) string {
	cookie, err := r.Cookie(sessionCookieName)
	if err != nil {
		return ""
	}
	return cookie.Value
}

// setSessionCookies 下发会话与 CSRF Cookie（__Host- 前缀要求 Secure + Path=/）。
func setSessionCookies(w http.ResponseWriter, sessionToken, csrfToken string) {
	const maxAge = 30 * 24 * 3600
	http.SetCookie(w, &http.Cookie{
		Name:     sessionCookieName,
		Value:    sessionToken,
		Path:     "/",
		MaxAge:   maxAge,
		Secure:   true,
		HttpOnly: true,
		SameSite: http.SameSiteLaxMode,
	})
	http.SetCookie(w, &http.Cookie{
		Name:     csrfCookieName,
		Value:    csrfToken,
		Path:     "/",
		MaxAge:   maxAge,
		Secure:   true,
		HttpOnly: false,
		SameSite: http.SameSiteLaxMode,
	})
}

func clearSessionCookies(w http.ResponseWriter) {
	for _, name := range []string{sessionCookieName, csrfCookieName} {
		http.SetCookie(w, &http.Cookie{
			Name:     name,
			Value:    "",
			Path:     "/",
			MaxAge:   -1,
			Secure:   true,
			HttpOnly: true,
			SameSite: http.SameSiteLaxMode,
		})
	}
}

// csrfOK 写请求校验：双提交（头 == 非 HttpOnly Cookie）＋ Origin 白名单。
// Origin 缺失视为非浏览器客户端，仍受双提交约束。
func (a *app) csrfOK(w http.ResponseWriter, r *http.Request) bool {
	if origin := r.Header.Get("Origin"); origin != "" && !a.originAllowed(origin) {
		writeProblem(w, r.Header.Get(requestIDHeader), http.StatusForbidden, "FORBIDDEN", "来源不被允许")
		return false
	}
	cookie, err := r.Cookie(csrfCookieName)
	if err != nil || cookie.Value == "" {
		writeProblem(w, r.Header.Get(requestIDHeader), http.StatusForbidden, "FORBIDDEN", "CSRF 校验失败")
		return false
	}
	header := r.Header.Get(csrfHeaderName)
	if header == "" || subtle.ConstantTimeCompare([]byte(header), []byte(cookie.Value)) != 1 {
		writeProblem(w, r.Header.Get(requestIDHeader), http.StatusForbidden, "FORBIDDEN", "CSRF 校验失败")
		return false
	}
	return true
}

func (a *app) originAllowed(origin string) bool {
	for _, allowed := range a.cfg.AllowedOrigins {
		if strings.EqualFold(allowed, origin) {
			return true
		}
	}
	return false
}

// readBody 读取请求体（限制 128KB）。
func readBody(w http.ResponseWriter, r *http.Request) ([]byte, bool) {
	r.Body = http.MaxBytesReader(w, r.Body, maxBodyBytes)
	body, err := io.ReadAll(r.Body)
	if err != nil {
		writeProblem(w, r.Header.Get(requestIDHeader), http.StatusBadRequest, "INVALID_REQUEST", "请求体无法读取或过大")
		return nil, false
	}
	return body, true
}

// validIdempotencyKey 校验幂等键（≤128 字符）。
func validIdempotencyKey(key string) bool {
	return len(key) <= 128
}
