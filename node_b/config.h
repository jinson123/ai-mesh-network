#pragma once

// ── Node identity ─────────────────────────────────────────────
#define NODE_ID    2
#define NODE_NAME  "Node B"
#define NODE_ROLE  "ML Endpoint"

// ── WiFi — change these ───────────────────────────────────────
#define WIFI_SSID            "Nothing Phone (2a)_9925"
#define WIFI_PASS            "123456789"
#define WIFI_CHECK_INTERVAL  15000UL

// ── Mesh timing ───────────────────────────────────────────────
#define MAX_RETRY       3
#define RETRY_INTERVAL  5000UL
#define ACK_TIMEOUT     1500UL

// ── Peer MAC addresses ────────────────────────────────────────
static uint8_t NODE_A_MAC[] = {0x00, 0x70, 0x07, 0x2D, 0x31, 0x0C};  // forwarder
static uint8_t NODE_C_MAC[] = {0xA4, 0xF0, 0x0F, 0x6E, 0x29, 0xD8};  // destination
