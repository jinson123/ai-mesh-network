// ════════════════════════════════════════════════════════════
//  NODE B  —  AI MESH  |  ML Endpoint
//  Week 4: Broadcast + Blockchain ENABLED
// ════════════════════════════════════════════════════════════

#include <esp_now.h>
#include <esp_wifi.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>

#include "config.h"
#include "packet.h"

// ── ESP-NOW state ─────────────────────────────────────────────
bool          ackReceived    = false;
uint8_t       ackStatus      = 0;
uint8_t       currentPktID   = 0;
int           totalPackets   = 0;
int           successPkts    = 0;
unsigned long sendTime, ackTime;
bool          directSendMode = false;
bool          isSending      = false;

bool          pendingToC = false;
Packet        pendingPkt;
unsigned long lastRetry  = 0;

// ── WiFi / Web server state ───────────────────────────────────
enum NodeMode { MODE_MESH, MODE_WIFI };
NodeMode      currentMode   = MODE_MESH;
WebServer     server(80);
String        logBuffer     = "";
unsigned long lastWiFiCheck = 0;

// ── ML stats (read by webserver.h) ───────────────────────────
String  lastML      = "-";
String  lastRoute   = "-";
int     lastRetries = 0;
float   lastRatio   = 0.0f;

String  inputMessage = "";

// ── CID inbox (received from mesh) ───────────────────────────
#define MAX_CIDS 10
String   receivedCIDs[MAX_CIDS];
int      cidCount = 0;

// ── Week 4: Group broadcast delivery tracking ─────────────────
uint8_t       bcastPktID     = 0;
bool          bcastActive    = false;
bool          bcastHasResult = false;
unsigned long bcastSentAt    = 0;
volatile bool          bcastAck1      = false;
volatile bool          bcastAck2      = false;
volatile uint8_t       bcastSt1       = 0;
volatile uint8_t       bcastSt2       = 0;
String        bcastMsg       = "";

// ── Function modules ──────────────────────────────────────────
#include "blockchain.h"
#include "mesh.h"
#include "webserver.h"

// ══════════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  delay(500);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(6, WIFI_SECOND_CHAN_NONE);

  if (!LittleFS.begin(true))
    Serial.println("  [B] LittleFS mount failed -- web UI unavailable");

  printLine();
  addLog("  AI MESH -- " NODE_NAME " (" NODE_ROLE ")");
  addLog("  Week 4: Broadcast + Blockchain ENABLED");
  addLog("  MAC: " + WiFi.macAddress());
  printLine();
  Serial.println("  C:message | A:message");
  printLine();

  if (esp_now_init() != ESP_OK) { Serial.println("  ESP-NOW INIT FAILED"); return; }
  esp_now_register_recv_cb(onReceive);
  registerPeers();
  bcInit();

  if (WiFi.status() == WL_CONNECTED) { currentMode = MODE_WIFI; startWebServer(); }

  Serial.println(">>SYSTEM:READY");
  Serial.println(">>VERSION:V4-MULTIFILE");
}

void loop() {
  checkWiFi();
  if (currentMode == MODE_WIFI) server.handleClient();
  loopRetryC();
  loopBroadcast();
  loopSerial();
}
