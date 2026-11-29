---
name: esp-idf-raii-debug
description: Debug di lifetime, ownership, cleanup di task, mutex, timer, handler di eventi e risorse hardware nel codice C++ di WaterControl.
---

# Skill: ESP-IDF RAII Debug

## Scopo
Questa skill aiuta a individuare problemi causati da lifetime non gestiti, ownership ambiguo e cleanup incompleto in codice C++ per ESP-IDF.

## Domande guida
- L'oggetto acquisisce risorse nel costruttore?
- Il distruttore chiude davvero tutto?
- Ci sono puntatori o riferimenti che sopravvivono al lifetime corretto?
- I task, mutex, timer e buffer vengono chiusi prima di uscire dallo scope?

## Aree critiche
- GPIO e periferiche hardware
- handler di eventi Wi-Fi/IP/MQTT e callback esp_timer
- task FreeRTOS
- logica di timeout e buffer di trasmissione

## Pattern consigliati
- guard object per risorse critiche
- cleanup con scope-bound pattern
- evitare puntatori grezzi persistenti dove possibili
- progettare classi con stati espliciti e transizioni controllate

## Regole
- verificare sempre l'ownership di una risorsa prima di usarla
- se un oggetto contiene hardware o task, deve avere un lifecycle chiaro
- preferire correzioni dovute a design del lifetime, non ad hoc workaround
