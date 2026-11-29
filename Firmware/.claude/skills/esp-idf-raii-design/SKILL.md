---
name: esp-idf-raii-design
description: Progettazione in stile RAII di classi C++ per risorse hardware, task, timer e mutex in WaterControl (components/wc_raii).
---

# Skill: ESP-IDF RAII Design

## Scopo
Questa skill guida la progettazione di classi e risorse in stile RAII per applicazioni ESP-IDF, con attenzione alle risorse hardware e ai componenti del firmware.

## Principi applicati
- Resource acquisition is initialization
- ogni risorsa deve essere proprietà dell'oggetto che la controlla
- cleanup automatico tramite distruttore
- evitare state invalidi e gestione manuale fragile

## Esempi applicati al progetto
- wrapper per GPIO / LED WS2812
- wrapper per task o timer con start/stop automatici
- wrapper per mutex e queue
- classi che gestiscono valvola, contatore RS485 e client MQTT con cleanup al termine del lifetime

## Checklist
- costruttore: inizializza lo stato completo
- distruttore: rilascia risorse e interrompe attivazioni
- nessun accesso a oggetti già distrutti
- nessuna risorsa lasciata in uso fuori scope
- codice chiaro, locale e testabile

## Regole di progetto
- preferire oggetti con lifetime chiaro e limitato
- evitare `std::unique_ptr` / wrapper custom se non necessario al progetto
- mantenere semplificazione e leggibilità anche su embedded
