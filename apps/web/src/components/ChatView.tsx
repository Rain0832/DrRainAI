import { useCallback, useEffect, useRef, useState } from "react";

import { api, describeError } from "../api";
import { streamRunEvents } from "../sse";
import type { Conversation, Message, Principal, RunErrorPayload } from "../types";

interface Running {
  runId: string;
  text: string;
}

interface Outcome {
  terminal: boolean;
  failure: string | null;
}

interface Props {
  conversation: Conversation;
  principal: Principal;
  onConversationChanged: () => void;
}

export function ChatView({ conversation, principal, onConversationChanged }: Props) {
  const conversationId = conversation.conversation_id;
  const [messages, setMessages] = useState<Message[]>([]);
  const [nextCursor, setNextCursor] = useState<string | null>(null);
  const [loadingOlder, setLoadingOlder] = useState(false);
  const [input, setInput] = useState("");
  const [running, setRunning] = useState<Running | null>(null);
  const [error, setError] = useState<string | null>(null);
  const abortRef = useRef<AbortController | null>(null);

  const refresh = useCallback(async () => {
    try {
      const list = await api.listMessages(conversationId);
      setMessages(list.messages);
      setNextCursor(list.next_cursor ?? null);
    } catch (caught) {
      setError(describeError(caught));
    }
  }, [conversationId]);

  const loadOlder = useCallback(async () => {
    if (nextCursor === null || loadingOlder) {
      return;
    }
    setLoadingOlder(true);
    try {
      const list = await api.listMessages(conversationId, { cursor: nextCursor });
      setMessages((prev) => {
        const known = new Set(prev.map((message) => message.message_id));
        return [...list.messages.filter((message) => !known.has(message.message_id)), ...prev];
      });
      setNextCursor(list.next_cursor ?? null);
    } catch (caught) {
      setError(describeError(caught));
    } finally {
      setLoadingOlder(false);
    }
  }, [conversationId, loadingOlder, nextCursor]);

  useEffect(() => {
    setMessages([]);
    setNextCursor(null);
    setError(null);
    setRunning(null);
    setInput("");
    void refresh();
    return () => {
      abortRef.current?.abort();
      abortRef.current = null;
    };
  }, [refresh]);

  const consume = useCallback(async (runId: string): Promise<Outcome> => {
    const controller = new AbortController();
    abortRef.current = controller;
    let terminal = false;
    let failure: string | null = null;
    try {
      await streamRunEvents(runId, {
        signal: controller.signal,
        onEvent: (event) => {
          switch (event.type) {
            case "run.started":
            case "tool.started":
            case "tool.completed":
            case "tool.failed":
              break;
            case "message.delta": {
              const text = (event.data as { text?: string }).text ?? "";
              setRunning((prev) => (prev === null ? prev : { ...prev, text: prev.text + text }));
              break;
            }
            case "run.completed":
              terminal = true;
              break;
            case "run.failed": {
              terminal = true;
              const payload = event.data as { error?: Partial<RunErrorPayload> };
              failure = payload.error?.message ?? payload.error?.code ?? "运行失败";
              break;
            }
            case "run.cancelled":
              terminal = true;
              failure = "本次回复已取消。";
              break;
            default:
              throw new Error(`未知事件类型：${event.type}`);
          }
        },
      });
    } catch (caught) {
      if (caught instanceof DOMException && caught.name === "AbortError") {
        return { terminal, failure: null };
      }
      failure = describeError(caught);
    } finally {
      abortRef.current = null;
    }
    return { terminal, failure };
  }, []);

  const send = useCallback(async () => {
    const content = input.trim();
    if (content === "" || running !== null) {
      return;
    }
    setError(null);
    setInput("");
    const localId = `local-${Date.now()}`;
    setMessages((prev) => [
      ...prev,
      {
        message_id: localId,
        conversation_id: conversationId,
        sender: { type: "principal", principal_id: principal.principal_id },
        addressed_to: { type: "assistant" },
        content,
        state: "completed",
        created_at: new Date().toISOString(),
      },
    ]);
    try {
      const accepted = await api.createRun(conversationId, content, crypto.randomUUID());
      setRunning({ runId: accepted.run_id, text: "" });
      const outcome = await consume(accepted.run_id);
      if (outcome.failure !== null) {
        setError(outcome.failure);
      } else if (!outcome.terminal) {
        setError("事件流意外中断，请重试。");
      }
    } catch (caught) {
      setError(describeError(caught));
    } finally {
      setRunning(null);
      await refresh();
      onConversationChanged();
    }
  }, [conversationId, consume, input, onConversationChanged, principal.principal_id, refresh, running]);

  const cancel = useCallback(async () => {
    if (running === null) {
      return;
    }
    try {
      await api.cancelRun(running.runId);
    } catch (caught) {
      setError(describeError(caught));
    }
  }, [running]);

  const onKeyDown = (event: React.KeyboardEvent<HTMLTextAreaElement>) => {
    if (event.key === "Enter" && !event.shiftKey) {
      event.preventDefault();
      void send();
    }
  };

  return (
    <section className="chat">
      <div className="messages" role="log" aria-label="会话消息">
        {messages.length === 0 && <p className="hint">提交你的第一个问题即可开始。</p>}
        {messages.length > 0 && nextCursor !== null && (
          <button type="button" className="load-older" disabled={loadingOlder} onClick={() => void loadOlder()}>
            {loadingOlder ? "加载中…" : "加载更早"}
          </button>
        )}
        {messages.map((message) => (
          <MessageBubble key={message.message_id} message={message} own={message.sender.principal_id === principal.principal_id} />
        ))}
        {running !== null && (
          <div className="bubble assistant">
            <p>{running.text === "" ? "正在生成…" : running.text}</p>
          </div>
        )}
      </div>
      {error !== null && (
        <p role="alert" className="error">
          {error}
        </p>
      )}
      <div className="composer">
        <textarea
          aria-label="聊天消息"
          value={input}
          rows={3}
          maxLength={20000}
          placeholder="输入消息，Enter 发送，Shift+Enter 换行"
          disabled={running !== null}
          onChange={(event) => setInput(event.target.value)}
          onKeyDown={onKeyDown}
        />
        {running === null ? (
          <button type="button" disabled={input.trim() === ""} onClick={() => void send()}>
            发送
          </button>
        ) : (
          <button type="button" onClick={() => void cancel()}>
            取消
          </button>
        )}
      </div>
    </section>
  );
}

function MessageBubble({ message, own }: { message: Message; own: boolean }) {
  const assistant = message.sender.type === "assistant";
  const failed = message.state === "failed";
  return (
    <div className={`bubble ${assistant ? "assistant" : ""} ${own ? "own" : ""}`}>
      <p>{failed ? "（本次回复未成功，内容未保留）" : message.content}</p>
      <span className="meta">{new Date(message.created_at).toLocaleTimeString()}</span>
    </div>
  );
}
