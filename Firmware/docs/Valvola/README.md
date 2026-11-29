# Valvola idraulica

Il riferimento di progetto è Caleffi 644248, comandata dalla
**Waveshare ESP32-S3-DEV-KIT-N16R8-U** tramite ULN2003A e due relè:
K1 direzione su GPIO5/P1.5, K2 abilitazione su GPIO6/P1.6.
Il feedback ausiliario GPIO7/P1.7 e il contatto complementare GPIO8/P1.12 sono
letti come ingressi attivi bassi e confrontati dopo un filtro di stabilità di 400 ms. Vedere [hardware.md](../hardware.md)
e il [driver valvola](../../components/valve_3point/README.md).

## Scopo

La valvola interrompe o permette il flusso dell'acqua in base a comandi locali o remoti.

## Tipologia

- valvola a motore / elettrovalvola
- comando ON/OFF o modulazione in base al tipo
- segnalazione stato aperto/chiuso
- eventuale protezione e feedback meccanico

## Requisiti di integrazione

- driver di potenza adeguato al carico
- stato di sicurezza in caso di mancanza di alimentazione
- eventuale circuito di feedback per rilevare la posizione
- gestione con GPIO o relè pilotato dal microcontrollore

## Obiettivo nel progetto

L’ESP32-S3 comanda la valvola in modo sicuro, tramite logica di controllo e comando MQTT da Home Assistant.
