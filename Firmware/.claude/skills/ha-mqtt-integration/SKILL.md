---
name: ha-mqtt-integration
description: Revisione e validazione dell'integrazione MQTT/Home Assistant di WaterControl (discovery, availability, comandi, update OTA). Usare dopo ogni modifica a components/ha_mqtt, ai topic o alle entita', e prima di un collaudo.
---

# Skill: Home Assistant MQTT Integration

## Scopo
Verificare che la discovery e i topic di `components/ha_mqtt` siano accettati da
Home Assistant e che lo stato mostrato in HA corrisponda sempre allo stato reale
di valvola, contatore e protezione perdite.

## Workflow

1. **Inventario**: confrontare la tabella topic in `components/ha_mqtt/ha_mqtt.hpp`
   con `publish_discovery()` in `ha_mqtt.cpp` e con i publish chiamati da
   `main/main.cpp`. Ogni `stat_t` deve avere un publisher, ogni `cmd_t` una
   subscribe e un ramo in `on_data()`.
2. **Chiavi discovery**: ogni abbreviazione usata deve comparire in
   `homeassistant/components/mqtt/abbreviations.py` (sorgente HA, branch `dev`).
   Le abbreviazioni sbagliate sono silenziose lato dispositivo e fanno
   rifiutare la config lato HA (log HA: "Invalid config for mqtt").
3. **Semantica sensori**: device_class/unit/state_class coerenti
   (vedi agente `ha-mqtt-integration-expert`).
4. **Comandi**: retained ignorati, payload esatti, nessun blocco nel task MQTT,
   interblocco con allarme perdita.
5. **Test host**:
   ```cmd
   tests\host\run.cmd
   tests\host\run.cmd --asan
   ```
   `check_discovery.py` valida la cattura `build/host-tests/mqtt-capture.jsonl`
   generata da `mqtt_test`: aggiornarlo quando cambia il numero o il contenuto
   delle entita'.
6. **Build firmware** (PowerShell, ESP-IDF 6.1 attivato):
   ```powershell
   idf.py build
   ```

## Validazione contro HA reale
Vedi skill `ha-field-test`. Senza HA disponibile, con un broker Mosquitto:
```bash
mosquitto_sub -h <broker> -u <user> -P <pass> -v -t 'homeassistant/#' -t 'watercontrol/#'
```
e controllare che ogni config sia JSON valido (`python -m json.tool`).

## Regole
- Non cambiare `uniq_id` o `device_id` esistenti: creerebbe entita' duplicate.
- Rimuovere entita' dismesse con payload vuoto retained sul vecchio topic config.
- Allarmi e stato valvola: QoS 1 retained. Comandi: mai retained.
- Ogni modifica a discovery deve aggiornare `check_discovery.py` e `mqtt_test.cpp`.
