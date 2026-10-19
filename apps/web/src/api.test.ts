import { describe, expect, it } from "vitest";

import { ApiError, describeError, parseProblem } from "./api";

describe("parseProblem", () => {
  it("解析合法问题响应", () => {
    const problem = parseProblem(
      {
        type: "about:blank",
        title: "Run not found",
        status: 404,
        code: "RUN_NOT_FOUND",
        detail: "运行不存在",
        request_id: "rid-1",
      },
      404,
    );
    expect(problem.code).toBe("RUN_NOT_FOUND");
    expect(problem.detail).toBe("运行不存在");
    expect(problem.request_id).toBe("rid-1");
  });

  it("非法响应体合成 INTERNAL", () => {
    const problem = parseProblem("oops", 500);
    expect(problem.code).toBe("INTERNAL");
    expect(problem.status).toBe(500);
  });

  it("缺 code 时合成 INTERNAL", () => {
    const problem = parseProblem({ title: "x" }, 502);
    expect(problem.code).toBe("INTERNAL");
    expect(problem.status).toBe(502);
  });
});

describe("describeError", () => {
  it("ApiError 使用问题详情", () => {
    const error = new ApiError(parseProblem({ title: "Forbidden", status: 403, code: "FORBIDDEN" }, 403));
    expect(describeError(error)).toContain("Forbidden");
  });

  it("未知值可转为字符串", () => {
    expect(describeError("boom")).toBe("boom");
  });
});
