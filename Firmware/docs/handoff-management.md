# Handoff Management – WaterControl ESP32-S3

**Hardware di riferimento:** Waveshare ESP32-S3-DEV-KIT-N16R8-U, SKU 34549,
con modulo WROOM-1U-N16R8 (16 MB Flash Quad SPI, 8 MB PSRAM Octal, antenna esterna).
La [mappa hardware](hardware.md) è il riferimento per GPIO e contatti fisici.
Il LED integrato usa GPIO38; GPIO7/GPIO8 sono entrambi gestiti; solo GPIO15 resta una predisposizione non ancora gestita.

## 1. Summary

Il progetto WaterControl mira a realizzare un contatore intelligente e controllabile per impianti idrici, basato su un ESP32-S3. L’unità legge i dati del contatore tramite RS485, gestisce una valvola idraulica tramite relè e integra le informazioni in Home Assistant tramite MQTT.

## 2. Obiettivi business

- rilevazione precisa del consumo idrico
- controllo remoto della valvola
- maggiore sicurezza di impianto
- monitoraggio centralizzato in Home Assistant
- configurazione iniziale semplice via captive portal
- architettura scalabile per future funzionalità

## 3. Vantaggi del design

- modularità: ogni funzionalità è isolata in un componente
- affidabilità: la gestione delle risorse è semplificata e controllata
- manutenzione: logica e hardware sono separati
- integrazione: MQTT discovery riduce il lavoro di configurazione in Home Assistant
- sicurezza: la valvola è pilotata tramite relè e non direttamente dal microcontrollore

## 4. Elementi chiave del sistema

- contatore idrico digitale via RS485
- Waveshare ESP32-S3-DEV-KIT-N16R8-U come controller del sistema
- relè per comando della valvola idraulica
- stato e comando via MQTT
- provisioning iniziale Wi‑Fi tramite access point locale

## 5. Rischi da monitorare

- comunicazione RS485 instabile
- protocollo contatore non compatibile
- valvola e relè non dimensionati correttamente
- Wi‑Fi non identificato o broker MQTT non raggiungibile
- problemi di allineamento dispositivi e discovery Home Assistant

## 6. Roadmap proposta

### Fase 1 – Prototipo funzionale
- setup hardware base
- lettura contatore via RS485
- comando valvola tramite relè
- pubblicazione minima su MQTT

### Fase 2 – Integrazione Home Assistant
- discovery MQTT
- automazione per stato e controllo valvola
- dashboard e monitoraggio

### Fase 3 – Provviste e sicurezza
- NVS per configurazione
- captive portal per Wi‑Fi
- gestione allarmi e fail-safe

### Fase 4 – Validazione sul campo
- installazione in ambiente reale
- test di operatività e stabilità
- eventuali correttivi funzionali

## 7. Stato attuale

Il firmware contiene già i componenti per RS485, valvola, MQTT, NVS, portale,
LED integrato e OTA. La mappa GPIO è stata verificata sulla documentazione
Waveshare N16R8-U e sulla netlist KiCad il 10 settembre 2026.

Restano il collaudo fisico dell'insieme, la verifica delle condizioni di errore
e l'implementazione del pulsante GPIO15. GPIO7/GPIO8 sono già gestiti. La verifica documentale
non certifica il funzionamento al banco o sul campo.

## 8. Decisione management

Il progetto è valido come base di sviluppo per un dispositivo industriale IoT di controllo idrico. Il lavoro successivo deve concentrarsi su:

- integrazione hardware definitiva
- protocollo contatore reale
- validazione funzionale in laboratorio
- test di installazione e monitoraggio

## 9. Conclusione

Il sistema ha una chiara direzione tecnica e una proposta di valore concreta: un modulo intelligente per monitorare il consumo idrico e controllare il flusso automaticamente, con integrazione IoT moderna verso Home Assistant e provisioning semplice attraverso Wi‑Fi.
