#pragma once

// ── Delivery status codes ─────────────────────────────────────
#define STATUS_OK      1
#define STATUS_PARTIAL 2
#define STATUS_FAIL    3

typedef struct {
  uint8_t sourceID;
  uint8_t destID;
  uint8_t hopCount;
  uint8_t ttl;
  uint8_t packetID;
  bool    isACK;
  uint8_t status;
  char    payload[64];   // expanded for Week 3: IPFS CIDs are 46+ chars
} Packet;
