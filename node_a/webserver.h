#pragma once
// ══════════════════════════════════════════════════════════════
//  NODE A  —  webserver.h  |  WiFi detection + LittleFS server
// ══════════════════════════════════════════════════════════════

void broadcastCID(Packet &pkt) {
  esp_now_send(NODE_B_MAC, (uint8_t*)&pkt, sizeof(pkt));
  esp_now_send(NODE_C_MAC, (uint8_t*)&pkt, sizeof(pkt));
}

void startWebServer() {
  // ── API endpoints (register before static handler) ──────────
  server.on("/api/status", HTTP_GET, []() {
    String mode = (currentMode == MODE_WIFI) ? "WIFI" : "MESH";
    String ip   = WiFi.softAPIP().toString();
    server.send(200, "application/json",
      "{\"id\":"    + String(NODE_ID) +
      ",\"name\":\"" NODE_NAME "\"" +
      ",\"ip\":\""  + ip + "\"" +
      ",\"mac\":\"" + WiFi.macAddress() + "\"" +
      ",\"mode\":\"" + mode + "\"" +
      ",\"uptime\":" + String(millis() / 1000) + "}");
  });

  server.on("/api/stats", HTTP_GET, []() {
    server.send(200, "application/json",
      "{\"fwd\":"  + String(fwdCount) +
      ",\"pB\":"   + String(pendingToB ? 1 : 0) +
      ",\"pC\":"   + String(pendingToC ? 1 : 0) + "}");
  });

  server.on("/api/log", HTTP_GET, []() {
    server.send(200, "text/plain", logBuffer);
  });

  server.on("/api/blockchain", HTTP_GET, []() {
    server.send(200, "application/json", bcGetJSON());
  });

  server.on("/api/blockchain/verify", HTTP_GET, []() {
    bool v = bcVerify();
    server.send(200, "application/json",
      String("{\"valid\":") + (v ? "true" : "false") + "}");
  });

  server.on("/api/cids", HTTP_GET, []() {
    String json = "[";
    for (int i = 0; i < cidCount; i++) {
      if (i > 0) json += ",";
      json += "\"" + receivedCIDs[i] + "\"";
    }
    json += "]";
    server.send(200, "application/json", json);
  });

  server.on("/api/broadcast", HTTP_POST, []() {
    if (!server.hasArg("plain")) { server.send(400); return; }
    String body = server.arg("plain");
    int mi = body.indexOf("\"msg\":\"");
    if (mi < 0) { server.send(400, "application/json", "{\"error\":\"no msg\"}"); return; }
    mi += 7;
    String msg = body.substring(mi, body.indexOf("\"", mi));
    if (bcastActive) { server.send(503, "application/json", "{\"error\":\"busy\"}"); return; }
    sendBroadcast(msg);
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/bcast-status", HTTP_GET, []() {
    unsigned long elapsed = bcastActive ? (millis() - bcastSentAt) : 0;
    server.send(200, "application/json",
      String("{\"active\":")   + (bcastActive    ? "true" : "false") +
      ",\"hasResult\":"         + (bcastHasResult ? "true" : "false") +
      ",\"msg\":\""            + bcastMsg + "\"" +
      ",\"ack1\":"             + (bcastAck1 ? "true" : "false") +
      ",\"ack2\":"             + (bcastAck2 ? "true" : "false") +
      ",\"peer1\":\"B\",\"peer2\":\"C\"" +
      ",\"elapsed\":"          + String(elapsed) + "}");
  });

  server.on("/api/share-cid", HTTP_POST, []() {
    if (!server.hasArg("plain")) { server.send(400); return; }
    String body = server.arg("plain");
    int ci = body.indexOf("\"cid\":\"");
    if (ci < 0) { server.send(400); return; }
    ci += 7;
    String cid = body.substring(ci, body.indexOf("\"", ci));

    Packet pkt;
    pkt.sourceID = NODE_ID; pkt.destID = 0xFF;
    pkt.hopCount = 0; pkt.ttl = 3;
    pkt.packetID = ++currentPktID; pkt.isACK = false; pkt.status = 0;
    String pl = "CID:" + cid;
    pl.toCharArray(pkt.payload, sizeof(pkt.payload));
    broadcastCID(pkt);

    bcAdd(NODE_ID, "IPFS_SHARE", cid.substring(0, 20));
    server.send(200, "application/json", "{\"ok\":true}");
  });

  // ── Serve HTML / CSS / JS from LittleFS ─────────────────────
  server.on("/", HTTP_GET, []() {
    File f = LittleFS.open("/index.html", "r");
    if (f) { server.streamFile(f, "text/html"); f.close(); }
    else server.send(404, "text/plain", "index.html not found -- upload data/ folder");
  });
  server.serveStatic("/", LittleFS, "/");

  server.begin();
  addLog("  [A] AP: http://" + WiFi.softAPIP().toString());
  addLog("  [A] SSID: " AP_SSID "  Pass: " AP_PASS);
  Serial.println(">>WIFI:CONNECTED");
  Serial.print(">>IP:"); Serial.println(WiFi.softAPIP().toString());
}

// ── AP mode is always up — no check needed ────────────────────
void checkWiFi() { }
