# Architettura del sistema

**Hardware di riferimento:** Waveshare ESP32-S3-DEV-KIT-N16R8-U, SKU 34549,
con modulo WROOM-1U-N16R8 (16 MB Flash Quad SPI, 8 MB PSRAM Octal, antenna esterna).
La [mappa hardware](hardware.md) è il riferimento per GPIO e contatti fisici.
Il LED integrato usa GPIO38; GPIO7/GPIO8 sono entrambi gestiti; solo GPIO15 resta una predisposizione non ancora gestita.

## Obiettivo

Il sistema WaterControl controlla un impianto idrico dotato di:

- contatore idrico con interfaccia RS485
- valvola per la chiusura/apertura del flusso dell'acqua
- Waveshare ESP32-S3-DEV-KIT-N16R8-U come unità di controllo
- integrazione MQTT verso Home Assistant

## Componenti principali

- Waveshare ESP32-S3-DEV-KIT-N16R8-U: controller principale
- Waveshare TTL TO RS485 (C): UART2 su GPIO17/18, direzione automatica senza DE/RE
- relè: comando della valvola idraulica
- valvola idraulica: attuatore per interrompere il flusso
- driver di potenza: gestione del relè e sicurezza del circuito
- Wi-Fi / MQTT: telemetria e comandi remoti
- logging e diagnostica: seriale, watchdog e stato di sistema

## Flusso logico

1. L'ESP32-S3 legge i dati del contatore via RS485.
2. Elabora il valore di misura e lo converte in dati applicativi.
3. Valuta lo stato del relè e della valvola in base a logica di sicurezza e comando remoto.
4. Pubblica su MQTT i valori del contatore, lo stato della valvola e gli allarmi.
5. Riceve comandi MQTT da Home Assistant per aprire/chiudere o bloccare la valvola.
6. Il comando verso la valvola passa sempre tramite relè e non direttamente dal GPIO.

## Schema concettuale

```text
Home Assistant (MQTT broker)
            |
            v
     ESP32-S3 controller
      |------------------------|
      |                        |
      |-- UART RS485 --> Contatore idrico
      |-- GPIO --> Relè --> Valvola idraulica
      `-- MQTT telemetry / commands
```

## Requisiti funzionali

- lettura del contatore con polling o evento programmato
- gestione robusta del bus RS485
- comando sicuro della valvola tramite relè
- pubblicazione MQTT per Home Assistant
- gestione di timeout e errori di comunicazione
- stato di allarme in caso di valvola in errore o contatore non raggiungibile
