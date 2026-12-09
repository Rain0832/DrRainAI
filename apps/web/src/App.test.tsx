// @vitest-environment jsdom
import { afterEach, describe, expect, it, vi } from "vitest";
import { cleanup, fireEvent, render, screen, waitFor } from "@testing-library/react";

import { App } from "./App";
import type { Message } from "./types";

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

const userMessage: Message = {
  message_id: "m-user",
  conversation_id: "c1",
  sender: { type: "principal", principal_id: "u1" },
  addressed_to: { type: "assistant" },
  content: "你好",
  state: "completed",
  created_at: "2026-01-01T00:00:01.000Z",
};

const assistantMessage: Message = {
  message_id: "m-assistant",
  conversation_id: "c1",
  sender: { type: "assistant" },
  addressed_to: { type: "principal", principal_id: "u1" },
  content: "这是模拟回复：你好",
  state: "completed",
  created_at: "2026-01-01T00:00:02.000Z",
};

function jsonResponse(status: number, payload: unknown): Response {
  return new Response(JSON.stringify(payload), { status, headers: { "Content-Type": "application/json" } });
}

function sseResponse(frames: string[]): Response {
  const encoder = new TextEncoder();
  let index = 0;
  const body = {
    getReader: () => ({
      read: async () => {
        if (index >= frames.length) {
          return { done: true, value: undefined };
        }
        const value = encoder.encode(frames[index]);
        index += 1;
        return { done: false, value };
      },
      releaseLock: () => undefined,
    }),
  };
  return { ok: true, status: 200, body } as unknown as Response;
}

function envelope(type: string, data: Record<string, unknown>): string {
  const payload = JSON.stringify({
    event_id: `e-${type}`,
    run_id: "r1",
    request_id: "q1",
    occurred_at: "2026-01-01T00:00:00.000Z",
    type,
    data,
  });
  return `event: ${type}\ndata: ${payload}\n\n`;
}

describe("App 用户可见流程", () => {
  it("未登录时显示登录表单和医疗安全提示", async () => {
    vi.stubGlobal("fetch", vi.fn(async (input: RequestInfo | URL) => {
      const url = String(input);
      if (url === "/v1/auth/me") {
        return jsonResponse(401, { type: "about:blank", title: "Authentication required", status: 401, code: "AUTH_REQUIRED", request_id: "q" });
      }
      if (url === "/healthz") {
        return jsonResponse(200, { service: "gateway", status: "ok", core: "ok", agent: "ok" });
      }
      throw new Error(`未预期的请求: ${url}`);
    }));

    render(<App />);
    await screen.findByLabelText("登录标识");
    expect(screen.getByRole("note").textContent).toBe(
      "本助手仅提供健康信息参考，不构成诊断或治疗建议。模型可能出错；如症状严重、突然恶化或存在危险，请立即联系当地急救服务或合格医疗人员。",
    );
    expect(screen.queryByRole("button", { name: "新建会话" })).toBeNull();
  });

  it("登录→新建会话→发送→流式回复→历史可见且发送键恢复", async () => {
    let messages: Message[] = [];
    const conversations: { conversation_id: string; participants: unknown[]; created_at: string }[] = [];
    vi.stubGlobal("crypto", { randomUUID: () => "00000000-0000-4000-8000-000000000001" });
    vi.stubGlobal("fetch", vi.fn(async (input: RequestInfo | URL, init?: RequestInit) => {
      const url = String(input);
      const method = (init?.method ?? "GET").toUpperCase();
      if (url === "/v1/auth/me") {
        return jsonResponse(401, { type: "about:blank", title: "Authentication required", status: 401, code: "AUTH_REQUIRED", request_id: "q" });
      }
      if (url === "/healthz") {
        return jsonResponse(200, { service: "gateway", status: "ok", core: "ok", agent: "ok" });
      }
      if (url === "/v1/auth/login" && method === "POST") {
        return jsonResponse(200, { principal_id: "u1", display_name: "Alice 合成", memberships: [] });
      }
      if (url === "/v1/conversations" && method === "GET") {
        return jsonResponse(200, { conversations });
      }
      if (url === "/v1/conversations" && method === "POST") {
        const conversation = { conversation_id: "c1", participants: [], created_at: "2026-01-01T00:00:00.000Z" };
        conversations.push(conversation);
        return jsonResponse(201, conversation);
      }
      if (url.startsWith("/v1/conversations/c1/messages")) {
        return jsonResponse(200, { messages });
      }
      if (url === "/v1/conversations/c1/runs" && method === "POST") {
        messages = [userMessage, assistantMessage];
        return jsonResponse(202, { run_id: "r1", events_url: "/v1/runs/r1/events", status: "accepted" });
      }
      if (url === "/v1/runs/r1/events") {
        return sseResponse([
          envelope("run.started", { status: "running" }),
          envelope("message.delta", { text: "这是模拟回复：" }),
          envelope("message.delta", { text: "你好" }),
          envelope("run.completed", { message_id: "m-assistant" }),
        ]);
      }
      throw new Error(`未预期的请求: ${method} ${url}`);
    }));

    render(<App />);

    fireEvent.change(await screen.findByLabelText("登录标识"), { target: { value: "alice" } });
    fireEvent.change(screen.getByLabelText("密码"), { target: { value: "password-1" } });
    fireEvent.click(screen.getByRole("button", { name: "登录" }));

    await screen.findByRole("button", { name: "退出登录" });
    expect(screen.getByRole("note").textContent).toBe(
      "本助手仅提供健康信息参考，不构成诊断或治疗建议。模型可能出错；如症状严重、突然恶化或存在危险，请立即联系当地急救服务或合格医疗人员。",
    );
    fireEvent.click(screen.getByRole("button", { name: "新建会话" }));

    const composer = await screen.findByPlaceholderText("输入消息，Enter 发送，Shift+Enter 换行");
    fireEvent.change(composer, { target: { value: "你好" } });
    fireEvent.click(screen.getByRole("button", { name: "发送" }));

    await waitFor(() => {
      expect(screen.getAllByText(/这是模拟回复：/).length).toBeGreaterThan(0);
    });
    await waitFor(() => {
      expect(screen.getAllByText("这是模拟回复：你好").length).toBeGreaterThan(0);
    });
    await waitFor(() => {
      expect(screen.getByRole("button", { name: "发送" })).toBeTruthy();
    });
    expect(screen.getAllByText("你好").length).toBeGreaterThan(0);
  });

  it("长会话分页：默认最新一页，点击加载更早补齐且不重复", async () => {
    const makeMessage = (id: string, content: string, index: number): Message => ({
      message_id: id,
      conversation_id: "c1",
      sender:
        index % 2 === 0
          ? { type: "principal", principal_id: "u1" }
          : { type: "assistant" },
      addressed_to:
        index % 2 === 0 ? { type: "assistant" } : { type: "principal", principal_id: "u1" },
      content,
      state: "completed",
      created_at: `2026-01-01T00:00:0${index}.000Z`,
    });
    const all = [1, 2, 3, 4, 5, 6].map((index) => makeMessage(`m${index}`, `分页消息 ${index}`, index));
    const pages: Record<string, { messages: Message[]; next_cursor?: string }> = {
      "": { messages: [all[4], all[5]], next_cursor: "cur-2" },
      "cur-2": { messages: [all[2], all[3]], next_cursor: "cur-3" },
      "cur-3": { messages: [all[0], all[1]] },
    };

    vi.stubGlobal("fetch", vi.fn(async (input: RequestInfo | URL) => {
      const url = String(input);
      if (url === "/v1/auth/me") {
        return jsonResponse(200, { principal_id: "u1", display_name: "Alice 合成", memberships: [] });
      }
      if (url === "/healthz") {
        return jsonResponse(200, { service: "gateway", status: "ok", core: "ok", agent: "ok" });
      }
      if (url === "/v1/conversations") {
        return jsonResponse(200, {
          conversations: [{ conversation_id: "c1", participants: [], created_at: "2026-01-01T00:00:00.000Z" }],
        });
      }
      if (url.startsWith("/v1/conversations/c1/messages")) {
        const query = url.includes("?") ? url.slice(url.indexOf("?") + 1) : "";
        const cursor = new URLSearchParams(query).get("cursor") ?? "";
        return jsonResponse(200, pages[cursor]);
      }
      throw new Error(`未预期的请求: ${url}`);
    }));

    render(<App />);
    fireEvent.click(await screen.findByRole("button", { name: /AI 会话/ }));

    await screen.findByText("分页消息 5");
    expect(screen.queryByText("分页消息 1")).toBeNull();

    fireEvent.click(screen.getByRole("button", { name: "加载更早" }));
    await screen.findByText("分页消息 3");
    expect(screen.queryByText("分页消息 1")).toBeNull();

    fireEvent.click(screen.getByRole("button", { name: "加载更早" }));
    await screen.findByText("分页消息 1");
    await waitFor(() => {
      expect(screen.queryByRole("button", { name: "加载更早" })).toBeNull();
    });
    expect(screen.getAllByText("分页消息 3").length).toBe(1);
    expect(screen.getAllByText("分页消息 5").length).toBe(1);
  });
});
