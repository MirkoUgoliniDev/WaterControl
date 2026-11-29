---
name: ota-release
description: Preparazione di un rilascio firmware OTA di WaterControl (versione, .bin, manifest JSON) e collaudo al banco di installazione, conferma e rollback. Usare quando si pubblica un nuovo firmware o si testa l'OTA sull'hardware.
---

# Skill: OTA Release e collaudo

## 1. Preparare il rilascio
1. Aggiornare la versione dell'applicazione: `set(PROJECT_VER "x.y.z")` in
   `CMakeLists.txt` (NON `sdkconfig.defaults`, che con `sdkconfig` gia' presente
   non viene riletto). Deve crescere a ogni rilascio: HA confronta
   `installed_version` con `latest_version` (AwesomeVersion). Dopo la build
   verificare la versione nel log di avvio o con `esptool image_info`.
2. Verifiche:
   ```cmd
   tests\host\run.cmd
   ```
   ```powershell
   idf.py build
   ```
   Annotare dimensione immagine e margine dello slot da 4 MiB.
3. Artefatto: `build/<progetto>.bin` (immagine applicativa, NON il merged binary).
4. Manifest su un server raggiungibile dal dispositivo:
   ```json
   {"version": "1.2.0", "url": "http://<host>/watercontrol-1.2.0.bin"}
   ```
   Servire un file nuovo per versione: mai sovrascrivere un .bin gia' pubblicato.

## 2. Collaudo al banco (prima di ogni rilascio sul campo)
Monitor seriale aperto (`idf.py -p COM<X> monitor`) durante tutti i passi.

1. **Installazione da HA**: entita' Firmware -> Installa. Avanzamento visibile,
   riavvio solo a valvola ferma, nuova versione in `installed_version`.
2. **Conferma automatica**: nel log il criterio pieno (o ridotto) e la conferma
   entro i tempi previsti; `ota/status` torna `idle`.
3. **Upload dal browser**: dal portale, con broker spento.
4. **URL diretto**: `mosquitto_pub -t watercontrol/<id>/ota/set -m "http://..."`.
5. **Rollback**: installare un'immagine di prova che non si connette al Wi-Fi
   (SSID errato compilato o criterio forzato a fallire): entro 600 s il
   dispositivo deve tornare alla versione precedente e restare funzionante.
6. **Interruzioni**: staccare la rete a meta' download; staccare
   l'alimentazione a meta' scrittura. Il dispositivo deve riavviarsi sulla
   versione in uso, sessione OTA libera, nuovo tentativo possibile.
7. **Durante un allarme** o una manovra: l'installazione deve attendere,
   mai resettare a valvola in movimento.
8. **Immagine sbagliata**: file non .bin, immagine per altro chip, file troppo
   grande: rifiuto pulito, nessun cambio di slot.

## 3. Criteri di accettazione
- Nessun passo porta a un dispositivo non avviabile o irraggiungibile.
- Ogni rifiuto e' visibile in HA (`ota/status` = failed) e nel log.
- La valvola non cambia stato a causa dell'aggiornamento.
