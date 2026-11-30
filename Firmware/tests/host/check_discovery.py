import json
from pathlib import Path
rows=[json.loads(line) for line in Path("build/host-tests/mqtt-capture.jsonl").read_text(encoding="utf-8").splitlines()]
entities={row["uniq_id"]:row for row in rows if "uniq_id" in row}
assert len(entities)==len([row for row in rows if "uniq_id" in row]), "Duplicate discovery unique_id"
assert len(entities) == 31, "Unexpected discovery entity count"
valve = entities["watercontrol_valve"]
assert valve["cmd_t"].endswith("valve/set") and valve["stat_t"].endswith("valve/state")
assert (valve["pl_open"], valve["pl_cls"]) == ("OPEN", "CLOSE")
assert (valve["stat_open"], valve["stat_opening"], valve["stat_clsd"], valve["stat_closing"]) == ("open", "opening", "closed", "closing")
assert valve["dev_cla"] == "water" and "pl_on" not in valve
assert entities["watercontrol_leak_volume"]["stat_cla"] == "measurement"
assert "dev_cla" not in entities["watercontrol_leak_volume"]  # water ammette solo total*
for diag in ("uptime", "heap", "largest_block", "min_free", "mqtt_dropped", "meter_errors", "meter_status", "ota_status"):
    assert entities[f"watercontrol_{diag}"]["ent_cat"] == "diagnostic", diag
assert "ent_cat" not in entities["watercontrol_total"]
assert entities["watercontrol_valve_feedback"]["stat_t"].endswith("valve/feedback")
assert entities["watercontrol_valve_feedback_fault"]["stat_t"].endswith("valve/feedback_fault")
assert entities["watercontrol_valve_feedback_fault"]["dev_cla"] == "problem"
assert entities["watercontrol_valve_feedback_fault"]["ent_cat"] == "diagnostic"
assert entities["watercontrol_valve_reset_fault"]["cmd_t"].endswith("valve/reset_fault")
assert entities["watercontrol_valve_reset_fault"]["pl_prs"] == "PRESS"
assert entities["watercontrol_valve_reset_fault"]["ent_cat"] == "config"
exercise_button = entities["watercontrol_valve_exercise"]
assert exercise_button["cmd_t"].endswith("valve/exercise/run") and exercise_button["pl_prs"] == "PRESS"
assert exercise_button["ent_cat"] == "config"
seized = entities["watercontrol_valve_seized"]
assert seized["stat_t"].endswith("valve/seized") and seized["dev_cla"] == "problem"
assert (seized["pl_on"], seized["pl_off"]) == ("ON", "OFF") and "ent_cat" not in seized
exercise_state = entities["watercontrol_valve_exercise_result"]
assert exercise_state["stat_t"].endswith("valve/exercise") and exercise_state["ent_cat"] == "diagnostic"
for row in entities.values():
    assert row["dev"]["name"] == 'Acqua "casa"\\test'
assert entities["watercontrol_total"]["unit_of_meas"] == "m\u00b3"
assert entities["watercontrol_total"]["stat_cla"] == "total_increasing"
assert entities["watercontrol_flow"]["dev_cla"] == "volume_flow_rate"
assert entities["watercontrol_temperature"]["unit_of_meas"] == "\u00b0C"
assert entities["watercontrol_pressure"]["unit_of_meas"] == "bar"
assert entities["watercontrol_total"]["avty_mode"] == "all"
assert len(entities["watercontrol_total"]["avty"]) == 2
assert entities["watercontrol_leak_enable"]["stat_t"].endswith("leak/enabled")
auto_close = entities["watercontrol_leak_auto_close"]
assert auto_close["stat_t"].endswith("leak/auto_close") and auto_close["cmd_t"].endswith("leak/auto_close/set")
assert (auto_close["pl_on"], auto_close["pl_off"], auto_close["ent_cat"]) == ("ON", "OFF", "config")
assert entities["watercontrol_leak"]["stat_t"].endswith("leak/alarm")
assert entities["watercontrol_fw"]["pl_inst"] == "INSTALL"
assert rows[-1]["update_percentage"] is None and rows[-1]["in_progress"] is False
print(f"{len(entities)} discovery payloads: feedback diagnostics, JSON escaping, units, availability, commands and OTA reset passed")
