#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <mbedtls/md.h>
#include <stddef.h>
#include <string.h>

// Same configuration on both devices. Replace both zero MACs with
// the STA MAC addresses printed at boot. Never commit production keys.
static constexpr uint8_t SENDER_MAC[6]   = {0x0, 0x0, 0x0, 0x0, 0x0, 0x0};
static constexpr uint8_t RECEIVER_MAC[6] = {0x0, 0x0, 0x0, 0x0, 0x0, 0x0};
static constexpr uint8_t CHANNEL = 6;
static constexpr uint32_t SEND_INTERVAL_MS = 2000;
static constexpr uint32_t ACK_TIMEOUT_MS = 700;

// Random test keys generated for this two-device kit.
// Keep exactly the same bytes in both copies of this header.
static constexpr uint8_t PMK[16] = {
  0x49, 0x71, 0x93, 0x45, 0x55, 0xD5, 0x34, 0x79, 0xF1, 0xB6, 0xF8, 0x0C, 0xE4, 0x68, 0x8F, 0x23
};
static constexpr uint8_t LMK[16] = {
  0x97, 0x3B, 0x40, 0xD8, 0x69, 0x9D, 0x72, 0x4B, 0x2A, 0x0D, 0xC1, 0xC1, 0x04, 0xEE, 0xBB, 0x60
};
static constexpr uint8_t HMAC_KEY[32] = {
  0xF4, 0xF4, 0xEF, 0xF9, 0x1B, 0xB6, 0x56, 0x35, 0x9D, 0xD5, 0x69, 0x85, 0x85, 0x00, 0xB0, 0xE3, 0x88, 0x68, 0x0F, 0xBD, 0x78, 0xA1, 0x33, 0x2E, 0xCC, 0xC0, 0x3A, 0x11, 0x8B, 0xDC, 0x20, 0x23
};

static constexpr uint32_t MAGIC = 0x54424E31; // Tabasco Beacon NOW v1
static constexpr uint8_t VERSION = 1;
enum PacketType : uint8_t { DATA = 1, ACK = 2 };

// Both targets are classic ESP32 (little-endian, IEEE-754 float).
// For a production protocol use explicitly serialized fields.
struct Packet {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint16_t reserved;
  uint32_t sessionHi;
  uint32_t sessionLo;
  uint32_t sequence;
  float temperature;
  float humidity;
  float pressure;
  uint8_t tag[16];
};
static_assert(sizeof(Packet) == 48, "Unexpected packet size");
static_assert(offsetof(Packet, tag) == 32, "Unexpected packet layout");

struct RxItem {
  Packet packet;
  int rssi;
};

static QueueHandle_t rxQueue = nullptr;
static uint8_t localMac[6] = {};
static uint8_t allowedPeer[6] = {};

static void halt(const char *message) {
  Serial.println(message);
  while (true) delay(1000);
}
static void check(esp_err_t result, const char *operation) {
  if (result != ESP_OK) {
    Serial.printf("%s: %s (%d)\n", operation, esp_err_to_name(result), (int)result);
    halt("Initialization failed. Reset after fixing the configuration.");
  }
}
static void printMac(const char *label, const uint8_t *mac) {
  Serial.printf("%s%02X:%02X:%02X:%02X:%02X:%02X\n", label,
    mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
static bool isZeroMac(const uint8_t *mac) {
  const uint8_t zeros[6] = {};
  return memcmp(mac, zeros, 6) == 0;
}

// Authenticate the header and all measurement fields with a distinct key.
// ESP-NOW also encrypts/authenticates the unicast frame using CCMP.
static bool calculateTag(const Packet &p, uint8_t out[32]) {
  const auto *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (!md) return false;
  return mbedtls_md_hmac(md, HMAC_KEY, sizeof(HMAC_KEY),
    reinterpret_cast<const unsigned char *>(&p), offsetof(Packet, tag), out) == 0;
}
static bool signPacket(Packet &p) {
  uint8_t digest[32];
  if (!calculateTag(p, digest)) return false;
  memcpy(p.tag, digest, sizeof(p.tag));
  return true;
}
static bool validPacket(const Packet &p, uint8_t expectedType) {
  if (p.magic != MAGIC || p.version != VERSION || p.type != expectedType ||
      p.reserved != 0 || p.sequence == 0 ||
      (p.sessionHi == 0 && p.sessionLo == 0)) return false;
  uint8_t digest[32];
  if (!calculateTag(p, digest)) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < sizeof(p.tag); ++i) diff |= p.tag[i] ^ digest[i];
  return diff == 0;
}
static Packet makePacket(uint8_t type, uint32_t hi, uint32_t lo, uint32_t seq) {
  Packet p = {};
  p.magic = MAGIC; p.version = VERSION; p.type = type;
  p.sessionHi = hi; p.sessionLo = lo; p.sequence = seq;
  return p;
}

// Arduino-ESP32 3.x / ESP-IDF 5.x receive callback.
// Copy only, and process crypto/serial output outside the Wi-Fi task.
static void onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (!info || !info->src_addr || !info->des_addr || !data || !rxQueue ||
      len != (int)sizeof(Packet) ||
      memcmp(info->src_addr, allowedPeer, 6) != 0 ||
      memcmp(info->des_addr, localMac, 6) != 0) return;
  RxItem item = {};
  memcpy(&item.packet, data, sizeof(Packet));
  item.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : -127;
  xQueueSend(rxQueue, &item, 0); // Full queue: drop instead of blocking Wi-Fi.
}

static void setupRadio(const uint8_t *expectedOwnMac, const uint8_t *peerMac) {
  WiFi.persistent(false);
  if (!WiFi.mode(WIFI_STA)) halt("Cannot start WiFi STA.");
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);
  delay(100);
  check(esp_wifi_get_mac(WIFI_IF_STA, localMac), "esp_wifi_get_mac");
  printMac("My STA MAC: ", localMac);

  if (isZeroMac(expectedOwnMac) || isZeroMac(peerMac))
    halt("Enter SENDER_MAC and RECEIVER_MAC in BeaconNow.h, then upload again.");
  if (memcmp(localMac, expectedOwnMac, 6) != 0)
    halt("Local MAC does not match this role. Check BeaconNow.h.");
  if (memcmp(localMac, peerMac, 6) == 0)
    halt("Sender and receiver MAC addresses must be different.");

  memcpy(allowedPeer, peerMac, 6);
  printMac("Peer STA MAC: ", allowedPeer);
  check(esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE), "esp_wifi_set_channel");
  check(esp_wifi_set_ps(WIFI_PS_NONE), "esp_wifi_set_ps");
  rxQueue = xQueueCreate(12, sizeof(RxItem));
  if (!rxQueue) halt("Cannot allocate receive queue.");

  check(esp_now_init(), "esp_now_init");
  check(esp_now_set_pmk(PMK), "esp_now_set_pmk");
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, allowedPeer, 6);
  memcpy(peer.lmk, LMK, sizeof(LMK));
  peer.channel = CHANNEL;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = true;
  check(esp_now_add_peer(&peer), "esp_now_add_peer");
  check(esp_now_register_recv_cb(onReceive), "esp_now_register_recv_cb");
  Serial.printf("Ready: channel %u, encrypted unicast + HMAC, %u-byte packets.\n",
    CHANNEL, (unsigned)sizeof(Packet));
}
