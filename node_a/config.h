#pragma once

// ── Node identity ─────────────────────────────────────────────
#define NODE_ID    1
#define NODE_NAME  "Node A"
#define NODE_ROLE  "Relay Hub"

// ── WiFi AP (Node A creates its own hotspot) ──────────────────
#define WIFI_SSID            "Nothing Phone (2a)_9925"
#define WIFI_PASS            "123456789"
#define AP_SSID              "AI-MESH-NODE-A"
#define AP_PASS              "mesh1234"
#define WIFI_CHECK_INTERVAL  15000UL

// ── Mesh timing ───────────────────────────────────────────────
#define MAX_RETRY       3
#define RETRY_INTERVAL  5000UL
#define ACK_TIMEOUT     1500UL

// ── Peer MAC addresses ────────────────────────────────────────
static uint8_t NODE_B_MAC[] = {0xB0, 0xCB, 0xD8, 0x9B, 0xC6, 0x04};
static uint8_t NODE_C_MAC[] = {0xA4, 0xF0, 0x0F, 0x6E, 0x29, 0xD8};
