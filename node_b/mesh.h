#pragma once
// ══════════════════════════════════════════════════════════════
//  NODE B  —  mesh.h  |  ESP-NOW endpoint + ML routing
// ══════════════════════════════════════════════════════════════

// ── Log helper ────────────────────────────────────────────────
void addLog(String msg) {
  Serial.println(msg);
  logBuffer += msg + "\n";
  if (logBuffer.length() > 2000)
    logBuffer = logBuffer.substring(logBuffer.length() - 2000);
}
void printLine() { addLog("========================================="); }

// ── ML link-quality prediction ────────────────────────────────
String mlPredict(int retries, unsigned long delayMs, float ratio) {
  if (retries == 0 && delayMs < 500)                  return "GOOD";
  if (retries <= 1 && delayMs < 2375 && ratio > 0.88) return "GOOD";
  if (retries <= 2 && delayMs < 2375)                 return "DEGRADED";
  return "FAILING";
}

// ── Peer registration ─────────────────────────────────────────
void registerPeers() {
  esp_now_peer_info_t peer;

  memset(&peer, 0, sizeof(peer));
  memcpy(peer.peer_addr, NODE_A_MAC, 6);
  peer.channel = 0; peer.encrypt = false;
  esp_now_add_peer(&peer);

  memset(&peer, 0, sizeof(peer));
  memcpy(peer.peer_addr, NODE_C_MAC, 6);
  peer.channel = 0; peer.encrypt = false;
  esp_now_add_peer(&peer);

  addLog("  Peers A + C registered");
}

// ── Receive callback ──────────────────────────────────────────
void onReceive(const uint8_t *mac, const uint8_t *data, int len) {
  Packet p;
  memcpy(&p, data, sizeof(p));

  // Broadcast ACK (Week 4) — must be checked before regular ACK
  if (p.isACK && bcastActive && p.packetID == bcastPktID) {
    if      (memcmp(mac, NODE_A_MAC, 6) == 0) { bcastAck1 = true; bcastSt1 = p.status; }
    else if (memcmp(mac, NODE_C_MAC, 6) == 0) { bcastAck2 = true; bcastSt2 = p.status; }
    return;
  }
  if (p.isACK && p.packetID == currentPktID) {
    if (directSendMode && memcmp(mac, NODE_C_MAC, 6) != 0) return;
    ackTime = millis(); ackReceived = true; ackStatus = p.status;
    return;
  }

  // Broadcast receive (destID == 0xFF) — handle locally
  if (!p.isACK && p.destID == 0xFF) {
    addLog("  [B] BROADCAST from Node " + String(p.sourceID) + ": " + String(p.payload));
    bcAdd(p.sourceID, "BCAST_RECV", String(p.payload).substring(0, 30));
    Serial.println(">>BCAST_RECEIVED");
    Serial.print(">>FROM:Node "); Serial.println(p.sourceID);
    Serial.print(">>PAYLOAD:");   Serial.println(p.payload);
    Serial.println(">>END");
    Packet ack;
    ack.sourceID = NODE_ID; ack.destID = p.sourceID;
    ack.packetID = p.packetID; ack.isACK = true;
    ack.status = STATUS_OK; ack.hopCount = 0; ack.ttl = 3;
    strcpy(ack.payload, "BCAST_ACK_B");
    esp_now_send((uint8_t*)mac, (uint8_t*)&ack, sizeof(ack));
    return;
  }
  if (!p.isACK && p.destID == NODE_ID) {
    // Check for CID packet
    if (String(p.payload).startsWith("CID:")) {
      String cid = String(p.payload).substring(4);
      if (cidCount < MAX_CIDS) receivedCIDs[cidCount++] = cid;
      bcAdd(p.sourceID, "CID_RECV", cid.substring(0, 20));
      addLog("  [B] CID received: " + cid.substring(0, 12) + "...");
      return;
    }

    if (p.sourceID == 3) pendingToC = false;

    addLog("\n=========================================");
    addLog("  *** MSG FROM NODE " + String(p.sourceID) + " ***");
    addLog("  Message : " + String(p.payload));
    addLog("=========================================");

    Serial.println(">>MSG_RECEIVED");
    Serial.print(">>FROM:Node "); Serial.println(p.sourceID);
    Serial.print(">>PAYLOAD:");   Serial.println(p.payload);
    Serial.println(">>END");

    bcAdd(p.sourceID, "RECV", String(p.payload).substring(0, 30));

    Packet ack;
    ack.sourceID = NODE_ID; ack.destID   = p.sourceID;
    ack.packetID = p.packetID; ack.isACK = true;
    ack.status   = STATUS_OK; ack.hopCount = 0; ack.ttl = 5;
    strcpy(ack.payload, "ACK_FROM_B");
    esp_now_send((uint8_t *)mac, (uint8_t *)&ack, sizeof(ack));
  }
}

// ── Send to Node C (via A, with ML fallback) ─────────────────
void sendToC(String msg) {
  isSending = true; currentPktID++; totalPackets++;

  Packet pkt;
  pkt.sourceID = NODE_ID; pkt.destID = 3;
  pkt.hopCount = 0; pkt.ttl = 5;
  pkt.packetID = currentPktID; pkt.isACK = false; pkt.status = 0;
  msg.toCharArray(pkt.payload, sizeof(pkt.payload));

  ackReceived = false; ackStatus = 0; directSendMode = false; sendTime = millis();

  printLine();
  addLog("  PACKET #" + String(currentPktID) + "  To: Node C");
  addLog("  Message : " + msg);
  addLog("  Route   : B->A->C");
  bcAdd(NODE_ID, "SEND", msg.substring(0, 30));

  int retryCount = 0;
  for (retryCount = 0; retryCount < MAX_RETRY; retryCount++) {
    if (retryCount > 0) addLog("  Retry #" + String(retryCount));
    esp_now_send(NODE_A_MAC, (uint8_t *)&pkt, sizeof(pkt));
    delay(4000);
    if (ackReceived) break;
  }

  unsigned long delayTime = ackReceived ? (ackTime - sendTime) : 3000;
  float  ratio      = (float)successPkts / totalPackets;
  String prediction = mlPredict(retryCount, delayTime, ratio);
  String routeUsed  = "B-A-C";
  String finalStatus;

  if (ackReceived && ackStatus == STATUS_OK) {
    successPkts++; finalStatus = "FULL DELIVERY"; pendingToC = false;
    addLog("  >> SUCCESS via A  |  ML: " + prediction);

  } else if (ackReceived && ackStatus == STATUS_PARTIAL) {
    addLog("  >> PARTIAL -- trying direct B->C...");
    directSendMode = true; ackReceived = false; ackStatus = 0;
    pkt.ttl = 5; pkt.hopCount = 0;
    esp_now_send(NODE_C_MAC, (uint8_t *)&pkt, sizeof(pkt));
    delay(4000); directSendMode = false;

    if (ackReceived) {
      successPkts++; routeUsed = "B-C-DIRECT"; finalStatus = "DELIVERED DIRECT"; pendingToC = false;
      addLog("  >> Direct SUCCESS!");
    } else {
      routeUsed = "B-A(partial)"; finalStatus = "PARTIAL -- storing";
      memcpy(&pendingPkt, &pkt, sizeof(pkt)); pendingToC = true; lastRetry = millis();
      addLog("  >> C down -- stored for retry");
    }

  } else {
    addLog("  >> NO ACK  |  ML: " + prediction);
    if (prediction == "FAILING") {
      addLog("  >> ML: rerouting direct to C...");
      directSendMode = true; ackReceived = false; ackStatus = 0;
      pkt.ttl = 5; pkt.hopCount = 0;
      esp_now_send(NODE_C_MAC, (uint8_t *)&pkt, sizeof(pkt));
      delay(4000); directSendMode = false;

      if (ackReceived) {
        successPkts++; routeUsed = "B-C-DIRECT"; finalStatus = "DELIVERED DIRECT"; pendingToC = false;
        addLog("  >> Direct SUCCESS!");
      } else {
        routeUsed = "ALL-DOWN"; finalStatus = "FAILED -- storing";
        memcpy(&pendingPkt, &pkt, sizeof(pkt)); pendingToC = true; lastRetry = millis();
        addLog("  >> All paths down -- stored");
      }
    } else {
      finalStatus = (prediction == "DEGRADED") ? "DEGRADED" : "FAILED";
    }
  }

  // Update dashboard stats
  lastML = prediction; lastRoute = routeUsed;
  lastRetries = retryCount; lastRatio = ratio;

  addLog("  Retries: " + String(retryCount) +
         "  Delay: "   + String(delayTime) + "ms" +
         "  Ratio: "   + String(ratio * 100.0, 1) + "%" +
         "  ML: "      + prediction);
  addLog("  Route: " + routeUsed + "  Status: " + finalStatus);
  printLine();

  Serial.println(">>MSG_SENT");
  Serial.print(">>PAYLOAD:"); Serial.println(msg);
  Serial.print(">>RETRIES:"); Serial.println(retryCount);
  Serial.print(">>DELAY:");   Serial.println(delayTime);
  Serial.print(">>RATIO:");   Serial.println(ratio, 3);
  Serial.print(">>ML:");      Serial.println(prediction);
  Serial.print(">>ROUTE:");   Serial.println(routeUsed);
  Serial.print(">>STATUS:");  Serial.println(finalStatus);
  Serial.print(">>ACK:");     Serial.println(ackReceived ? "YES" : "NO");
  Serial.println(">>END");

  isSending = false;
}

// ── Send to Node A (direct) ───────────────────────────────────
void sendToA(String msg) {
  isSending = true; currentPktID++;

  Packet pkt;
  pkt.sourceID = NODE_ID; pkt.destID = 1;
  pkt.hopCount = 0; pkt.ttl = 5;
  pkt.packetID = currentPktID; pkt.isACK = false; pkt.status = 0;
  msg.toCharArray(pkt.payload, sizeof(pkt.payload));
  ackReceived = false; ackStatus = 0;

  printLine();
  addLog("  To: Node A  |  Msg: " + msg);

  for (int r = 0; r < MAX_RETRY; r++) {
    if (r > 0) addLog("  Retry #" + String(r));
    esp_now_send(NODE_A_MAC, (uint8_t *)&pkt, sizeof(pkt));
    delay(3000);
    if (ackReceived) break;
  }
  addLog(ackReceived ? "  >> DELIVERED to Node A" : "  >> FAILED -- Node A unreachable");
  printLine();
  isSending = false;
}

// ── Loop: retry stored packet to C ───────────────────────────
void loopRetryC() {
  if (!pendingToC || isSending) return;
  if (millis() - lastRetry < RETRY_INTERVAL) return;
  lastRetry = millis();

  addLog("  [B] Retrying -> Node C...");
  directSendMode = true; ackReceived = false;
  esp_now_send(NODE_C_MAC, (uint8_t *)&pendingPkt, sizeof(pendingPkt));
  unsigned long w = millis();
  while (millis() - w < 2000) { if (ackReceived) break; delay(10); }
  directSendMode = false;

  if (ackReceived) {
    successPkts++; addLog("  [B] *** C back -- delivered! ***"); pendingToC = false;
    return;
  }
  // Also try via A
  ackReceived = false;
  esp_now_send(NODE_A_MAC, (uint8_t *)&pendingPkt, sizeof(pendingPkt));
  unsigned long w2 = millis();
  while (millis() - w2 < 4000) { if (ackReceived) break; delay(10); }

  if (ackReceived && ackStatus == STATUS_OK) { successPkts++; addLog("  [B] *** Delivered via A! ***"); pendingToC = false; }
  else addLog("  [B] C still unreachable");
}

// ── Week 4: Group Broadcast ───────────────────────────────────
void sendBroadcast(String msg) {
  bcastPktID     = ++currentPktID;
  bcastActive    = true;
  bcastHasResult = false;
  bcastMsg       = msg;
  bcastSentAt    = millis();
  bcastAck1      = false;
  bcastAck2      = false;
  bcastSt1       = 0;
  bcastSt2       = 0;

  Packet pkt;
  pkt.sourceID = NODE_ID; pkt.destID = 0xFF;
  pkt.hopCount = 0; pkt.ttl = 3;
  pkt.packetID = bcastPktID; pkt.isACK = false; pkt.status = 0;
  msg.toCharArray(pkt.payload, sizeof(pkt.payload));

  esp_now_send(NODE_A_MAC, (uint8_t*)&pkt, sizeof(pkt));
  esp_now_send(NODE_C_MAC, (uint8_t*)&pkt, sizeof(pkt));

  bcAdd(NODE_ID, "BCAST_SEND", msg.substring(0, 30));
  addLog("  [B] BROADCAST: " + msg);
  Serial.println(">>BCAST_SENT");
  Serial.print(">>PAYLOAD:"); Serial.println(msg);
  Serial.println(">>END");
}

void loopBroadcast() {
  if (!bcastActive) return;
  bool done = (bcastAck1 && bcastAck2) || (millis() - bcastSentAt > 5000UL);
  if (!done) return;
  bcastActive    = false;
  bcastHasResult = true;
  String summary = "A:" + String(bcastAck1 ? "OK" : "FAIL") +
                   " C:" + String(bcastAck2 ? "OK" : "FAIL");
  bcAdd(NODE_ID, "BCAST_DONE", summary);
  addLog("  [B] BCAST result: " + summary);
  Serial.println(">>BCAST_DONE");
  Serial.println(summary);
  Serial.println(">>END");
}

// ── Serial input handler ──────────────────────────────────────
void handleInput(String input) {
  input.trim();
  if (input.length() == 0) return;
  String upper = input; upper.toUpperCase();
  if      (upper.startsWith("C:"))   sendToC(input.substring(2));
  else if (upper.startsWith("A:"))   sendToA(input.substring(2));
  else if (upper.startsWith("ALL:")) sendBroadcast(input.substring(4));
  else Serial.println("  C:message | A:message | ALL:message");
}

void loopSerial() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == '\n' || c == '\r') {
    if (inputMessage.length() > 0) { handleInput(inputMessage); inputMessage = ""; }
  } else { inputMessage += c; }
}
