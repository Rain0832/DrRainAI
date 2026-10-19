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
