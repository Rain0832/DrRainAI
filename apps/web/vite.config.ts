import { readFileSync } from "node:fs";

import react from "@vitejs/plugin-react";
import { defineConfig } from "vitest/config";

// E2E_TLS_CERT/E2E_TLS_KEY：端到端启用 https。合同要求 __Host- 前缀 Secure Cookie，
// 浏览器不会在 http 源上存储此类 Cookie（本地与 CI 均如此）。
const tlsCert = process.env.E2E_TLS_CERT;
const tlsKey = process.env.E2E_TLS_KEY;
const https = tlsCert && tlsKey ? { cert: readFileSync(tlsCert), key: readFileSync(tlsKey) } : undefined;

export default defineConfig({
  plugins: [react()],
  test: {
    exclude: ["e2e/**", "node_modules/**", "dist/**"],
  },
  server: {
    https,
    proxy: {
      "/healthz": "http://127.0.0.1:8080",
      "/v1": "http://127.0.0.1:8080",
    },
  },
});
