export interface GatewayHealth {
  service: string;
  status: string;
  core: string;
  agent: string;
}

export function parseHealth(raw: unknown): GatewayHealth {
  if (typeof raw !== "object" || raw === null) {
    throw new Error("health 响应不是对象");
  }
  const { service, status, core, agent } = raw as Record<string, unknown>;
  if (
    typeof service !== "string" ||
    typeof status !== "string" ||
    typeof core !== "string" ||
    typeof agent !== "string"
  ) {
    throw new Error("health 响应字段缺失");
  }
  return { service, status, core, agent };
}

export async function fetchHealth(): Promise<GatewayHealth> {
  const response = await fetch("/healthz");
  if (!response.ok) {
    throw new Error(`网关返回 HTTP ${response.status}`);
  }
  return parseHealth(await response.json());
}
