import { describe, expect, it } from "vitest";

import { createSSEParser, type ParsedFrame } from "./sse";

function collect(): { frames: ParsedFrame[]; parse: (chunk: string) => void } {
  const frames: ParsedFrame[] = [];
  return { frames, parse: createSSEParser((frame) => frames.push(frame)) };
}

describe("createSSEParser", () => {
  it("解析完整帧并忽略心跳", () => {
    const { frames, parse } = collect();
    parse(': ping\n\nevent: run.started\ndata: {"type":"run.started"}\n\n');
    expect(frames).toEqual([{ type: "run.started", data: '{"type":"run.started"}' }]);
  });

  it("跨分块边界保持缓冲", () => {
    const { frames, parse } = collect();
    parse("event: message.del");
    parse('ta\ndata: {"text":"你');
    parse('好"}\n\n');
    expect(frames).toEqual([{ type: "message.delta", data: '{"text":"你好"}' }]);
  });

  it("支持多行 data 与 CRLF", () => {
    const { frames, parse } = collect();
    parse("event: x\r\ndata: line1\r\ndata: line2\r\n\r\n");
    expect(frames).toEqual([{ type: "x", data: "line1\nline2" }]);
  });

  it("忽略 data 缺省的空帧", () => {
    const { frames, parse } = collect();
    parse("event: noop\n\n");
    expect(frames).toEqual([]);
  });
});
