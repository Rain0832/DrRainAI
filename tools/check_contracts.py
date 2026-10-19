"""校验 contracts/ 下合同文件的语法与错误码一致性。"""

import json
import re
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
CONTRACTS = ROOT / "contracts"

REQUIRED = [
    "ERROR_CODES.md",
    "openapi/openapi.yaml",
    "openapi/evidence_api.yaml",
    "events/sse-events.md",
    "json-schema/run-event.schema.json",
]


def error_codes_from_md() -> set:
    text = (CONTRACTS / "ERROR_CODES.md").read_text(encoding="utf-8")
    return set(re.findall(r"^\| `([A-Z][A-Z_]*)` \|", text, flags=re.MULTILINE))


def main() -> int:
    errors = []

    for rel in REQUIRED:
        if not (CONTRACTS / rel).is_file():
            errors.append(f"缺少文件: contracts/{rel}")

    if errors:
        print("\n".join(errors))
        return 1

    for path in sorted(CONTRACTS.rglob("*.yaml")):
        try:
            with path.open(encoding="utf-8") as fh:
                yaml.safe_load(fh)
        except yaml.YAMLError as exc:
            errors.append(f"YAML 解析失败: {path.relative_to(ROOT)}: {exc}")

    for path in sorted(CONTRACTS.rglob("*.json")):
        try:
            with path.open(encoding="utf-8") as fh:
                json.load(fh)
        except json.JSONDecodeError as exc:
            errors.append(f"JSON 解析失败: {path.relative_to(ROOT)}: {exc}")

    codes = error_codes_from_md()

    schema = json.loads((CONTRACTS / "json-schema/run-event.schema.json").read_text(encoding="utf-8"))
    schema_codes = set(schema["$defs"]["error"]["properties"]["code"]["enum"])
    for code in sorted(schema_codes - codes):
        errors.append(f"run-event.schema.json 错误码未登记: {code}")

    with (CONTRACTS / "openapi/openapi.yaml").open(encoding="utf-8") as fh:
        openapi = yaml.safe_load(fh)
    problem_codes = set(openapi["components"]["schemas"]["Problem"]["properties"]["code"]["enum"])
    for code in sorted(problem_codes - codes):
        errors.append(f"openapi.yaml 错误码未登记: {code}")

    if errors:
        print("\n".join(errors))
        return 1

    print("合同校验通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
