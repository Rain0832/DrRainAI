export interface Membership {
  tenant_id: string;
  tenant_type: "platform" | "hospital";
  role: "patient" | "doctor" | "hospital_admin" | "platform_admin";
}

export interface Principal {
  principal_id: string;
  display_name: string;
  memberships: Membership[];
}

export interface Participant {
  type: "principal" | "assistant";
  principal_id?: string;
}

export interface Conversation {
  conversation_id: string;
  participants: Participant[];
  created_at: string;
  last_message_at?: string;
}

export interface ConversationList {
  conversations: Conversation[];
  next_cursor?: string;
}

export interface Message {
  message_id: string;
  conversation_id: string;
  sender: Participant;
  addressed_to: Participant;
  content: string;
  state: "completed" | "failed";
  created_at: string;
}

export interface MessageList {
  messages: Message[];
  next_cursor?: string;
}

export interface RunAccepted {
  run_id: string;
  events_url: string;
  status: "accepted";
}

export interface RunErrorPayload {
  code: string;
  message: string;
  retryable: boolean;
}

export interface RunEventEnvelope {
  event_id: string;
  run_id: string;
  request_id: string;
  occurred_at: string;
  type: string;
  data: unknown;
}
