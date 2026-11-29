---
name: ha-field-test
description: Procedura di collaudo al banco e sul campo di WaterControl con broker MQTT e Home Assistant reali (discovery, comandi valvola, allarme perdita, perdita rete/broker, OTA e rollback). Usare quando si prepara o si esegue un test sull'hardware.
---

# Skill: Collaudo con Home Assistant

## Prerequisiti
- Firmware compilato con `idf.py build`, test host superati (`tests\host\run.cmd`).
- Scheda Waveshare ESP32-S3-DEV-KIT-N16R8-U; porta COM identificata (CH343P/UART0).
- Broker Mosquitto (add-on HA o esterno) con utente dedicato.
- Al banco: valvola collegata a K1/K2 (GPIO5/6) **senza** impianto in pressione,
  oppure lampade/relè di prova; contatore Panda su RS485 (GPIO17/18).

## Strumenti
```powershell
idf.py -p COM<X> flash monitor
```
```bash
mosquitto_sub -h <broker> -u <u> -P <p> -v -t 'watercontrol/#' -t 'homeassistant/#'
mosquitto_pub -h <broker> -u <u> -P <p> -t 'watercontrol/<id>/valve/set' -m CLOSE
```
In HA: Impostazioni -> Dispositivi -> MQTT -> WaterControl; Strumenti per
sviluppatori -> Stati; log HA filtrato su `homeassistant.components.mqtt`.

## Sequenza di collaudo (registrare esito e log per ogni passo)

1. **Primo avvio / provisioning**: AP di configurazione, salvataggio Wi-Fi e
   MQTT, riavvio, connessione. Annotare i minimi di stack loggati.
2. **Discovery**: tutte le entita' compaiono sotto un unico dispositivo, nessun
   errore "Invalid config" nel log HA, nessuna entita' `switch` legacy.
3. **Valvola**: OPEN/CLOSE da HA; stato `opening`/`closing` durante la corsa,
   stato finale coerente con il feedback (GPIO7/8). Cronometrare la corsa.
4. **Comando retained**: pubblicare `CLOSE` con `-r` su `valve/set`, riavviare
   il dispositivo: il comando NON deve essere eseguito. Poi cancellarlo
   (`-r -n`).
5. **Allarme perdita**: simulare flusso continuo / volume oltre soglia (o
   abbassare temporaneamente le soglie): la valvola chiude, `Allarme perdita`
   ON, un OPEN da HA viene rifiutato finche' non si fa `Riconosci allarme`.
   Prima attivare `Chiusura automatica perdite` (switch in configurazione):
   lo stato `leak/auto_close` diventa ON e resta tale dopo un riavvio. Con lo
   switch OFF la stessa perdita da' solo l'allarme, senza chiusura.
6. **Contatore scollegato**: staccare l'RS485: sensori del contatore
   `unavailable`, `meter_silent` secondo configurazione, nessun crash.
7. **Broker giu'**: fermare Mosquitto 2 minuti; la logica locale (allarme e
   chiusura) continua; alla ripresa stato ripubblicato senza duplicati.
8. **Riavvio HA**: riavviare HA; le entita' tornano con lo stato corrente.
9. **Wi-Fi giu'**: spegnere l'AP; nessun reset spurio; riconnessione automatica.
10. **Mancanza alimentazione** durante la corsa: al riavvio lo stato e'
    `unknown` o coerente con il feedback, mai un `open` inventato.
11. **OTA**: aggiornamento da HA (entita' Firmware), conferma dell'immagine;
    poi un'immagine che non si connette deve tornare indietro (rollback).
12. **Durata**: almeno 48 h al banco osservando `diag/heap`,
    `diag/largest_block`, `diag/min_free`, `diag/mqtt_dropped`,
    `diag/meter_errors`, `uptime` (nessun reset inatteso).

Automazioni HA pronte per il collaudo (allarme perdita, valvola anomala,
dispositivo offline) e checklist della prima accensione con RS485:
`docs/REVIEW_PRECOLLAUDO_2026-10-25.md`.

## Criteri di accettazione
- Nessun reset inatteso, nessun `mqtt_dropped` crescente a regime.
- Ogni comando eseguito una sola volta, stato in HA coerente entro pochi secondi.
- In ogni scenario di guasto la valvola resta chiusa o va in chiusura, mai in
  apertura non comandata.
