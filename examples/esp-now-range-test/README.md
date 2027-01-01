# Tabasco Beacon ESP-NOW Range Test v0.1.0

Prototipo da banco e per prove di portata. Nessuna connessione a router, Internet o API.
ESP32 classico con antenna esterna, Arduino IDE 2.x e board package **esp32 by Espressif Systems 3.x**.
Board: ESP32 Dev Module (se il produttore indica una board specifica, usa quella).
Serial Monitor: 115200 baud. Upload: 115200 in caso di problemi.
Antennas: collega i pigtail e le antenne prima di alimentare; non scollegarli a radio attiva.

## Installazione
1. Estrai lo ZIP. Conserva le due cartelle con nomi originali. Apri i rispettivi file .ino.
2. Library Manager: installa Adafruit BME280 Library (con Adafruit Unified Sensor e Adafruit BusIO).
3. Sender BME280: VCC -> 3V3, GND -> GND, SDA -> GPIO21, SCL -> GPIO22. Indirizzo 0x76 o 0x77 rilevato automaticamente. Se presenti CSB/SDO, configura I2C secondo il breakout (CSB alto, SDO definisce l'indirizzo). Ricevitore: nessun sensore. Alimentazione USB. Se CP2102 non rilevato, cavo dati e driver Silicon Labs.
4. Flash BeaconSender e BeaconReceiver ognuno sulla propria scheda, inizialmente con MAC a zero.
   Monitor seriale a 115200, premere EN se necessario. Entrambi stampano "My STA MAC" e aspettano il reset.
5. Inserisci i MAC stampati in BeaconNow.h (SENDER_MAC e RECEIVER_MAC) come 6 byte esadecimali.
   Esempio: AA:BB:CC:DD:EE:FF diventa {0xAA,0xBB,0xCC,0xDD,0xEE,0xFF}.
   Copia l'intero BeaconNow.h modificato nell'altra cartella, sovrascrivendo quello identico.
6. Ricarica entrambi gli sketch. Accendi prima il receiver, poi il sender.
7. Controlla che il receiver stampi RX, RSSI, RX/GAP e PDR e il sender mostri ACK OK.
8. Scollega il sender dal PC e alimentalo con power bank USB-C. Il nuovo avvio ha un nuovo session ID.
   Il receiver resta connesso al monitor seriale. Prova a 1, 25, 50, 100, 200 m in linea di vista.
   Almeno 60 pacchetti per distanza; annota RSSI e GAP/PDR. Antenne verticali, lontane da terreno/metallo.
   I gap si vedono solo dopo il ritorno di un pacchetto; lo status indica da quanto manca una lettura.
   Il sender misura conferme end-to-end, non solo il collegamento in andata. Nessuna ritrasmissione volontaria.
9. Se vuoi provare un errore chiave, modifica un solo byte HMAC_KEY sul sender, lasciando LMK identica:
   il receiver non deve accettare misure e il sender non riceve ACK. Ripristina la chiave e riflasha.
   Puoi anche provare una LMK diversa, quindi ripristinarla.

## Sicurezza e limiti
Canale 6 fisso, unicast cifrato CCMP con PMK e LMK a 16 byte, whitelist MAC, HMAC-SHA256 troncato
a 16 byte con chiave separata, verificato sui dati e sull'ACK. Chiavi casuali generate per questo ZIP,
identiche nelle due copie del file; non pubblicarle o riutilizzarle in produzione.
Il controllo del MAC non è autenticazione da solo. HMAC autentica il contenuto, non lo cifra.
Sessione casuale per avvio e contatore progressivo: scarta duplicati e pacchetti vecchi nella sessione attuale.
Non è una protezione anti-replay persistente tra riavvii/cambi di sessione; per prodotto reale aggiungere
provisioning sicuro, sessioni autenticate o contatori persistenti, rotazione e protezione delle chiavi in flash.
Non protegge dal jamming radio o dalla manomissione fisica. Il test invia ogni 2s finché alimentato,
senza deep sleep né modalità LR. Nessun timestamp UTC: non c'è NTP; si usa sessione/sequenza per il test.
Il payload binario di 48 byte usa layout ESP32; per una rete reale definire serializzazione esplicita.
Il receiver non accoda su storage né invia dati al cloud.

## Esempio di output (simulato)
Receiver:
RX #42 | 20.43 C | 57.20 % | 1009.64 hPa | RSSI -72 dBm | RX 41, GAP 1, PDR 97.6%
Sender:
TX #42 | 20.43 C | 57.20 % | 1009.64 hPa | ACK OK 8 ms, RSSI ACK -70 dBm | confirmed 41/42 (97.6%), lost/unconfirmed 1

La PDR del receiver considera i pacchetti dal primo osservato all'ultimo osservato nella sessione;
non misura le perdite prima del primo o dopo l'ultimo. Per la percentuale end-to-end,
usare il riepilogo del sender osservando la seriale (o una futura telemetria di diagnostica).

## Riferimenti
- https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html
- https://learn.adafruit.com/adafruit-bme280-humidity-barometric-pressure-temperature-sensor-breakout/arduino-test

Codice predisposto per Arduino-ESP32 3.x. Non verificato su hardware reale.
