package main

import (
	"context"
	"encoding/json"
	"net/http"
	"net/url"
	"time"
)

type app struct {
	cfg    config
	up     *upstream
	logins *rateLimiter
}

func newApp(cfg config) *app {
	return &app{
		cfg:    cfg,
		up:     newUpstream(cfg),
		logins: newRateLimiter(10, time.Minute),
	}
}

// sessionHeaders 组装 Core 侧会话头（无会话时为空）。
func (a *app) sessionHeaders(r *http.Request) map[string]string {
	headers := map[string]string{}
	if token := sessionTokenOf(r); token != "" {
		headers[sessionHeaderName] = token
	}
	return headers
}

// finalizeRequest 提交 Core 的运行终态（docs/architecture/INTERNAL_API.md）。
type finalizeRequest struct {
	Outcome   string `json:"outcome"`
	Content   string `json:"content,omitempty"`
	ErrorCode string `json:"error_code,omitempty"`
}

// coreFinalize 调用 Core 持久化终态；返回响应对象与是否成功。
func (a *app) coreFinalize(ctx context.Context, runID string, req finalizeRequest) (map[string]any, bool) {
	body, err := json.Marshal(req)
	if err != nil {
		return nil, false
	}
	resp := a.up.core(ctx, http.MethodPost, "/internal/v1/runs/"+url.PathEscape(runID)+"/finalize", body, nil)
	if resp.err != nil || resp.status != http.StatusOK {
		return nil, false
	}
	var out map[string]any
	if err := json.Unmarshal(resp.body, &out); err != nil {
		return nil, false
	}
	return out, true
}

// agentCancelBestEffort 尽力通知 Agent 停止生成（不关心结果）。
func (a *app) agentCancelBestEffort(runID string) {
	ctx, cancel := context.WithTimeout(context.Background(), agentRequestTimeout)
	defer cancel()
	a.up.agent(ctx, http.MethodPost, "/internal/v1/runs/"+url.PathEscape(runID)+"/cancel",
		[]byte(`{"reason":"client"}`), nil)
}

// cancelRunBestEffort 断连等场景下尽力取消：Core 置 cancelled 终态并落占位，Agent 停止生成。
func (a *app) cancelRunBestEffort(runID string) {
	ctx, cancel := context.WithTimeout(context.Background(), coreWriteTimeout)
	defer cancel()
	a.coreFinalize(ctx, runID, finalizeRequest{Outcome: "cancelled"})
	a.agentCancelBestEffort(runID)
}
