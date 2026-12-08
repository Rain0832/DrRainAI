import type { Conversation, ConversationList, MessageList, Principal, RunAccepted } from "./types";

// 与合同一致的问题响应（contracts/openapi/openapi.yaml#Problem）
export interface Problem {
  type: string;
  title: string;
  status: number;
  code: string;
  detail?: string;
  request_id: string;
}

export class ApiError extends Error {
  readonly status: number;
  readonly code: string;

  constructor(problem: Problem) {
    super(problem.detail ? `${problem.title}（${problem.detail}）` : problem.title);
    this.name = "ApiError";
    this.status = problem.status;
    this.code = problem.code;
  }
}

// parseProblem 校验问题响应；非法响应体合成 INTERNAL 以保持稳定错误码。
export function parseProblem(raw: unknown, fallbackStatus: number): Problem {
  if (typeof raw === "object" && raw !== null) {
    const { type, title, status, code, detail, request_id } = raw as Record<string, unknown>;
    if (typeof code === "string" && code !== "") {
      return {
        type: typeof type === "string" ? type : "about:blank",
        title: typeof title === "string" ? title : `HTTP ${fallbackStatus}`,
        status: typeof status === "number" ? status : fallbackStatus,
        code,
        detail: typeof detail === "string" ? detail : undefined,
        request_id: typeof request_id === "string" ? request_id : "",
      };
    }
  }
  return { type: "about:blank", title: `HTTP ${fallbackStatus}`, status: fallbackStatus, code: "INTERNAL", request_id: "" };
}

// csrfToken 读取非 HttpOnly 的 CSRF Cookie（双提交头，见合同安全说明）。
export function csrfToken(): string {
  for (const part of document.cookie.split(";")) {
    const trimmed = part.trim();
    const separator = trimmed.indexOf("=");
    if (separator === -1) {
      continue;
    }
    if (trimmed.slice(0, separator) === "__Host-drrain_csrf") {
      return decodeURIComponent(trimmed.slice(separator + 1));
    }
  }
  return "";
}

interface RequestOptions {
  body?: unknown;
  idempotencyKey?: string;
  signal?: AbortSignal;
}

async function request<T>(method: string, path: string, options: RequestOptions = {}): Promise<T> {
  const headers: Record<string, string> = { Accept: "application/json" };
  if (options.body !== undefined) {
    headers["Content-Type"] = "application/json";
  }
  if (method !== "GET") {
    headers["X-CSRF-Token"] = csrfToken();
  }
  if (options.idempotencyKey !== undefined) {
    headers["Idempotency-Key"] = options.idempotencyKey;
  }
  const response = await fetch(path, {
    method,
    headers,
    credentials: "same-origin",
    body: options.body === undefined ? undefined : JSON.stringify(options.body),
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
  if (response.status === 204) {
    return undefined as T;
  }
  return (await response.json()) as T;
}

export const api = {
  login: (identifier: string, password: string) =>
    request<Principal>("POST", "/v1/auth/login", { body: { identifier, password } }),
  logout: () => request<void>("POST", "/v1/auth/logout"),
  me: () => request<Principal>("GET", "/v1/auth/me"),
  listConversations: () => request<ConversationList>("GET", "/v1/conversations"),
  createConversation: (idempotencyKey: string) =>
    request<Conversation>("POST", "/v1/conversations", { body: {}, idempotencyKey }),
  listMessages: (conversationId: string, options: { cursor?: string } = {}) => {
    const query = new URLSearchParams({ limit: "20" });
    if (options.cursor !== undefined) {
      query.set("cursor", options.cursor);
    }
    return request<MessageList>(
      "GET",
      `/v1/conversations/${encodeURIComponent(conversationId)}/messages?${query.toString()}`,
    );
  },
  createRun: (conversationId: string, message: string, idempotencyKey: string) =>
    request<RunAccepted>("POST", `/v1/conversations/${encodeURIComponent(conversationId)}/runs`, {
      body: { message },
      idempotencyKey,
    }),
  cancelRun: (runId: string) => request<void>("POST", `/v1/runs/${encodeURIComponent(runId)}/cancel`),
};

export function describeError(error: unknown): string {
  if (error instanceof ApiError) {
    return error.message;
  }
  if (error instanceof Error) {
    return error.message;
  }
  return String(error);
}
