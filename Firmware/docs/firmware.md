# Firmware

## Piattaforma

WaterControl usa **Waveshare ESP32-S3-DEV-KIT-N16R8-U**, SKU 34549, con modulo
**ESP32-S3-WROOM-1U-N16R8** e antenna esterna. L'ambiente corrente è ESP-IDF 6.1,
target `esp32s3`; Flash 16 MB in DIO a 80 MHz, PSRAM 8 MB Octal a 80 MHz.
La [mappa hardware](hardware.md) definisce GPIO, header e vincoli della scheda.

## Struttura del codice

`main/main.cpp` crea i componenti e collega callback e comandi. Le risorse
hardware sono gestite dai wrapper `wc_raii` e dai componenti con lifecycle RAII.

Il contatore e la protezione locale vengono avviati prima dei servizi di rete.
La connessione Wi-Fi prosegue tramite eventi, senza un'attesa DHCP nel main;
MQTT viene creato quando la rete acquisisce un IP. Il router assente non aggiunge
quindi la precedente pausa di 30 secondi all'avvio dell'acquisizione.

| Componente | Responsabilità |
|---|---|
| `meter_panda` | Modbus RTU del Panda PWM-S, UART2 su GPIO17/18, DE/RE non assegnato |
| `valve_3point` | K1/K2 su GPIO5/6, feedback GPIO7 attivo basso, corsa configurata a 10 s |
| `status_led` | WS2812B integrato su GPIO38, protocollo generato via RMT |
| `leak_guard` | Rilevamento perdite e richiesta di chiusura |
| `config_store` | Configurazione persistente in NVS |
| `wifi_manager`, `provisioning` | Wi-Fi STA/AP e portale HTTP di configurazione |
| `ha_mqtt` | Telemetria, comandi e discovery Home Assistant |
| `ota_update` | Aggiornamenti OTA e coordinamento del riavvio |

I dettagli dei componenti sono in [components/README.md](../components/README.md).
GPIO8 (`FB_CHIUSA`, contatto complementare) è letto insieme a GPIO7, con filtro
di 400 ms e diagnostica delle incoerenze. GPIO15 (pulsante provisioning) resta
predisposto ma non letto. Il contatto complementare non prova la chiusura completa
della valvola. Dettagli: [feedback valvola](valve_feedback.md).

## Configurazione

- I GPIO sono definiti in `main/main.cpp`, non sono parametri NVS o `.env`.
- `sdkconfig.defaults` contiene i defaults; la build utilizza `sdkconfig`.
- `partitions.csv` è dimensionato per Flash da 16 MB con due slot OTA da 4 MiB.
- Il portale salva rete, broker e parametri applicativi tramite `config_store`.
- UART0 su GPIO43/44 è la console principale a 115200 baud; USB Serial/JTAG
  su GPIO19/20 è la console secondaria. Entrambe condividono circuiti onboard.

Non assegnare GPIO35/36/37: sono riservati alla PSRAM Octal. GPIO38 è già
occupato dal LED, GPIO4 è libero. Il firmware non richiede una tastiera USB HID
o un servizio BLE GATT.

## Verifica

Seguire [testing.md](testing.md) per compilazione, console e collaudo fisico.
Usare `ESP_LOGx`, timeout e diagnostica dei componenti; la verifica statica dei
pin non sostituisce le prove di avvio, relè, feedback e comunicazione RS485.
Per aggiornamenti via rete vedere [OTA.md](OTA.md).

## Recupero dopo un errore di comunicazione

L'allarme `meter_silent` resta visibile fino al riconoscimento, ma quando
tornano letture valide la protezione ricomincia a valutare volume e durata.
Il superamento di una soglia sostituisce il diagnostico con l'allarme di
perdita e richiede la chiusura se `leak_auto_close` è abilitato. L'opzione si
imposta dal portale o dallo switch Home Assistant `Chiusura automatica perdite`
(`leak/auto_close/set`, stato in `leak/auto_close`), che la applica subito e la
salva in NVS (`lk_close`). Vale per gli allarmi successivi: attivarla con un
allarme già presente non muove la valvola. Un intervallo
senza dati interrompe l'episodio: non viene conteggiato come flusso continuo.
La riapertura e il riavvio applicativo restano bloccati dall'allarme memorizzato.

La finestra di silenzio viene calcolata dalla stessa configurazione sanitizzata
usata dal contatore. È almeno 300 secondi e comprende la pausa di polling,
il budget delle transazioni e dei retry, più 5 secondi di margine. Un polling
regolare di 5, 10 o 60 minuti non viene quindi scambiato per un'interruzione.
Un polling lento resta meno tempestivo: le soglie di perdita vengono valutate
quando arriva una nuova lettura, non fra due campioni.

Per i comandi valvola ordinari, l'ultima destinazione sostituisce quella ancora
pendente. Se il worker ha già acquisito una manovra, la destinazione successiva
rimane accodata. Le chiusure forzate conservano la precedenza.
La coda applicativa riserva uno spazio all'ultima destinazione valvola, oltre
ai 16 comandi ausiliari. Una raffica OTA non può espellere quel comando. L'ordine
rispetto agli acknowledge già accettati viene mantenuto; se la coda ausiliaria
è piena, viene rifiutato il nuovo comando ausiliario e registrato l'errore.

Il timer di recupero Wi-Fi viene verificato all'inizializzazione e resta attivo
per tutta la sessione STA. Con IP acquisito non avvia riconnessioni; senza rete
ritenta anche quando l'AP di riserva non è riuscito ad avviarsi.
Anche i fallimenti immediati di `esp_wifi_connect()` consumano il budget dei
tentativi, senza attendere un evento di disconnessione. La risposta
`ESP_ERR_WIFI_STATE` non viene conteggiata come un nuovo fallimento.
La perdita del lease IP mentre la radio resta associata invalida la disponibilità
e attiva l'AP di recupero. Un evento LOST_IP tardivo non annulla un indirizzo già
riacquisito; GOT_IP chiude l'AP di riserva.
