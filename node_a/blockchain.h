#pragma once
// ══════════════════════════════════════════════════════════════
//  blockchain.h  —  SHA-256 hash-chained ledger (LittleFS)
//  Each node maintains its own local audit trail.
//  Format: newline-delimited JSON (one block per line)
// ══════════════════════════════════════════════════════════════
#include "mbedtls/md.h"
#include <LittleFS.h>

#define BC_FILE  "/chain.ndjson"
#define BC_MAX   80   // prune oldest when exceeded

// ── SHA-256 helper ────────────────────────────────────────────
String bcHash(String input) {
  uint8_t raw[32];
  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 0);
  mbedtls_md_starts(&ctx);
  mbedtls_md_update(&ctx, (const uint8_t*)input.c_str(), input.length());
  mbedtls_md_finish(&ctx, raw);
  mbedtls_md_free(&ctx);
  String hex = "";
  for (int i = 0; i < 32; i++) { char b[3]; sprintf(b, "%02x", raw[i]); hex += b; }
  return hex;
}

// ── Read last hash from chain ─────────────────────────────────
String bcLastHash() {
  File f = LittleFS.open(BC_FILE, "r");
  if (!f) return String("0000000000000000");
  String last = "";
  while (f.available()) { String l = f.readStringUntil('\n'); if (l.length() > 10) last = l; }
  f.close();
  int hi = last.indexOf("\"h\":\""); if (hi < 0) return String("0000000000000000");
  hi += 5; int he = last.indexOf("\"", hi);
  return last.substring(hi, he);
}

// ── Count blocks ──────────────────────────────────────────────
int bcCount() {
  File f = LittleFS.open(BC_FILE, "r");
  if (!f) return 0;
  int n = 0;
  while (f.available()) { String l = f.readStringUntil('\n'); if (l.length() > 10) n++; }
  f.close(); return n;
}

// ── Add a block ───────────────────────────────────────────────
void bcAdd(uint8_t senderID, String event, String data) {
  int    idx  = bcCount();
  String prev = bcLastHash();
  unsigned long ts = millis() / 1000;
  data.replace("\"", "'"); event.replace("\"", "'");
  String content = String(idx) + String(ts) + String(senderID) + event + data + prev;
  String hash    = bcHash(content);
  String line = "{\"i\":" + String(idx) +
                ",\"t\":" + String(ts) +
                ",\"s\":" + String(senderID) +
                ",\"e\":\"" + event + "\"" +
                ",\"d\":\"" + data  + "\"" +
                ",\"p\":\"" + prev  + "\"" +
                ",\"h\":\"" + hash  + "\"}";
  File f = LittleFS.open(BC_FILE, "a");
  if (f) { f.println(line); f.close(); }
}

// ── Get full chain as JSON array ──────────────────────────────
String bcGetJSON() {
  File f = LittleFS.open(BC_FILE, "r");
  if (!f) return "[]";
  String json = "["; bool first = true;
  while (f.available()) {
    String line = f.readStringUntil('\n'); line.trim();
    if (line.length() > 10) { if (!first) json += ","; json += line; first = false; }
  }
  f.close(); return json + "]";
}

// ── Verify chain integrity ────────────────────────────────────
bool bcVerify() {
  File f = LittleFS.open(BC_FILE, "r");
  if (!f) return true;
  String prevHash = "0000000000000000";
  while (f.available()) {
    String line = f.readStringUntil('\n'); line.trim();
    if (line.length() < 10) continue;
    int pi = line.indexOf("\"p\":\""); if (pi < 0) continue;
    pi += 5; int pe = line.indexOf("\"", pi);
    if (line.substring(pi, pe) != prevHash) { f.close(); return false; }
    int hi = line.indexOf("\"h\":\""); if (hi < 0) continue;
    hi += 5; int he = line.indexOf("\"", hi);
    prevHash = line.substring(hi, he);
  }
  f.close(); return true;
}

// ── Genesis block (call once at startup if file missing) ──────
void bcInit() {
  if (!LittleFS.exists(BC_FILE))
    bcAdd(0, "GENESIS", "AI MESH node initialized");
}
