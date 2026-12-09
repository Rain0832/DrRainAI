import type { Conversation } from "../types";

interface Props {
  conversations: Conversation[];
  activeId: string | null;
  onSelect: (conversationId: string) => void;
  onCreate: () => void;
  creating: boolean;
}

export function ConversationList({ conversations, activeId, onSelect, onCreate, creating }: Props) {
  return (
    <aside className="conversations" aria-label="会话列表">
      <button type="button" onClick={onCreate} disabled={creating}>
        {creating ? "创建中…" : "新建会话"}
      </button>
      <ul>
        {conversations.map((conversation) => (
          <li key={conversation.conversation_id}>
            <button
              type="button"
              className={conversation.conversation_id === activeId ? "active" : ""}
              onClick={() => onSelect(conversation.conversation_id)}
            >
              <span className="conversation-title">AI 会话</span>
              <span className="conversation-time">
                {new Date(conversation.last_message_at ?? conversation.created_at).toLocaleString()}
              </span>
            </button>
          </li>
        ))}
        {conversations.length === 0 && <li className="empty">暂无会话</li>}
      </ul>
    </aside>
  );
}
