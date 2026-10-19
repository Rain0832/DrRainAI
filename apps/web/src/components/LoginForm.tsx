import { useState } from "react";

import { api, describeError } from "../api";
import type { Principal } from "../types";

interface Props {
  onLogin: (principal: Principal) => void;
}

export function LoginForm({ onLogin }: Props) {
  const [identifier, setIdentifier] = useState("");
  const [password, setPassword] = useState("");
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const submit = async (event: React.FormEvent) => {
    event.preventDefault();
    if (busy || identifier === "" || password === "") {
      return;
    }
    setBusy(true);
    setError(null);
    try {
      onLogin(await api.login(identifier, password));
    } catch (caught) {
      setError(describeError(caught));
    } finally {
      setBusy(false);
    }
  };

  return (
    <main className="login">
      <h1>DrRainAI</h1>
      <p className="hint">MVP 不开放注册，账号由管理员手工创建。</p>
      <form onSubmit={submit}>
        <label>
          登录标识
          <input
            value={identifier}
            autoComplete="username"
            onChange={(event) => setIdentifier(event.target.value)}
          />
        </label>
        <label>
          密码
          <input
            type="password"
            value={password}
            autoComplete="current-password"
            onChange={(event) => setPassword(event.target.value)}
          />
        </label>
        <button type="submit" disabled={busy || identifier === "" || password === ""}>
          {busy ? "登录中…" : "登录"}
        </button>
      </form>
      {error !== null && (
        <p role="alert" className="error">
          {error}
        </p>
      )}
    </main>
  );
}
