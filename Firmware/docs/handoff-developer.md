# Handoff Developer – WaterControl ESP32-S3

**Hardware di riferimento:** Waveshare ESP32-S3-DEV-KIT-N16R8-U, SKU 34549,
con modulo WROOM-1U-N16R8 (16 MB Flash Quad SPI, 8 MB PSRAM Octal, antenna esterna).
La [mappa hardware](hardware.md) è il riferimento per GPIO e contatti fisici.
Il LED integrato usa GPIO38; GPIO7/GPIO8 sono entrambi gestiti; solo GPIO15 resta una predisposizione non ancora gestita.

## 1. Obiettivo del firmware

Il firmware WaterControl gestisce un impianto idrico composto da:

- contatore idrico con interfaccia RS485
- valvola idraulica pilotata tramite relè
- Waveshare ESP32-S3-DEV-KIT-N16R8-U come unità di controllo
- MQTT per la telemetria e il comando remoto
- Wi‑Fi in modalità AP/STA con captive portal per il setup iniziale

## 2. Stack tecnologico

- ESP-IDF 6.x
- target ESP32-S3
- UART RS485 con modulo transceiver dedicato
- relè o driver di potenza per comando valvola
- MQTT con discovery Home Assistant
- NVS per configurazione persistente
- RAII per lifecycle di risorse hardware e componenti

## 3. Architettura software

### Componenti principali

- `main/main.cpp`: inizializzazione, costanti GPIO e collegamento dei componenti.
- `wc_raii`, `config_store`: risorse hardware e persistenza NVS.
- `meter_panda`: Modbus RTU Panda PWM-S su UART2/RS485.
- `valve_3point`: relè K1/K2 e feedback GPIO7.
- `status_led`: WS2812B integrato su GPIO38.
- `leak_guard`: rilevamento perdite.
- `wifi_manager`, `provisioning`: rete e portale di configurazione.
- `ha_mqtt`: telemetria, comandi e discovery Home Assistant.
- `ota_update`: aggiornamenti firmware via rete.

Dettagli: [indice componenti](../components/README.md).

## 4. Pin hardware verificati

| Funzione | GPIO | Header Waveshare | Stato |
|---|---|---|---|
| K1 direzione | 5 | P1.5 | Implementato, uscita verso ULN2003A |
| K2 abilitazione | 6 | P1.6 | Implementato, uscita verso ULN2003A |
| Feedback APERTA | 7 | P1.7 | Implementato, ingresso attivo basso |
| UART2 TX verso RXD RS485 | 17 | P1.10 | Implementato |
| UART2 RX da TXD RS485 | 18 | P1.11 | Implementato |
| WS2812B integrato | 38 | P2.10 | Implementato, RMT |
| Feedback complementare | 8 | P1.12 | Implementato, ingresso attivo basso e confronto con GPIO7 |
| Pulsante provisioning | 15 | P1.8 | Cablato, non implementato |

Il Waveshare TTL TO RS485 (C) non richiede DE/RE: `GPIO_NUM_NC`.
GPIO35/36/37 sono riservati alla PSRAM; GPIO19/20 alla USB nativa e GPIO43/44
alla console UART0/CH343P. GPIO38 è occupato dal LED e GPIO4 è libero.
Numerazione KiCad, alimentazioni e strapping sono descritti in [hardware.md](hardware.md).
I GPIO sono costanti in `main/main.cpp`, non parametri `.env` o NVS.

## 5. Topic MQTT e Discovery

Prefix applicativo:

```text
watercontrol/<device_id>/
```

Esempi:

```text
watercontrol/esp32s3/valve/set
watercontrol/esp32s3/valve/state
watercontrol/esp32s3/meter/total
watercontrol/esp32s3/meter/flow
watercontrol/esp32s3/availability
```

Discovery HA:

```text
homeassistant/switch/<device_id>_valve/config
homeassistant/sensor/<device_id>_meter_total/config
homeassistant/sensor/<device_id>_meter_flow/config
homeassistant/binary_sensor/<device_id>_fault/config
```

## 6. Regole di integration design

- la valvola va pilotata tramite relè e non direttamente dal GPIO
- il contatore RS485 deve avere una UART dedicata e un driver transceiver corretto
- il contatore va letta con polling periodico e gestione timeout
- la configurazione va mantenuta fuori dal codice hardcoded
- i topic devono essere coerenti con il device_id e il modello di device scelto

## 7. Checklist implementazione

- [x] verificare la mappa pin sulla documentazione N16R8-U e sulla netlist KiCad
- [ ] collaudare i collegamenti e i livelli sulla scheda fisica
- [x] identificare il Waveshare TTL TO RS485 (C), senza DE/RE esterno
- [x] implementare il protocollo Modbus RTU in `meter_panda`
- [ ] collaudare il protocollo con il contatore reale
- [ ] collegare relè e valvola con sicurezza
- [x] implementare NVS, portale e discovery nei componenti correnti
- [ ] collaudare provisioning e discovery sull’impianto
- [ ] testare sta/online/offline
- [ ] testare fail-safe e allarme

## 8. Note di architettura

Il progetto segue il pattern RAII per tutte le risorse hardware e per il lifecycle del sistema. Questo significa:

- inizializzazione in costruttore o setup
- cleanup esplicito in destructor o teardown
- nessuno stato incompleto conservato fuori dal lifecycle di un oggetto
- interfacce semplici e minimale tra componenti

## 9. Rischi principali

- contatore non raggiungibile tramite RS485
- RS485 mal terminato o riferimenti di massa non conformi allo schema di isolamento
- relè non adeguato al carico della valvola
- Wi‑Fi non configurato o broker non raggiungibile
- MQTT discovery non allineato ai nomi delle entità

## 10. Prossimo passo consigliato

Collaudare sulla N16R8-U i componenti già presenti: `meter_panda`, `valve_3point`, `ha_mqtt`, `provisioning` e `status_led`. GPIO7/GPIO8 sono ora letti e confrontati; resta da implementare il pulsante GPIO15; la logica della valvola richiede test hardware reali.
