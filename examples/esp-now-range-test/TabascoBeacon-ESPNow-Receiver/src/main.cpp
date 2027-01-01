#include "BeaconNow.h"
#include <math.h>

bool haveSession = false;
uint32_t sessionHi, sessionLo, lastSequence;
uint32_t received = 0, missing = 0, duplicates = 0, invalid = 0;
uint32_t lastRxAt = 0, lastHeartbeat = 0;
int lastRssi = -127;

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\nTabasco Beacon ESP-NOW Receiver v0.1.0");
  setupRadio(RECEIVER_MAC, SENDER_MAC);
  Serial.println("Waiting for authenticated measurements...");
}

bool validMeasurements(const Packet &p) {
  return isfinite(p.temperature) && isfinite(p.humidity) && isfinite(p.pressure) &&
    p.temperature >= -40.0f && p.temperature <= 85.0f &&
    p.humidity >= 0.0f && p.humidity <= 100.0f &&
    p.pressure >= 300.0f && p.pressure <= 1100.0f;
}

void sendAck(const Packet &data) {
  Packet ack = makePacket(ACK, data.sessionHi, data.sessionLo, data.sequence);
  if (!signPacket(ack)) { Serial.println("ACK HMAC error"); return; }
  esp_err_t e = esp_now_send(SENDER_MAC, reinterpret_cast<const uint8_t *>(&ack), sizeof(ack));
  if (e != ESP_OK) Serial.printf("ACK queue error: %s\n", esp_err_to_name(e));
}

void process(const RxItem &item) {
  const Packet &p = item.packet;
  if (!validPacket(p, DATA) || !validMeasurements(p)) {
    ++invalid;
    Serial.printf("Rejected invalid packet (%lu total).\n", (unsigned long)invalid);
    return;
  }
  if (!haveSession || p.sessionHi != sessionHi || p.sessionLo != sessionLo) {
    haveSession = true;
    sessionHi = p.sessionHi; sessionLo = p.sessionLo;
    received = missing = duplicates = 0;
    lastSequence = p.sequence;
    Serial.printf("New sender session %08lX%08lX, starting at #%lu\n",
      (unsigned long)sessionHi, (unsigned long)sessionLo, (unsigned long)p.sequence);
  } else if (p.sequence == lastSequence) {
    ++duplicates;
    sendAck(p); // Confirm duplicate without counting it as a new sample.
    return;
  } else if (p.sequence < lastSequence) {
    ++duplicates; // Old or out-of-order packet in this session.
    return;
  } else {
    missing += p.sequence - lastSequence - 1;
    lastSequence = p.sequence;
  }
  ++received;
  lastRxAt = millis();
  lastRssi = item.rssi;
  sendAck(p);
  Serial.printf("RX #%lu | %.2f C | %.2f %% | %.2f hPa | RSSI %d dBm | RX %lu, GAP %lu, PDR %.1f%%\n",
    (unsigned long)p.sequence, p.temperature, p.humidity, p.pressure, item.rssi,
    (unsigned long)received, (unsigned long)missing,
    100.0 * received / ((double)received + missing));
}

void loop() {
  RxItem item;
  if (xQueueReceive(rxQueue, &item, pdMS_TO_TICKS(100)) == pdTRUE) process(item);
  if ((uint32_t)(millis() - lastHeartbeat) >= 5000) {
    lastHeartbeat = millis();
    if (!haveSession) Serial.println("Waiting: no valid DATA received.");
    else Serial.printf("STATUS: last DATA %lu ms ago | RSSI last %d dBm | RX %lu | GAP %lu | DUP/OLD %lu | INVALID %lu\n",
      (unsigned long)(millis() - lastRxAt), lastRssi,
      (unsigned long)received, (unsigned long)missing,
      (unsigned long)duplicates, (unsigned long)invalid);
  }
}
