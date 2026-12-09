import { expect, test } from "@playwright/test";

// 真浏览器端到端：需要 Gateway/Core/Agent 已启动（tests/e2e/run_e2e.sh 负责编排），
// 并通过环境变量提供合成测试账号（E2E_IDENTIFIER/E2E_PASSWORD）。
const identifier = process.env.E2E_IDENTIFIER ?? "";
const password = process.env.E2E_PASSWORD ?? "";
const hasAccount = identifier !== "" && password !== "";

const composerPlaceholder = "输入消息，Enter 发送，Shift+Enter 换行";

test.describe("登录与会话", () => {
  test.skip(!hasAccount, "缺少 E2E_IDENTIFIER/E2E_PASSWORD");

  test("未登录仅显示登录表单", async ({ page }) => {
    await page.goto("/");
    await expect(page.getByLabel("登录标识")).toBeVisible();
    await expect(page.getByRole("button", { name: "新建会话" })).toHaveCount(0);
  });

  test("窄屏聊天布局可访问且没有横向溢出", async ({ page }) => {
    await page.setViewportSize({ width: 320, height: 720 });
    await page.goto("/");
    await page.getByLabel("登录标识").fill(identifier);
    await page.getByLabel("密码").fill(password);
    await page.getByRole("button", { name: "登录" }).click();
    await page.getByRole("button", { name: "新建会话" }).click();

    await expect(page.getByRole("complementary", { name: "会话列表" })).toBeVisible();
    await expect(page.getByRole("log", { name: "会话消息" })).toBeVisible();
    const composer = page.getByRole("textbox", { name: "聊天消息" });
    await expect(composer).toBeVisible();
    await composer.fill("窄屏测试");
    await composer.focus();
    await page.keyboard.press("Tab");
    await expect(page.getByRole("button", { name: "发送" })).toBeFocused();
    await page.keyboard.press("Shift+Tab");
    const outlineStyle = await composer.evaluate((element) => getComputedStyle(element).outlineStyle);
    expect(outlineStyle).not.toBe("none");
    expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBeLessThanOrEqual(320);
  });

  test("错误密码显示错误提示且不进入应用", async ({ page }) => {
    await page.goto("/");
    await page.getByLabel("登录标识").fill(identifier);
    await page.getByLabel("密码").fill(`${password}-wrong`);
    await page.getByRole("button", { name: "登录" }).click();
    await expect(page.getByRole("alert")).toContainText("Invalid credentials");
    await expect(page.getByRole("button", { name: "退出登录" })).toHaveCount(0);
  });

  test("登录→新建会话→发送→流式回复→刷新后历史仍在", async ({ page }) => {
    await page.goto("/");
    await page.getByLabel("登录标识").fill(identifier);
    await page.getByLabel("密码").fill(password);
    await page.getByRole("button", { name: "登录" }).click();
    await expect(page.getByRole("button", { name: "退出登录" })).toBeVisible();

    await page.getByRole("button", { name: "新建会话" }).click();
    const composer = page.getByPlaceholder(composerPlaceholder);
    await composer.fill("E2E 合成消息");
    await page.getByRole("button", { name: "发送" }).click();

    await expect(page.locator(".bubble.assistant").last()).toContainText("这是模拟回复：E2E 合成消息", {
      timeout: 20_000,
    });
    await expect(page.getByRole("button", { name: "发送" })).toBeVisible({ timeout: 20_000 });

    await page.reload();
    await page.locator(".conversations li button").first().click();
    await expect(page.locator(".bubble").filter({ hasText: "E2E 合成消息" }).first()).toBeVisible();
    await expect(page.locator(".bubble.assistant").last()).toContainText("这是模拟回复：E2E 合成消息");
  });

  test("长会话：默认最新一页，加载更早可见最早消息且不重复", async ({ page }) => {
    test.slow();
    await page.goto("/");
    await page.getByLabel("登录标识").fill(identifier);
    await page.getByLabel("密码").fill(password);
    await page.getByRole("button", { name: "登录" }).click();
    await expect(page.getByRole("button", { name: "退出登录" })).toBeVisible();

    // 经页面上下文直连 API 造 21 条用户消息（不订阅事件流，无需等待模型回复）。
    const conversationId = await page.evaluate(async () => {
      const csrf = document.cookie
        .split(";")
        .map((part) => part.trim())
        .find((part) => part.startsWith("__Host-drrain_csrf="));
      const token = csrf === undefined ? "" : decodeURIComponent(csrf.slice("__Host-drrain_csrf=".length));
      const headers = { "Content-Type": "application/json", "X-CSRF-Token": token };
      const created = await fetch("/v1/conversations", {
        method: "POST",
        headers: { ...headers, "Idempotency-Key": crypto.randomUUID() },
        body: "{}",
      });
      const { conversation_id: id } = (await created.json()) as { conversation_id: string };
      for (let i = 1; i <= 21; i += 1) {
        await fetch(`/v1/conversations/${id}/runs`, {
          method: "POST",
          headers: { ...headers, "Idempotency-Key": crypto.randomUUID() },
          body: JSON.stringify({ message: `分页消息 ${i}` }),
        });
      }
      return id;
    });

    await page.reload();
    const index = await page.evaluate(async (id) => {
      const response = await fetch("/v1/conversations");
      const payload = (await response.json()) as { conversations: { conversation_id: string }[] };
      return payload.conversations.findIndex((conversation) => conversation.conversation_id === id);
    }, conversationId);
    expect(index).toBeGreaterThanOrEqual(0);
    await page.locator(".conversations li button").nth(index).click();

    await expect(page.getByText("分页消息 21", { exact: true })).toBeVisible();
    await expect(page.getByText("分页消息 1", { exact: true })).toHaveCount(0);

    for (let i = 0; i < 6; i += 1) {
      const loadOlder = page.getByRole("button", { name: "加载更早" });
      if (!(await loadOlder.isVisible().catch(() => false))) {
        break;
      }
      await loadOlder.click({ timeout: 5_000 }).catch(() => undefined);
    }

    await expect(page.getByText("分页消息 1", { exact: true })).toBeVisible({ timeout: 15_000 });
    await expect(page.getByText("分页消息 21", { exact: true })).toHaveCount(1);
    await expect(page.getByRole("button", { name: "加载更早" })).toHaveCount(0);
  });
});

test.describe("取消", () => {
  test.skip(!hasAccount, "缺少 E2E_IDENTIFIER/E2E_PASSWORD");
  test.skip(process.env.E2E_TEST_CANCEL !== "1", "E2E_TEST_CANCEL!=1");

  test("发送后立即取消：提示取消并落占位", async ({ page }) => {
    await page.goto("/");
    await page.getByLabel("登录标识").fill(identifier);
    await page.getByLabel("密码").fill(password);
    await page.getByRole("button", { name: "登录" }).click();
    await page.getByRole("button", { name: "新建会话" }).click();

    await page.getByPlaceholder(composerPlaceholder).fill("E2E 取消场景");
    await page.getByRole("button", { name: "发送" }).click();
    await page.getByRole("button", { name: "取消" }).click();

    await expect(page.getByText("本次回复已取消。")).toBeVisible({ timeout: 20_000 });
    await expect(page.getByText("（本次回复未成功，内容未保留）").first()).toBeVisible();
    await expect(page.getByRole("button", { name: "发送" })).toBeVisible({ timeout: 20_000 });
  });
});
