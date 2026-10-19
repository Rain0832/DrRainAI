import { describe, expect, it } from "vitest";

import { parseHealth } from "./health";

describe("parseHealth", () => {
  it("解析合法响应", () => {
    expect(parseHealth({ service: "gateway", status: "ok", core: "ok", agent: "ok" })).toEqual({
      service: "gateway",
      status: "ok",
      core: "ok",
      agent: "ok",
    });
  });

  it("缺字段时抛错", () => {
    expect(() => parseHealth({ service: "gateway" })).toThrow();
  });

  it("非对象时抛错", () => {
    expect(() => parseHealth("oops")).toThrow();
  });
});
