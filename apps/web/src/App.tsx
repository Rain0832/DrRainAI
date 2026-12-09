import { useCallback, useEffect, useState } from "react";

import { api, describeError } from "./api";
import { ChatView } from "./components/ChatView";
import { ConversationList } from "./components/ConversationList";
import { LoginForm } from "./components/LoginForm";
import { fetchHealth, type GatewayHealth } from "./health";
import type { Conversation, Principal } from "./types";

type Session = { kind: "loading" } | { kind: "anonymous" } | { kind: "authed"; principal: Principal };

export function App() {
  const [session, setSession] = useState<Session>({ kind: "loading" });
  const [conversations, setConversations] = useState<Conversation[]>([]);
  const [activeId, setActiveId] = useState<string | null>(null);
  const [creating, setCreating] = useState(false);
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    let cancelled = false;
    api
      .me()
      .then((principal) => {
        if (!cancelled) {
          setSession({ kind: "authed", principal });
        }
      })
      .catch(() => {
        if (!cancelled) {
          setSession({ kind: "anonymous" });
        }
      });
    return () => {
      cancelled = true;
    };
  }, []);

  const loadConversations = useCallback(async () => {
    try {
      const list = await api.listConversations();
      setConversations(list.conversations);
    } catch (caught) {
      setError(describeError(caught));
    }
  }, []);

  useEffect(() => {
    if (session.kind === "authed") {
      void loadConversations();
    }
  }, [session.kind, loadConversations]);

  const handleLogin = (principal: Principal) => {
    setError(null);
    setSession({ kind: "authed", principal });
  };

  const handleLogout = async () => {
    try {
      await api.logout();
    } catch {
      // 登出失败也回到未登录界面（会话可能已失效）。
    }
    setConversations([]);
    setActiveId(null);
    setError(null);
    setSession({ kind: "anonymous" });
  };

  const handleCreate = async () => {
    if (creating) {
      return;
    }
    setCreating(true);
    setError(null);
    try {
      const conversation = await api.createConversation(crypto.randomUUID());
      setConversations((prev) => [conversation, ...prev]);
      setActiveId(conversation.conversation_id);
    } catch (caught) {
      setError(describeError(caught));
    } finally {
      setCreating(false);
    }
  };

  const active = conversations.find((conversation) => conversation.conversation_id === activeId) ?? null;

  return (
    <>
      <header>
        <h1>DrRainAI</h1>
        {session.kind === "authed" && (
          <div className="who">
            <span>{session.principal.display_name}</span>
            <button type="button" onClick={() => void handleLogout()}>
              退出登录
            </button>
          </div>
        )}
      </header>
      <aside className="medical-disclaimer" role="note">
        本助手仅提供健康信息参考，不构成诊断或治疗建议。模型可能出错；如症状严重、突然恶化或存在危险，请立即联系当地急救服务或合格医疗人员。
      </aside>
      {error !== null && (
        <p role="alert" className="error">
          {error}
        </p>
      )}
      {session.kind === "loading" && <p className="hint">加载中…</p>}
      {session.kind === "anonymous" && <LoginForm onLogin={handleLogin} />}
      {session.kind === "authed" && (
        <div className="layout">
          <ConversationList
            conversations={conversations}
            activeId={activeId}
            onSelect={setActiveId}
            onCreate={() => void handleCreate()}
            creating={creating}
          />
          {active === null ? (
            <section className="chat placeholder">选择或新建一个会话开始对话。</section>
          ) : (
            <ChatView
              key={active.conversation_id}
              conversation={active}
              principal={session.principal}
              onConversationChanged={() => void loadConversations()}
            />
          )}
        </div>
      )}
      <HealthFooter />
    </>
  );
}

function HealthFooter() {
  const [health, setHealth] = useState<GatewayHealth | null>(null);
  useEffect(() => {
    let cancelled = false;
    fetchHealth()
      .then((value) => {
        if (!cancelled) {
          setHealth(value);
        }
      })
      .catch(() => {
        if (!cancelled) {
          setHealth(null);
        }
      });
    return () => {
      cancelled = true;
    };
  }, []);
  if (health === null) {
    return null;
  }
  return (
    <footer className="health">
      服务状态：网关 {health.status} · Core {health.core} · Agent {health.agent}
    </footer>
  );
}
