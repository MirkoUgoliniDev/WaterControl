"""Check actual generated discovery JSON, not a second topic implementation."""
import copy
import json
from pathlib import Path

rows = [json.loads(line) for line in Path(
    "build/host-tests/mqtt-identity-capture.jsonl"
).read_text(encoding="utf-8").splitlines()]
cases = {}
for row in rows:
    scenario = cases.setdefault(row["case"], {})
    assert row["topic"] not in scenario, "Duplicate discovery topic"
    scenario[row["topic"]] = row["payload"]
assert set(cases) == {"before", "after", "same-a", "same-b", "same-c"}
assert all(len(case) == 31 for case in cases.values())

# A name-only edit changes exactly one metadata field. Entity identities,
# discovery/state/availability/command topics and device IDs stay byte-stable.
assert cases["before"].keys() == cases["after"].keys()
for topic, before in cases["before"].items():
    after = cases["after"][topic]
    assert before["dev"]["name"] == "Acqua cucina"
    assert after["dev"]["name"] == 'Acqua "città"\\piano ☔'
    normalized = copy.deepcopy(after)
    normalized["dev"]["name"] = before["dev"]["name"]
    assert normalized == before, "Renaming changed MQTT identity or behavior"

# All three devices may share a display name without sharing discovery topics,
# unique IDs, device identifiers, availability or state/command destinations.
seen = {"topics": set(), "unique_ids": set(), "device_ids": set(), "destinations": set()}
for case in ("same-a", "same-b", "same-c"):
    discovery = cases[case]
    current = {"topics": set(discovery), "unique_ids": set(), "device_ids": set(), "destinations": set()}
    for payload in discovery.values():
        assert payload["dev"]["name"] == "Acqua condivisa"
        assert payload["uniq_id"] not in current["unique_ids"]
        current["unique_ids"].add(payload["uniq_id"])
        current["device_ids"].update(payload["dev"]["ids"])
        for field in ("cmd_t", "stat_t", "avty_t"):
            if field in payload:
                current["destinations"].add(payload[field])
        current["destinations"].update(item["t"] for item in payload.get("avty", []))
    assert len(current["device_ids"]) == 1
    assert len(current["unique_ids"]) == 31
    for kind, values in current.items():
        assert seen[kind].isdisjoint(values), f"Cross-device collision: {kind}"
        seen[kind].update(values)
assert len(seen["unique_ids"]) == 93
print("MQTT rename identity, UTF-8 escaping and three-device discovery isolation passed")
