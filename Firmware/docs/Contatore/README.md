# Contatore acqua RS485

Nel progetto: Panda PWM-S collegato alla **Waveshare ESP32-S3-DEV-KIT-N16R8-U**
tramite **Waveshare TTL TO RS485 (C)**. UART2 TX GPIO17/P1.10 verso RXD,
RX GPIO18/P1.11 da TXD; DE/RE non assegnato. Usare [hardware.md](../hardware.md)
per alimentazioni, riferimenti isolati e cablaggio.

## Scopo

Il contatore misura il consumo idrico e comunica tramite bus seriale RS485, in genere con protocollo Modbus RTU.

## Caratteristiche tipiche

- contatore ultrasonico a flusso
- uscita seriale RS485
- misurazione volumetrica e diagnostica
- supporto a bus multi-drova o punto-to-point in base al modello

## Requisiti di integrazione

- interfaccia UART2 dedicata sulla devkit Waveshare, con transceiver RS485 isolato
- terminazione 120 Ω se richiesta dal bus
- decodifica del frame Modbus / protocollo del contatore
- lettura periodica di registri come volume, flusso e stato

## Obiettivo nel progetto

L’ESP32-S3 legge il contatore e pubblica i valori su MQTT in modo che Home Assistant possa visualizzarli e monitorarli.
