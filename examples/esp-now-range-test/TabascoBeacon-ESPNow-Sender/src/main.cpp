#include "BeaconNow.h"
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <math.h>

Adafruit_BME280 bme;
uint32_t sessionHi, sessionLo;
uint32_t sequence = 0, sent = 0, confirmed = 0, sensorErrors = 0;

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\nTabasco Beacon ESP-NOW Sender v0.1.0");
  setupRadio(SENDER_MAC, RECEIVER_MAC);
  Wire.begin(21, 22);
  Wire.setClock(100000);
  uint8_t address = 0x76;
  if (!bme.begin(address, &Wire)) {
    address = 0x77;
    if (!bme.begin(address, &Wire)) halt("BME280 not found at 0x76 or 0x77. Check wiring.");
  }
  Serial.printf("BME280 detected at 0x%02X\n", address);
  do {
    sessionHi = esp_random();
    sessionLo = esp_random();
  } while (sessionHi == 0 && sessionLo == 0);
  Serial.printf("Session: %08lX%08lX\n", (unsigned long)sessionHi, (unsigned long)sessionLo);
}

void loop() {
  const uint32_t start = millis();
  float t = bme.readTemperature();
  float h = bme.readHumidity();
  float p = bme.readPressure() / 100.0f; // Pa -> hPa
  if (!isfinite(t) || !isfinite(h) || !isfinite(p) || p <= 0) {
    ++sensorErrors;
    Serial.printf("Invalid BME280 reading; sensor errors=%lu\n", (unsigned long)sensorErrors);
  } else {
    Packet packet = makePacket(DATA, sessionHi, sessionLo, ++sequence);
    packet.temperature = t; packet.humidity = h; packet.pressure = p;
    if (!signPacket(packet)) halt("HMAC calculation failed.");
    ++sent;
    const uint32_t txTime = millis();
    const esp_err_t result = esp_now_send(RECEIVER_MAC,
      reinterpret_cast<const uint8_t *>(&packet), sizeof(packet));
    bool ok = false;
    int ackRssi = -127;
    if (result == ESP_OK) {
      // Only a signed ACK matching the current session and sequence counts.
      while ((uint32_t)(millis() - txTime) < ACK_TIMEOUT_MS) {
        RxItem item;
        if (xQueueReceive(rxQueue, &item, pdMS_TO_TICKS(20)) == pdTRUE &&
            validPacket(item.packet, ACK) &&
            item.packet.sessionHi == sessionHi && item.packet.sessionLo == sessionLo &&
            item.packet.sequence == sequence) {
          ackRssi = item.rssi;
          ok = true;
          break;
        }
      }
    } else {
      Serial.printf("esp_now_send: %s\n", esp_err_to_name(result));
    }
    if (ok) ++confirmed;
    Serial.printf("TX #%lu | %.2f C | %.2f %% | %.2f hPa | ",
      (unsigned long)sequence, t, h, p);
    if (ok) Serial.printf("ACK OK %lu ms, RSSI ACK %d dBm",
      (unsigned long)(millis() - txTime), ackRssi);
    else Serial.print("NO ACK");
    Serial.printf(" | confirmed %lu/%lu (%.1f%%), lost/unconfirmed %lu\n",
      (unsigned long)confirmed, (unsigned long)sent, 100.0 * confirmed / sent,
      (unsigned long)(sent - confirmed));
  }
  const uint32_t elapsed = millis() - start;
  if (elapsed < SEND_INTERVAL_MS) delay(SEND_INTERVAL_MS - elapsed);
}
