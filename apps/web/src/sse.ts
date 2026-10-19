import { parseProblem, ApiError } from "./api";
import type { RunEventEnvelope } from "./types";

export interface ParsedFrame {
  type: string;
  data: string;
}

// createSSEParser 增量解析 SSE 文本（心跳注释帧被忽略）。
export function createSSEParser(emit: (frame: ParsedFrame) => void): (chunk: string) => void {
  let buffer = "";
  let eventType = "";
  let dataLines: string[] = [];

  const handleLine = (line: string): void => {
    if (line === "") {
      if (dataLines.length > 0) {
        emit({ type: eventType, data: dataLines.join("\n") });
      }
      eventType = "";
      dataLines = [];
      return;
    }
    if (line.startsWith(":")) {
      return;
    }
    const separator = line.indexOf(":");
    const field = separator === -1 ? line : line.slice(0, separator);
    let value = separator === -1 ? "" : line.slice(separator + 1);
    if (value.startsWith(" ")) {
      value = value.slice(1);
    }
    if (field === "event") {
      eventType = value;
    } else if (field === "data") {
      dataLines.push(value);
    }
  };

  return (chunk: string): void => {
    buffer += chunk;
    let newline = buffer.indexOf("\n");
    while (newline !== -1) {
      let line = buffer.slice(0, newline);
      buffer = buffer.slice(newline + 1);
      if (line.endsWith("\r")) {
        line = line.slice(0, -1);
      }
      handleLine(line);
      newline = buffer.indexOf("\n");
    }
  };
}

function parseEnvelope(frame: ParsedFrame): RunEventEnvelope {
  let raw: unknown;
  try {
    raw = JSON.parse(frame.data);
  } catch {
    throw new Error("事件数据不是合法 JSON");
  }
  if (typeof raw !== "object" || raw === null) {
    throw new Error("事件数据不是对象");
  }
  const envelope = raw as Record<string, unknown>;
  if (typeof envelope.type !== "string" || envelope.type === "") {
    throw new Error("事件缺少类型");
  }
  if (frame.type !== "" && frame.type !== envelope.type) {
    throw new Error("事件名与类型不一致");
  }
  return {
    event_id: typeof envelope.event_id === "string" ? envelope.event_id : "",
    run_id: typeof envelope.run_id === "string" ? envelope.run_id : "",
    request_id: typeof envelope.request_id === "string" ? envelope.request_id : "",
    occurred_at: typeof envelope.occurred_at === "string" ? envelope.occurred_at : "",
    type: envelope.type,
    data: envelope.data,
  };
}

export interface StreamOptions {
  signal: AbortSignal;
  onEvent: (event: RunEventEnvelope) => void;
}

// streamRunEvents 通过 fetch 读取事件流；未知类型视为协议错误由调用方处理。
export async function streamRunEvents(runId: string, options: StreamOptions): Promise<void> {
  const response = await fetch(`/v1/runs/${encodeURIComponent(runId)}/events`, {
    headers: { Accept: "text/event-stream" },
    credentials: "same-origin",
    signal: options.signal,
  });
  if (!response.ok) {
    let raw: unknown = null;
    try {
      raw = await response.json();
    } catch {
      // 非 JSON 错误体按 fallback 处理
    }
    throw new ApiError(parseProblem(raw, response.status));
  }
  if (response.body === null) {
    throw new Error("浏览器不支持流式响应");
  }
  const reader = response.body.getReader();
  const decoder = new TextDecoder();
  const parse = createSSEParser((frame) => {
    options.onEvent(parseEnvelope(frame));
  });
  try {
    for (;;) {
      const { done, value } = await reader.read();
      if (done) {
        break;
      }
      parse(decoder.decode(value, { stream: true }));
    }
  } finally {
    reader.releaseLock();
  }
}
