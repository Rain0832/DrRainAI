package main

import (
	"bytes"
	"context"
	"errors"
	"io"
	"net"
	"net/http"
	"strings"
	"time"
)

// 链路超时（docs/operations/TIMEOUTS_AND_LIMITS.md）
const (
	coreConnectTimeout  = 2 * time.Second
	agentConnectTimeout = 2 * time.Second
	coreRequestTimeout  = 5 * time.Second
	coreWriteTimeout    = 10 * time.Second
	agentRequestTimeout = 5 * time.Second
	maxUpstreamBody     = 4 << 20
)

type upstream struct {
	coreBase     string
	agentBase    string
	coreClient   *http.Client
	agentClient  *http.Client
	streamClient *http.Client
}

type upstreamResponse struct {
	status      int
	body        []byte
	contentType string
	err         error
}

func newHTTPClient(connectTimeout, responseHeaderTimeout time.Duration) *http.Client {
	return &http.Client{
		Transport: &http.Transport{
			DialContext:           (&net.Dialer{Timeout: connectTimeout}).DialContext,
			ResponseHeaderTimeout: responseHeaderTimeout,
			MaxIdleConnsPerHost:   4,
		},
	}
}

func newUpstream(cfg config) *upstream {
	return &upstream{
		coreBase:     strings.TrimRight(cfg.CoreURL, "/"),
		agentBase:    strings.TrimRight(cfg.AgentURL, "/"),
		coreClient:   newHTTPClient(coreConnectTimeout, 0),
		agentClient:  newHTTPClient(agentConnectTimeout, 0),
		streamClient: newHTTPClient(agentConnectTimeout, sseFirstEventTimeout),
	}
}

func isTimeoutError(err error) bool {
	if errors.Is(err, context.DeadlineExceeded) {
		return true
	}
	var networkError net.Error
	return errors.As(err, &networkError) && networkError.Timeout()
}

func doJSON(ctx context.Context, client *http.Client, url, method string, body []byte, headers map[string]string) upstreamResponse {
	var reader io.Reader
	if body != nil {
		reader = bytes.NewReader(body)
	}
	req, err := http.NewRequestWithContext(ctx, method, url, reader)
	if err != nil {
		return upstreamResponse{err: err}
	}
	if body != nil {
		req.Header.Set("Content-Type", "application/json")
	}
	for name, value := range headers {
		req.Header.Set(name, value)
	}
	resp, err := client.Do(req)
	if err != nil {
		return upstreamResponse{err: err}
	}
	defer resp.Body.Close()
	respBody, err := io.ReadAll(io.LimitReader(resp.Body, maxUpstreamBody))
	if err != nil {
		return upstreamResponse{err: err}
	}
	return upstreamResponse{status: resp.StatusCode, body: respBody, contentType: resp.Header.Get("Content-Type")}
}

func (u *upstream) core(ctx context.Context, method, path string, body []byte, headers map[string]string) upstreamResponse {
	return doJSON(ctx, u.coreClient, u.coreBase+path, method, body, headers)
}

func (u *upstream) agent(ctx context.Context, method, path string, body []byte, headers map[string]string) upstreamResponse {
	return doJSON(ctx, u.agentClient, u.agentBase+path, method, body, headers)
}

// agentStream 建立 SSE 连接（整体超时由调用方 context 控制）。
func (u *upstream) agentStream(ctx context.Context, path string) (*http.Response, error) {
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, u.agentBase+path, nil)
	if err != nil {
		return nil, err
	}
	req.Header.Set("Accept", "text/event-stream")
	return u.streamClient.Do(req)
}

// passthrough 原样转发上游响应（状态码与问题 JSON 保持一致）。
func passthrough(w http.ResponseWriter, requestID string, resp upstreamResponse) {
	if resp.err != nil {
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "")
		return
	}
	if resp.contentType != "" {
		w.Header().Set("Content-Type", resp.contentType)
	}
	w.WriteHeader(resp.status)
	_, _ = w.Write(resp.body)
}
