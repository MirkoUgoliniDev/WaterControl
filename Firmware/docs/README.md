# Documentazione WaterControl

**Scheda di riferimento:** Waveshare ESP32-S3-DEV-KIT-N16R8-U (SKU 34549),
modulo WROOM-1U-N16R8, 16 MB Flash Quad SPI, 8 MB PSRAM Octal e antenna esterna.
Partire da [hardware.md](hardware.md) per cablaggio e pin riservati, dalla
[scheda tecnica Waveshare](ESP32-S3/Waweshare/Waveshare_ESP32-S3-DEV-KIT-N16R8-U_Caratteristiche.md)
per le fonti e dal [rapporto pin](ESP32-S3/Waweshare/Verifica_pin_WaterControl_2026-09-10.md)
per i controlli eseguiti. GPIO7/GPIO8 sono gestiti; GPIO15 resta predisposto e non ancora gestito dal firmware.

Questa cartella raccoglie la documentazione tecnica del sistema WaterControl, progettato per un ESP32-S3 che gestisce:

- un contatore idrico in bus RS485
- una valvola per il controllo del flusso dell'acqua
- un'interfaccia di controllo remota tramite MQTT verso Home Assistant

Dettagli della lettura congiunta GPIO7/GPIO8: [feedback valvola](valve_feedback.md).

Revisione di robustezza e correzioni: [audit RAII e concorrenza](REVIEW_RAII_CONCURRENCY_2026-09-10.md).
Revisione completa e stato delle correzioni: [rapporto del 25 settembre](REVIEW_COMPLETA_2026-09-25.md).
Controprove e correzioni del secondo giro: [revisione avversariale](REVIEW_AVVERSARIALE_2026-09-25.md).
Verifica IDF/RAII e ulteriori correzioni: [rapporto del 26 settembre](REVIEW_IDF_RAII_2026-09-26.md).
Stalli, OTA e integrazione Home Assistant: [revisione del 20 ottobre](REVIEW_STALLI_HA_2026-10-20.md).
Accesso, credenziali e recupero delle impostazioni: [portale](provisioning.md).

## Obiettivo del sistema

Il firmware sulla devkit Waveshare ha il compito di:

1. leggere i dati del contatore via RS485
2. comandare la valvola in apertura/chiusura
3. pubblicare stato e misure su MQTT
4. ricevere comandi da Home Assistant per apertura/chiusura e gestione automatica
5. mantenere un comportamento sicuro in caso di errori, timeout o guasti
6. aggiornarsi via rete con rollback automatico (vedi [OTA.md](OTA.md))

## Struttura

```text
docs/
├── README.md
├── architecture.md
├── hardware.md
├── firmware.md
├── OTA.md              <- aggiornamento firmware over-the-air
├── status_led.md       <- codici colore/lampeggio del LED di stato
├── testing.md
├── Contatore/
│   ├── README.md
│   └── info.txt
├── Valvola/
│   ├── README.md
│   └── info.txt
└── ...
```

## Architettura funzionale

```text
Home Assistant (MQTT)
        |
        v
ESP32-S3
   |-- RS485 -> Contatore idrico
   |-- GPIO / driver -> Valvola idraulica
   |-- Wi-Fi / MQTT -> broker
   `-- log e diagnosi
```
