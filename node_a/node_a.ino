// ════════════════════════════════════════════════════════════
//  NODE A  —  AI MESH  |  Relay Hub
//  Week 1: WiFi detection + LittleFS web dashboard
//
//  Files:
//    config.h     — NODE_ID, MACs, SSID/PASS, timing
//    packet.h     — Packet struct + status codes
//    mesh.h       — ESP-NOW relay logic
//    webserver.h  — WiFi check + WebServer + API handlers
//    data/        — HTML / CSS / JS (upload via LittleFS tool)
// ════════════════════════════════════════════════════════════

#include <esp_now.h>
#include <esp_wifi.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>

#include "config.h"
#include "packet.h"

// ── ESP-NOW state ─────────────────────────────────────────────
Packet        storedPacket, ackBuffer;
volatile bool newPacket   = false;
volatile bool gotAck      = false;
bool          ackReceived = false;
uint8_t       ackStatus   = 0;
uint8_t       currentPktID = 0;
unsigned long sendTime, ackTime;
bool          isSending   = false;

bool          pendingToC = false;
Packet        pendingPktC;
unsigned long lastRetryC = 0;

bool          pendingToB = false;
Packet        pendingPktB;
unsigned long lastRetryB = 0;

// ── WiFi / Web server state ───────────────────────────────────
enum NodeMode { MODE_MESH, MODE_WIFI };
NodeMode      currentMode   = MODE_MESH;
WebServer     server(80);
String        logBuffer     = "";
unsigned long lastWiFiCheck = 0;

// ── Relay stats (read by webserver.h) ────────────────────────
int    fwdCount    = 0;
String inputMessage = "";

// ── CID inbox (received from mesh) ───────────────────────────
#define MAX_CIDS 10
String   receivedCIDs[MAX_CIDS];
int      cidCount = 0;

// ── Week 4: Group broadcast delivery tracking ─────────────────
uint8_t       bcastPktID     = 0;
bool          bcastActive    = false;
bool          bcastHasResult = false;
unsigned long bcastSentAt    = 0;
volatile bool bcastAck1      = false;
volatile bool bcastAck2      = false;
volatile uint8_t bcastSt1    = 0;
volatile uint8_t bcastSt2    = 0;
String        bcastMsg       = "";

// ── Function modules ──────────────────────────────────────────
#include "blockchain.h"  // must come before mesh.h and webserver.h
#include "mesh.h"
#include "webserver.h"

// ══════════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  delay(500);

  // Try WiFi once for up to 6s, then permanently lock ch6 for ESP-NOW
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASS, 6);  // channel 6 — same as ESP-NOW
  currentMode = MODE_WIFI;

  if (!LittleFS.begin(true))
    Serial.println("  [A] LittleFS mount failed -- web UI unavailable");

  printLine();
  addLog("  AI MESH -- " NODE_NAME " (" NODE_ROLE ")");
  addLog("  Week 4: Broadcast + Blockchain ENABLED");
  addLog("  MAC: " + WiFi.macAddress());
  printLine();
  Serial.println("  B:msg | C:msg | ALL:msg");
  printLine();

  if (esp_now_init() != ESP_OK) { Serial.println("  ESP-NOW INIT FAILED"); return; }
  esp_now_register_recv_cb(onReceive);
  registerPeers();
  bcInit();
  startWebServer();

  Serial.println(">>SYSTEM:READY");
  Serial.println(">>VERSION:V4-MULTIFILE");
}

void loop() {
  if (!bcastActive) checkWiFi();
  if (currentMode == MODE_WIFI) server.handleClient();
  loopForward();
  loopRetryC();
  loopRetryB();
  loopBroadcast();
  loopSerial();
}
