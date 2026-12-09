package main

import (
	"bufio"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"strings"
	"time"
)

// SSE 超时与心跳（docs/operations/TIMEOUTS_AND_LIMITS.md）
var (
	sseFirstEventTimeout = 30 * time.Second
	sseIdleTimeout       = 60 * time.Second
)

const (
	sseTotalTimeout      = 300 * time.Second
	sseHeartbeatInterval = 15 * time.Second
)

// 直通事件类型（Agent → Web，字段保持原样）。
var passthroughEventTypes = map[string]bool{
	"run.started":    true,
	"message.delta":  true,
	"tool.started":   true,
	"tool.completed": true,
	"tool.failed":    true,
}

type authorizeInfo struct {
	Status    string `json:"status"`
	RequestID string `json:"request_id"`
	ErrorCode string `json:"error_code"`
	MessageID string `json:"message_id"`
}

// envelope 是 Agent 侧事件信封（contracts/events/sse-events.md）。
type envelope struct {
	EventID    string          `json:"event_id"`
	RunID      string          `json:"run_id"`
	RequestID  string          `json:"request_id"`
	OccurredAt string          `json:"occurred_at"`
	Type       string          `json:"type"`
	Data       json.RawMessage `json:"data"`
}

// newEvent 构造 Gateway 合成事件（event_id/occurred_at 由 Gateway 生成）。
func newEvent(runID, requestID, kind string, data map[string]any) map[string]any {
	return map[string]any{
		"event_id":    newTokenID(),
		"run_id":      runID,
		"request_id":  requestID,
		"occurred_at": time.Now().UTC().Format("2006-01-02T15:04:05.000Z"),
		"type":        kind,
		"data":        data,
	}
}

func writeSSEHeaders(w http.ResponseWriter) {
	w.Header().Set("Content-Type", "text/event-stream; charset=utf-8")
	w.Header().Set("Cache-Control", "no-cache")
	w.Header().Set("Connection", "close")
	w.Header().Set("X-Accel-Buffering", "no")
	w.WriteHeader(http.StatusOK)
}

func writeFrame(w io.Writer, flusher http.Flusher, event map[string]any) error {
	payload, err := json.Marshal(event)
	if err != nil {
		return err
	}
	eventID, _ := event["event_id"].(string)
	kind, _ := event["type"].(string)
	if _, err := fmt.Fprintf(w, "id: %s\nevent: %s\ndata: %s\n\n", eventID, kind, payload); err != nil {
		return err
	}
	if flusher != nil {
		flusher.Flush()
	}
	return nil
}

// handleRunEvents 事件流入口：先经 Core authorize 判定所有权与状态；
// 已终态则合成单发终态事件，否则转发 Agent 事件流。
func (a *app) handleRunEvents(w http.ResponseWriter, r *http.Request) {
	requestID := r.Header.Get(requestIDHeader)
	runID := r.PathValue("run_id")
	ctx, cancel := context.WithTimeout(r.Context(), coreRequestTimeout)
	resp := a.up.core(ctx, http.MethodGet, "/internal/v1/runs/"+url.PathEscape(runID)+"/authorize", nil, a.sessionHeaders(r))
	cancel()
	if resp.err != nil {
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "")
		return
	}
	if resp.status != http.StatusOK {
		passthrough(w, requestID, resp)
		return
	}
	var info authorizeInfo
	if err := json.Unmarshal(resp.body, &info); err != nil {
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "")
		return
	}
	if info.RequestID == "" {
		info.RequestID = requestID
	}
	if event, ok := terminalEvent(runID, info); ok {
		writeSSEHeaders(w)
		_ = writeFrame(w, flusherOf(w), event)
		return
	}
	a.streamRun(w, r, runID, info)
}

// terminalEvent 已终态运行的合成事件（不再连接 Agent）。
func terminalEvent(runID string, info authorizeInfo) (map[string]any, bool) {
	switch info.Status {
	case "completed":
		if info.MessageID == "" {
			return newEvent(runID, info.RequestID, "run.failed", errorData("PERSISTENCE_FAILED", "结果未能持久化", false)), true
		}
		return newEvent(runID, info.RequestID, "run.completed", map[string]any{"message_id": info.MessageID}), true
	case "failed":
		return newEvent(runID, info.RequestID, "run.failed", errorData(firstNonEmpty(info.ErrorCode, "INTERNAL"), "运行未成功完成", false)), true
	case "cancelled":
		return newEvent(runID, info.RequestID, "run.cancelled", map[string]any{"reason": "already_terminal"}), true
	default:
		return nil, false
	}
}

func errorData(code, message string, retryable bool) map[string]any {
	return map[string]any{"error": map[string]any{"code": code, "message": message, "retryable": retryable}}
}

func firstNonEmpty(primary, fallback string) string {
	if primary != "" {
		return primary
	}
	return fallback
}

func flusherOf(w http.ResponseWriter) http.Flusher {
	flusher, _ := w.(http.Flusher)
	return flusher
}

func resetTimer(timer *time.Timer, d time.Duration) {
	if !timer.Stop() {
		select {
		case <-timer.C:
		default:
		}
	}
	timer.Reset(d)
}

// streamRun 连接 Agent 事件流并逐帧处理；心跳 15s、闲置 60s、总时长 300s。
func (a *app) streamRun(w http.ResponseWriter, r *http.Request, runID string, info authorizeInfo) {
	requestID := info.RequestID
	firstEventDeadline := time.Now().Add(sseFirstEventTimeout)
	streamCtx, streamCancel := context.WithTimeout(r.Context(), sseTotalTimeout)
	defer streamCancel()

	resp, err := a.up.agentStream(streamCtx, "/internal/v1/runs/"+url.PathEscape(runID)+"/events")
	if err != nil {
		if r.Context().Err() != nil {
			a.cancelRunBestEffort(runID)
			return
		}
		errorCode := "INTERNAL"
		if isTimeoutError(err) {
			errorCode = "UPSTREAM_TIMEOUT"
		}
		a.failRunBeforeStream(runID, errorCode)
		writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "无法连接 Agent")
		return
	}
	defer resp.Body.Close()
	if r.Context().Err() != nil {
		a.cancelRunBestEffort(runID)
		return
	}
	if resp.StatusCode != http.StatusOK {
		_, _ = io.Copy(io.Discard, io.LimitReader(resp.Body, 64<<10))
		a.failRunBeforeStream(runID, "INTERNAL")
		if resp.StatusCode == http.StatusNotFound {
			writeProblem(w, requestID, http.StatusNotFound, "RUN_NOT_FOUND", "")
		} else {
			writeProblem(w, requestID, http.StatusInternalServerError, "INTERNAL", "Agent 拒绝事件流请求")
		}
		return
	}

	writeSSEHeaders(w)
	flusher := flusherOf(w)
	if flusher == nil {
		return
	}

	frames := make(chan string, 128)
	go func() {
		defer close(frames)
		reader := bufio.NewReader(resp.Body)
		for {
			line, err := reader.ReadString('\n')
			if line != "" {
				select {
				case frames <- line:
				case <-streamCtx.Done():
					return
				}
			}
			if err != nil {
				return
			}
		}
	}()

	idle := time.NewTimer(time.Until(firstEventDeadline))
	defer idle.Stop()
	heartbeat := time.NewTicker(sseHeartbeatInterval)
	defer heartbeat.Stop()

	var eventType string
	var dataLines []string
	clientGone := false
	terminalSent := false

loop:
	for {
		select {
		case <-r.Context().Done():
			clientGone = true
			break loop
		case line, ok := <-frames:
			if !ok {
				if !terminalSent {
					a.synthesizeRunFailure(w, flusher, runID, info, "UPSTREAM_TIMEOUT", "Agent 事件流中断")
					terminalSent = true
				}
				break loop
			}
			trimmed := strings.TrimRight(line, "\r\n")
			switch {
			case strings.HasPrefix(trimmed, "event:"):
				eventType = strings.TrimSpace(strings.TrimPrefix(trimmed, "event:"))
			case strings.HasPrefix(trimmed, "data:"):
				dataLines = append(dataLines, strings.TrimSpace(strings.TrimPrefix(trimmed, "data:")))
			case trimmed == "":
				if eventType == "" {
					continue
				}
				done, broken := a.handleAgentFrame(w, flusher, runID, info, eventType, strings.Join(dataLines, "\n"))
				eventType = ""
				dataLines = dataLines[:0]
				resetTimer(idle, sseIdleTimeout)
				if broken || done {
					terminalSent = true
					break loop
				}
			}
		case <-idle.C:
			if !terminalSent {
				a.synthesizeRunFailure(w, flusher, runID, info, "UPSTREAM_TIMEOUT", "Agent 事件流超时")
				terminalSent = true
			}
			break loop
		case <-heartbeat.C:
			if _, err := io.WriteString(w, ": ping\n\n"); err != nil {
				clientGone = true
				break loop
			}
			flusher.Flush()
		}
	}
	if clientGone && !terminalSent {
		a.cancelRunBestEffort(runID)
	}
}

func (a *app) failRunBeforeStream(runID, errorCode string) {
	ctx, cancel := context.WithTimeout(context.Background(), coreWriteTimeout)
	_, _ = a.coreFinalize(ctx, runID, finalizeRequest{Outcome: "failed", ErrorCode: errorCode})
	cancel()
	a.agentCancelBestEffort(runID)
}

// handleAgentFrame 处理一帧 Agent 事件（完整 SSE 帧）；
// 返回值：done 表示已发送终态、broken 表示协议错误（已合成失败终态）。
func (a *app) handleAgentFrame(w io.Writer, flusher http.Flusher, runID string, info authorizeInfo, eventType, dataJSON string) (bool, bool) {
	var frame envelope
	if dataJSON == "" || json.Unmarshal([]byte(dataJSON), &frame) != nil ||
		frame.EventID == "" || frame.Type == "" ||
		(eventType != "" && eventType != frame.Type) || frame.RunID != runID {
		a.synthesizeRunFailure(w, flusher, runID, info, "INTERNAL", "Agent 事件格式非法")
		return false, true
	}
	if passthroughEventTypes[frame.Type] {
		out := map[string]any{
			"event_id":    frame.EventID,
			"run_id":      frame.RunID,
			"request_id":  firstNonEmpty(frame.RequestID, info.RequestID),
			"occurred_at": frame.OccurredAt,
			"type":        frame.Type,
			"data":        frame.Data,
		}
		_ = writeFrame(w, flusher, out)
		return false, false
	}
	if frame.Type != "run.result" {
		a.synthesizeRunFailure(w, flusher, runID, info, "INTERNAL", "未知事件类型")
		return false, true
	}
	a.translateRunResult(w, flusher, runID, info, frame.Data)
	return true, false
}

// translateRunResult 将内部终态 run.result 翻译为公开终态事件；completed 必须先经 Core 持久化。
func (a *app) translateRunResult(w io.Writer, flusher http.Flusher, runID string, info authorizeInfo, data json.RawMessage) {
	var result struct {
		Status  string `json:"status"`
		Content string `json:"content"`
		Reason  string `json:"reason"`
		Error   struct {
			Code      string `json:"code"`
			Message   string `json:"message"`
			Retryable bool   `json:"retryable"`
		} `json:"error"`
	}
	if err := json.Unmarshal(data, &result); err != nil {
		a.synthesizeRunFailure(w, flusher, runID, info, "INTERNAL", "终态事件格式非法")
		return
	}
	switch result.Status {
	case "completed":
		ctx, cancel := context.WithTimeout(context.Background(), coreWriteTimeout)
		out, ok := a.coreFinalize(ctx, runID, finalizeRequest{Outcome: "completed", Content: result.Content})
		cancel()
		var messageID string
		if ok {
			messageID, _ = out["message_id"].(string)
		}
		if messageID == "" {
			_ = writeFrame(w, flusher, newEvent(runID, info.RequestID, "run.failed",
				errorData("PERSISTENCE_FAILED", "结果未能持久化", false)))
			a.agentCancelBestEffort(runID)
			return
		}
		_ = writeFrame(w, flusher, newEvent(runID, info.RequestID, "run.completed", map[string]any{"message_id": messageID}))
	case "failed":
		code := firstNonEmpty(result.Error.Code, "INTERNAL")
		message := firstNonEmpty(result.Error.Message, "运行失败")
		ctx, cancel := context.WithTimeout(context.Background(), coreWriteTimeout)
		_, _ = a.coreFinalize(ctx, runID, finalizeRequest{Outcome: "failed", ErrorCode: code})
		cancel()
		_ = writeFrame(w, flusher, newEvent(runID, info.RequestID, "run.failed",
			errorData(code, message, result.Error.Retryable)))
	case "cancelled":
		ctx, cancel := context.WithTimeout(context.Background(), coreWriteTimeout)
		_, _ = a.coreFinalize(ctx, runID, finalizeRequest{Outcome: "cancelled"})
		cancel()
		_ = writeFrame(w, flusher, newEvent(runID, info.RequestID, "run.cancelled",
			map[string]any{"reason": firstNonEmpty(result.Reason, "cancelled")}))
	default:
		a.synthesizeRunFailure(w, flusher, runID, info, "INTERNAL", "终态事件状态非法")
	}
}

// synthesizeRunFailure 合成失败终态：尽力持久化 failed 并通知 Agent 停止。
func (a *app) synthesizeRunFailure(w io.Writer, flusher http.Flusher, runID string, info authorizeInfo, code, message string) {
	ctx, cancel := context.WithTimeout(context.Background(), coreWriteTimeout)
	_, _ = a.coreFinalize(ctx, runID, finalizeRequest{Outcome: "failed", ErrorCode: code})
	cancel()
	a.agentCancelBestEffort(runID)
	_ = writeFrame(w, flusher, newEvent(runID, info.RequestID, "run.failed", errorData(code, message, true)))
}
