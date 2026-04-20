#pragma once
// ══════════════════════════════════════════════════════════════
//  NODE A  —  mesh.h  |  ESP-NOW relay logic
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
  memcpy(peer.peer_addr, NODE_B_MAC, 6);
  peer.channel = 0; peer.encrypt = false;
  esp_now_add_peer(&peer);

  memset(&peer, 0, sizeof(peer));
  memcpy(peer.peer_addr, NODE_C_MAC, 6);
  peer.channel = 0; peer.encrypt = false;
  esp_now_add_peer(&peer);

  addLog("  Peers B + C registered");
}

// ── Receive callback ──────────────────────────────────────────
void onReceive(const uint8_t *mac, const uint8_t *data, int len) {
  Packet p;
  memcpy(&p, data, sizeof(p));

  // Broadcast ACK (Week 4) — must be checked before regular ACK
  if (p.isACK && bcastActive && p.packetID == bcastPktID) {
    if      (memcmp(mac, NODE_B_MAC, 6) == 0) { bcastAck1 = true; bcastSt1 = p.status; }
    else if (memcmp(mac, NODE_C_MAC, 6) == 0) { bcastAck2 = true; bcastSt2 = p.status; }
    return;
  }
  // ACK for our own outgoing packet
  if (p.isACK && p.packetID == currentPktID) {
    ackTime = millis(); ackReceived = true; ackStatus = p.status;
    memcpy(&ackBuffer, &p, sizeof(p)); gotAck = true;
    addLog("  [A] ACK from Node " + String(p.sourceID));
    return;
  }
  // ACK for a forwarded packet
  if (p.isACK) {
    memcpy(&ackBuffer, &p, sizeof(p)); gotAck = true;
    addLog("  [A] ACK from Node " + String(p.sourceID));
    return;
  }
  // Broadcast receive (destID == 0xFF) — handle locally, do not relay
  if (!p.isACK && p.destID == 0xFF) {
    addLog("  [A] BROADCAST from Node " + String(p.sourceID) + ": " + String(p.payload));
    bcAdd(p.sourceID, "BCAST_RECV", String(p.payload).substring(0, 30));
    Serial.println(">>BCAST_RECEIVED");
    Serial.print(">>FROM:Node "); Serial.println(p.sourceID);
    Serial.print(">>PAYLOAD:");   Serial.println(p.payload);
    Serial.println(">>END");
    Packet ack;
    ack.sourceID = NODE_ID; ack.destID = p.sourceID;
    ack.packetID = p.packetID; ack.isACK = true;
    ack.status = STATUS_OK; ack.hopCount = 0; ack.ttl = 3;
    strcpy(ack.payload, "BCAST_ACK_A");
    esp_now_send((uint8_t*)mac, (uint8_t*)&ack, sizeof(ack));
    return;
  }
  // Incoming data to relay
  memcpy(&storedPacket, &p, sizeof(p));
  newPacket = true;
  addLog("  [A] Pkt Node " + String(p.sourceID) + " -> Node " + String(p.destID));
}

// ── Send a message originating from Node A ────────────────────
void sendMessage(String msg, uint8_t destID, uint8_t *destMAC, String destName) {
  isSending = true; currentPktID++;

  Packet pkt;
  pkt.sourceID = NODE_ID; pkt.destID = destID;
  pkt.hopCount = 0; pkt.ttl = 5;
  pkt.packetID = currentPktID; pkt.isACK = false; pkt.status = 0;
  msg.toCharArray(pkt.payload, sizeof(pkt.payload));

  ackReceived = false; ackStatus = 0; sendTime = millis();

  printLine();
  addLog("  [A] To      : Node " + destName);
  addLog("  [A] Message : " + msg);

  int retryCount = 0;
  for (retryCount = 0; retryCount < MAX_RETRY; retryCount++) {
    if (retryCount > 0) addLog("  [A] Retry #" + String(retryCount));
    esp_now_send(destMAC, (uint8_t *)&pkt, sizeof(pkt));
    delay(3000);
    if (ackReceived) break;
  }

  if (ackReceived && ackStatus == STATUS_OK) {
    addLog("  [A] >> DELIVERED to Node " + destName);
  } else {
    addLog("  [A] >> FAILED -- storing for retry");
    if (destID == 3) { memcpy(&pendingPktC, &pkt, sizeof(pkt)); pendingToC = true; lastRetryC = millis(); }
    if (destID == 2) { memcpy(&pendingPktB, &pkt, sizeof(pkt)); pendingToB = true; lastRetryB = millis(); }
  }
  printLine();
  isSending = false;
}

// ── Loop: forward packets between B and C ────────────────────
void loopForward() {
  if (!newPacket || isSending) return;
  newPacket = false;
  storedPacket.hopCount++;
  storedPacket.ttl--;

  if (storedPacket.ttl == 0) { addLog("  [A] TTL expired"); return; }

  uint8_t *targetMAC;
  String   direction;
  if      (storedPacket.destID == 3) { targetMAC = NODE_C_MAC; direction = "B->A->C"; }
  else if (storedPacket.destID == 2) { targetMAC = NODE_B_MAC; direction = "C->A->B"; }
  else { addLog("  [A] Unknown destination"); return; }

  addLog("  [A] Forwarding : " + direction);
  addLog("  [A] Payload    : " + String(storedPacket.payload));

  gotAck = false;
  bool delivered = false;
  for (int r = 0; r < MAX_RETRY; r++) {
    if (r > 0) addLog("  [A] Retry #" + String(r));
    esp_now_send(targetMAC, (uint8_t *)&storedPacket, sizeof(storedPacket));
    unsigned long w = millis();
    while (millis() - w < ACK_TIMEOUT) { if (gotAck) { delivered = true; break; } delay(10); }
    if (delivered) break;
  }
  fwdCount++;

  // Build ACK back to originating node
  Packet ack;
  ack.sourceID = NODE_ID; ack.destID   = storedPacket.sourceID;
  ack.hopCount = storedPacket.hopCount; ack.ttl = storedPacket.ttl;
  ack.packetID = storedPacket.packetID; ack.isACK = true;

  if (delivered) {
    ack.status = STATUS_OK; strcpy(ack.payload, "DELIVERED");
    addLog("  [A] FULL DELIVERY");
    bcAdd(storedPacket.sourceID, "RELAY", String(storedPacket.payload).substring(0, 30));
    if (storedPacket.destID == 3) pendingToC = false;
    if (storedPacket.destID == 2) pendingToB = false;
  } else {
    ack.status = STATUS_PARTIAL; strcpy(ack.payload, "PARTIAL");
    addLog("  [A] Target down -- storing");
    if (storedPacket.destID == 3) { memcpy(&pendingPktC, &storedPacket, sizeof(storedPacket)); pendingToC = true; lastRetryC = millis(); }
    else                          { memcpy(&pendingPktB, &storedPacket, sizeof(storedPacket)); pendingToB = true; lastRetryB = millis(); }
  }

  uint8_t *ackTarget = (storedPacket.sourceID == 2) ? NODE_B_MAC : NODE_C_MAC;
  gotAck = false;
  esp_now_send(ackTarget, (uint8_t *)&ack, sizeof(ack));
  printLine();
}

// ── Loop: retry pending packet to C ──────────────────────────
void loopRetryC() {
  if (!pendingToC || isSending || newPacket) return;
  if (millis() - lastRetryC < RETRY_INTERVAL) return;
  lastRetryC = millis();

  addLog("  [A] Retrying -> Node C...");
  gotAck = false;
  esp_now_send(NODE_C_MAC, (uint8_t *)&pendingPktC, sizeof(pendingPktC));
  unsigned long w = millis();
  while (millis() - w < 2000) { if (gotAck) break; delay(10); }

  if (gotAck) { addLog("  [A] *** C back -- delivered: " + String(pendingPktC.payload)); pendingToC = false; }
  else          addLog("  [A] C still down");
}

// ── Loop: retry pending packet to B ──────────────────────────
void loopRetryB() {
  if (!pendingToB || isSending || newPacket) return;
  if (millis() - lastRetryB < RETRY_INTERVAL) return;
  lastRetryB = millis();

  addLog("  [A] Retrying -> Node B...");
  gotAck = false;
  esp_now_send(NODE_B_MAC, (uint8_t *)&pendingPktB, sizeof(pendingPktB));
  unsigned long w = millis();
  while (millis() - w < 2000) { if (gotAck) break; delay(10); }

  if (gotAck) { addLog("  [A] *** B back -- delivered: " + String(pendingPktB.payload)); pendingToB = false; }
  else          addLog("  [A] B still down");
}

// ── Week 4: Group Broadcast ───────────────────────────────────
void sendBroadcast(String msg) {
  esp_wifi_set_channel(6, WIFI_SECOND_CHAN_NONE);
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

  esp_now_send(NODE_B_MAC, (uint8_t*)&pkt, sizeof(pkt));
  esp_now_send(NODE_C_MAC, (uint8_t*)&pkt, sizeof(pkt));

  bcAdd(NODE_ID, "BCAST_SEND", msg.substring(0, 30));
  addLog("  [A] BROADCAST: " + msg);
  Serial.println(">>BCAST_SENT");
  Serial.print(">>PAYLOAD:"); Serial.println(msg);
  Serial.println(">>END");
}

void loopBroadcast() {
  if (!bcastActive) return;
  bool allDone = bcastAck1 && bcastAck2;
  bool timeout = millis() - bcastSentAt > 5000UL;
  if (!allDone && !timeout) return;

  if (timeout && !allDone) {
    // retry once to nodes that didn't ACK
    Packet pkt;
    pkt.sourceID = NODE_ID; pkt.destID = 0xFF;
    pkt.hopCount = 0; pkt.ttl = 3;
    pkt.packetID = bcastPktID; pkt.isACK = false; pkt.status = 0;
    bcastMsg.toCharArray(pkt.payload, sizeof(pkt.payload));
    if (!bcastAck1) esp_now_send(NODE_B_MAC, (uint8_t*)&pkt, sizeof(pkt));
    if (!bcastAck2) esp_now_send(NODE_C_MAC, (uint8_t*)&pkt, sizeof(pkt));
    unsigned long w = millis();
    while (millis() - w < 3000) {
      if (bcastAck1 && bcastAck2) break;
      delay(10);
    }
  }

  bcastActive    = false;
  bcastHasResult = true;
  String summary = "B:" + String(bcastAck1 ? "OK" : "FAIL") +
                   " C:" + String(bcastAck2 ? "OK" : "FAIL");
  bcAdd(NODE_ID, "BCAST_DONE", summary);
  addLog("  [A] BCAST result: " + summary);
  Serial.println(">>BCAST_DONE");
  Serial.println(summary);
  Serial.println(">>END");
}

// ── Serial input handler ──────────────────────────────────────
void handleInput(String input) {
  input.trim();
  if (input.length() == 0) return;
  String upper = input; upper.toUpperCase();

  if      (upper.startsWith("B:"))   sendMessage(input.substring(2), 2, NODE_B_MAC, "B");
  else if (upper.startsWith("C:"))   sendMessage(input.substring(2), 3, NODE_C_MAC, "C");
  else if (upper.startsWith("ALL:")) sendBroadcast(input.substring(4));
  else { Serial.println("  B:msg | C:msg | ALL:msg"); }
}

void loopSerial() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == '\n' || c == '\r') {
    if (inputMessage.length() > 0) { handleInput(inputMessage); inputMessage = ""; }
  } else { inputMessage += c; }
}
