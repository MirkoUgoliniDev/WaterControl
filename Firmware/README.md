# WaterControl

Firmware ESP-IDF 6.1 per **Waveshare ESP32-S3-DEV-KIT-N16R8-U (SKU 34549)**:
contatore Panda PWM-S su RS485, valvola Caleffi 644248, protezione perdite,
MQTT/Home Assistant e portale locale di configurazione.

La devkit monta **ESP32-S3-WROOM-1U-N16R8**, antenna esterna, **16 MB Flash Quad SPI
e 8 MB PSRAM Octal**. Target di compilazione: `esp32s3`.

## Hardware di riferimento

- Relè K1/K2 (bobine 12 V) tramite PC817 U6/U7 e ULN2003A: GPIO5/GPIO6, alto = eccitato; feedback ausiliario attivo basso: GPIO7.
- Waveshare TTL TO RS485 (C): UART2 TX su GPIO17 verso RXD, RX su GPIO18 da TXD;
  direzione automatica, DE/RE = `GPIO_NUM_NC`.
- LED WS2812B integrato: GPIO38, driver RMT; nessun LED esterno necessario.
- GPIO7/GPIO8 sono letti e confrontati con filtro temporale; GPIO15 (pulsante) è cablato ma non ancora gestito.

Per contatti fisici, alimentazione e pin riservati usare la
[mappa hardware](docs/hardware.md). Caratteristiche della scheda e fonti sono in
[Waveshare N16R8-U](docs/ESP32-S3/Waweshare/Waveshare_ESP32-S3-DEV-KIT-N16R8-U_Caratteristiche.md).

## Struttura principale

- `main/main.cpp`: inizializzazione, costanti GPIO e collegamento dei componenti.
- `components/`: [componenti software](components/README.md).
- `sdkconfig.defaults`: configurazione di base; `sdkconfig`: configurazione effettiva.
- `partitions.csv`: due slot OTA da 4 MiB, NVS e storage nella Flash da 16 MB.
- `docs/`: [documentazione e collaudo](docs/README.md).

## Compilazione e primo caricamento

In una shell con ESP-IDF 6.1 disponibile:

```powershell
. $env:IDF_PATH\export.ps1
idf.py build
idf.py -p COMx flash monitor
```

Sostituire `COMx` con la porta effettiva. La USB-C espone i percorsi CH343P/UART0
e USB nativa: vedere [test e debug](docs/testing.md).
Il target è già `esp32s3`; `idf.py set-target esp32s3` serve in una nuova
configurazione o per correggere un target diverso, e rigenera la configurazione.
Verificare al boot 16 MB Flash e 8 MB PSRAM con antenna esterna collegata.

## Configurazione e aggiornamenti

Wi-Fi, broker e parametri applicativi sono gestiti dal portale e salvati in NVS.
I GPIO sono costanti in `main/main.cpp`: `.env.example` è un promemoria e non
viene caricato automaticamente dal firmware. Consultare [firmware](docs/firmware.md),
[LED di stato](docs/status_led.md) e [OTA](docs/OTA.md).

Il [portale](docs/provisioning.md) richiede utente `admin` e password del dispositivo.
La [revisione RAII e concorrenza](docs/REVIEW_RAII_CONCURRENCY_2026-09-10.md)
documenta correzioni, test e limiti delle verifiche.
