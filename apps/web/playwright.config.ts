import { defineConfig } from "@playwright/test";

// 使用独立端口，避免误连到本机其他项目已占用的开发服务器（会掩盖本应用的失败）。
// run_e2e.sh 会传入动态选定的空闲端口与协议（https，合同要求 Secure Cookie）；
// 单独运行 npm run e2e 时默认 5199 与 http（此时登录类用例会失败，需自行配置 TLS）。
const port = process.env.E2E_WEB_PORT ?? "5199";
const protocol = process.env.E2E_WEB_PROTOCOL ?? "http";
const baseURL = process.env.E2E_WEB_URL ?? `${protocol}://127.0.0.1:${port}`;

export default defineConfig({
  testDir: "./e2e",
  timeout: 30_000,
  retries: process.env.CI ? 1 : 0,
  reporter: "list",
  use: {
    baseURL,
    ignoreHTTPSErrors: true,
    trace: "retain-on-failure",
  },
  webServer: {
    command: `npm run dev -- --host 127.0.0.1 --port ${port} --strictPort`,
    url: baseURL,
    ignoreHTTPSErrors: true,
    reuseExistingServer: false,
    timeout: 60_000,
  },
});
