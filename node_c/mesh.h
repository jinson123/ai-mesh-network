#pragma once
// ══════════════════════════════════════════════════════════════
//  NODE C  —  mesh.h  |  ESP-NOW endpoint with LED indicator
// ══════════════════════════════════════════════════════════════

// ── Log helper ────────────────────────────────────────────────
void addLog(String msg) {
  Serial.println(msg);
  logBuffer += msg + "\n";
  if (logBuffer.length() > 2000)
    logBuffer = logBuffer.substring(logBuffer.length() - 2000);
}
void printLine() { addLog("========================================="); }

// ── Peer registration ─────────────────────────────────────────
void registerPeers() {
  esp_now_peer_info_t peer;

  memset(&peer, 0, sizeof(peer));
  memcpy(peer.peer_addr, NODE_A_MAC, 6);
  peer.channel = 0; peer.encrypt = false;
  esp_now_add_peer(&peer);

  memset(&peer, 0, sizeof(peer));
  memcpy(peer.peer_addr, NODE_B_MAC, 6);
  peer.channel = 0; peer.encrypt = false;
  esp_now_add_peer(&peer);

  addLog("  Peers A + B registered");
}

// ── Receive callback ──────────────────────────────────────────
void onReceive(const uint8_t *mac, const uint8_t *data, int len) {
  Packet p;
  memcpy(&p, data, sizeof(p));

  // Broadcast ACK (Week 4) — must be checked before regular ACK
  if (p.isACK && bcastActive && p.packetID == bcastPktID) {
    if      (memcmp(mac, NODE_A_MAC, 6) == 0) { bcastAck1 = true; bcastSt1 = p.status; }
    else if (memcmp(mac, NODE_B_MAC, 6) == 0) { bcastAck2 = true; bcastSt2 = p.status; }
    return;
  }
  if (p.isACK && p.packetID == currentPktID) {
    ackTime = millis(); ackReceived = true; ackStatus = p.status;
    return;
  }

  // Broadcast receive (destID == 0xFF) — handle locally
  if (!p.isACK && p.destID == 0xFF) {
    addLog("  [C] BROADCAST from Node " + String(p.sourceID) + ": " + String(p.payload));
    bcAdd(p.sourceID, "BCAST_RECV", String(p.payload).substring(0, 30));
    Serial.println(">>BCAST_RECEIVED");
    Serial.print(">>FROM:Node "); Serial.println(p.sourceID);
    Serial.print(">>PAYLOAD:");   Serial.println(p.payload);
    Serial.println(">>END");
    // LED blink
    digitalWrite(LED_PIN, HIGH); delay(100); digitalWrite(LED_PIN, LOW);
    Packet ack;
    ack.sourceID = NODE_ID; ack.destID = p.sourceID;
    ack.packetID = p.packetID; ack.isACK = true;
    ack.status = STATUS_OK; ack.hopCount = 0; ack.ttl = 3;
    strcpy(ack.payload, "BCAST_ACK_C");
    esp_now_send((uint8_t*)mac, (uint8_t*)&ack, sizeof(ack));
    return;
  }
  if (!p.isACK && p.destID == NODE_ID) {
    // Check for CID packet
    if (String(p.payload).startsWith("CID:")) {
      String cid = String(p.payload).substring(4);
      if (cidCount < MAX_CIDS) receivedCIDs[cidCount++] = cid;
      bcAdd(p.sourceID, "CID_RECV", cid.substring(0, 20));
      addLog("  [C] CID received: " + cid.substring(0, 12) + "...");
      return;
    }

    if (p.sourceID == 2) pendingToB = false;

    String via = (memcmp(mac, NODE_B_MAC, 6) == 0) ? "DIRECT from B" : "Node A";

    addLog("\n=========================================");
    addLog("  *** MSG FROM NODE " + String(p.sourceID) + " ***");
    addLog("  Message : " + String(p.payload));
    addLog("  Via     : " + via);
    addLog("=========================================");

    Serial.println(">>MSG_RECEIVED");
    Serial.print(">>FROM:Node "); Serial.println(p.sourceID);
    Serial.print(">>PAYLOAD:");   Serial.println(p.payload);
    Serial.println(">>END");

    bcAdd(p.sourceID, "RECV", String(p.payload).substring(0, 30));

    // LED blink on receive
    digitalWrite(LED_PIN, HIGH); delay(300); digitalWrite(LED_PIN, LOW);

    Packet ack;
    ack.sourceID = NODE_ID; ack.destID   = p.sourceID;
    ack.packetID = p.packetID; ack.isACK = true;
    ack.status   = STATUS_OK; ack.hopCount = 0; ack.ttl = 5;
    strcpy(ack.payload, "ACK_FROM_C");
    esp_now_send((uint8_t *)mac, (uint8_t *)&ack, sizeof(ack));
  }
}

// ── Send to Node B (via A, with direct fallback) ──────────────
void sendToB(String msg) {
  isSending = true; currentPktID++; totalPackets++;

  Packet pkt;
  pkt.sourceID = NODE_ID; pkt.destID = 2;
  pkt.hopCount = 0; pkt.ttl = 5;
  pkt.packetID = currentPktID; pkt.isACK = false; pkt.status = 0;
  msg.toCharArray(pkt.payload, sizeof(pkt.payload));

  ackReceived = false; ackStatus = 0; sendTime = millis();

  printLine();
  addLog("  To      : Node B (via A)");
  addLog("  Message : " + msg);
  bcAdd(NODE_ID, "SEND", msg.substring(0, 30));

  int retryCount = 0;
  for (retryCount = 0; retryCount < MAX_RETRY; retryCount++) {
    if (retryCount > 0) addLog("  Retry #" + String(retryCount));
    esp_now_send(NODE_A_MAC, (uint8_t *)&pkt, sizeof(pkt));
    delay(4000);
    if (ackReceived) break;
  }

  String finalStatus;

  if (ackReceived && ackStatus == STATUS_OK) {
    successPkts++; finalStatus = "DELIVERED"; pendingToB = false;
    addLog("  >> SUCCESS: B received!");

  } else if (ackReceived && ackStatus == STATUS_PARTIAL) {
    addLog("  >> PARTIAL -- trying direct C->B...");
    ackReceived = false; ackStatus = 0; pkt.ttl = 5; pkt.hopCount = 0;
    esp_now_send(NODE_B_MAC, (uint8_t *)&pkt, sizeof(pkt));
    delay(4000);
    if (ackReceived) {
      successPkts++; finalStatus = "DELIVERED DIRECT"; pendingToB = false;
      addLog("  >> Direct SUCCESS!");
    } else {
      finalStatus = "PARTIAL -- stored";
      memcpy(&pendingPkt, &pkt, sizeof(pkt)); pendingToB = true; lastRetry = millis();
      addLog("  >> B down -- stored for retry");
    }

  } else {
    addLog("  >> No ACK -- trying direct C->B...");
    ackReceived = false; ackStatus = 0; pkt.ttl = 5; pkt.hopCount = 0;
    esp_now_send(NODE_B_MAC, (uint8_t *)&pkt, sizeof(pkt));
    delay(4000);
    if (ackReceived) {
      successPkts++; finalStatus = "DELIVERED DIRECT"; pendingToB = false;
      addLog("  >> Direct SUCCESS!");
    } else {
      finalStatus = "FAILED -- stored";
      memcpy(&pendingPkt, &pkt, sizeof(pkt)); pendingToB = true; lastRetry = millis();
      addLog("  >> All paths down -- stored");
    }
  }

  lastStatus = finalStatus;
  float ratio = (float)successPkts / totalPackets;
  addLog("  Retries: " + String(retryCount) + "  Ratio: " + String(ratio * 100.0, 1) + "%  Status: " + finalStatus);
  printLine();

  Serial.println(">>MSG_SENT");
  Serial.print(">>FROM:Node C\n");
  Serial.print(">>PAYLOAD:"); Serial.println(msg);
  Serial.print(">>STATUS:"); Serial.println(finalStatus);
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

// ── Loop: retry stored packet to B ───────────────────────────
void loopRetryB() {
  if (!pendingToB || isSending) return;
  if (millis() - lastRetry < RETRY_INTERVAL) return;
  lastRetry = millis();

  addLog("  [C] Retrying -> Node B...");
  ackReceived = false;
  esp_now_send(NODE_B_MAC, (uint8_t *)&pendingPkt, sizeof(pendingPkt));
  unsigned long w = millis();
  while (millis() - w < 2000) { if (ackReceived) break; delay(10); }

  if (ackReceived) {
    successPkts++; addLog("  [C] *** B back -- delivered! ***"); pendingToB = false;
    return;
  }
  // Also try via A
  ackReceived = false;
  esp_now_send(NODE_A_MAC, (uint8_t *)&pendingPkt, sizeof(pendingPkt));
  unsigned long w2 = millis();
  while (millis() - w2 < 4000) { if (ackReceived) break; delay(10); }

  if (ackReceived && ackStatus == STATUS_OK) { successPkts++; addLog("  [C] *** Delivered via A! ***"); pendingToB = false; }
  else addLog("  [C] B still unreachable");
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
  esp_now_send(NODE_B_MAC, (uint8_t*)&pkt, sizeof(pkt));

  bcAdd(NODE_ID, "BCAST_SEND", msg.substring(0, 30));
  addLog("  [C] BROADCAST: " + msg);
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
                   " B:" + String(bcastAck2 ? "OK" : "FAIL");
  bcAdd(NODE_ID, "BCAST_DONE", summary);
  addLog("  [C] BCAST result: " + summary);
  Serial.println(">>BCAST_DONE");
  Serial.println(summary);
  Serial.println(">>END");
}

// ── Serial input handler ──────────────────────────────────────
void handleInput(String input) {
  input.trim();
  if (input.length() == 0) return;
  String upper = input; upper.toUpperCase();
  if      (upper.startsWith("B:"))   sendToB(input.substring(2));
  else if (upper.startsWith("A:"))   sendToA(input.substring(2));
  else if (upper.startsWith("ALL:")) sendBroadcast(input.substring(4));
  else Serial.println("  B:message | A:message | ALL:message");
}

void loopSerial() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == '\n' || c == '\r') {
    if (inputMessage.length() > 0) { handleInput(inputMessage); inputMessage = ""; }
  } else { inputMessage += c; }
}
