#!/usr/bin/env python3
"""
bridge.py  —  AI Mesh Network PC Bridge
Connects to Node A via serial, handles Pinata IPFS uploads,
and provides a CLI for sending messages across the mesh.

Install deps:  pip install pyserial requests
"""

import serial
import threading
import requests
import os
import sys
import time
import json
from pathlib import Path

# ── Configuration — edit these ────────────────────────────────
SERIAL_PORT = "COM12"       # Node A's COM port (check Arduino IDE)
BAUD_RATE   = 115200
PINATA_JWT  = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1c2VySW5mb3JtYXRpb24iOnsiaWQiOiJkOTgxMTQ0OC1mMGM3LTRmZjgtODI0Yi1kOGYzOGRjM2UxY2IiLCJlbWFpbCI6ImppbnNvbmppYnUyMUBnbWFpbC5jb20iLCJlbWFpbF92ZXJpZmllZCI6dHJ1ZSwicGluX3BvbGljeSI6eyJyZWdpb25zIjpbeyJkZXNpcmVkUmVwbGljYXRpb25Db3VudCI6MSwiaWQiOiJGUkExIn0seyJkZXNpcmVkUmVwbGljYXRpb25Db3VudCI6MSwiaWQiOiJOWUMxIn1dLCJ2ZXJzaW9uIjoxfSwibWZhX2VuYWJsZWQiOmZhbHNlLCJzdGF0dXMiOiJBQ1RJVkUifSwiYXV0aGVudGljYXRpb25UeXBlIjoic2NvcGVkS2V5Iiwic2NvcGVkS2V5S2V5IjoiNTM1ZmNkOTY5YTYyZWQ2OTEzOGIiLCJzY29wZWRLZXlTZWNyZXQiOiI0YWM3YjFjODNhY2NiNTM0YTU0ZmZlMGZiMWE2ODBhMTk5ZTY0MzE3ZTg0MzgwMmNhMzg1NzU3ZDQ4ZmM0Y2NmIiwiZXhwIjoxODA4MjM1MDQxfQ.illWKamgHC4BlFBJbP0RubGKhg-deAMCm_1WUmAeOWo"

# ══════════════════════════════════════════════════════════════
# Pinata IPFS upload
# ══════════════════════════════════════════════════════════════
def upload_to_pinata(filepath):
    if not PINATA_JWT:
        print("[BRIDGE] ERROR: No Pinata JWT set in bridge.py")
        return None
    url     = "https://api.pinata.cloud/pinning/pinFileToIPFS"
    headers = {"Authorization": f"Bearer {PINATA_JWT}"}
    try:
        with open(filepath, "rb") as f:
            files = {"file": (Path(filepath).name, f)}
            r = requests.post(url, headers=headers, files=files, timeout=20)
        if r.status_code == 200:
            cid = r.json()["IpfsHash"]
            print(f"[IPFS]   Uploaded  : {Path(filepath).name}")
            print(f"[IPFS]   CID       : {cid}")
            print(f"[IPFS]   Gateway   : https://gateway.pinata.cloud/ipfs/{cid}")
            return cid
        else:
            print(f"[BRIDGE] Pinata error {r.status_code}: {r.text}")
            return None
    except Exception as e:
        print(f"[BRIDGE] Upload failed: {e}")
        return None

# ══════════════════════════════════════════════════════════════
# Serial reader — runs in background thread
# ══════════════════════════════════════════════════════════════
def serial_reader(ser):
    event = None
    buf   = {}

    while True:
        try:
            raw  = ser.readline()
            line = raw.decode("utf-8", errors="ignore").strip()
            if not line:
                continue

            # ── Structured event start ────────────────────────
            if   line == ">>MSG_RECEIVED":      event = "MSG";        buf = {}
            elif line == ">>BCAST_RECEIVED":    event = "BCAST_RECV"; buf = {}
            elif line == ">>BCAST_SENT":        event = "BCAST_SENT"; buf = {}
            elif line == ">>MSG_SENT":          event = "MSG_SENT";   buf = {}

            # ── Field lines ───────────────────────────────────
            elif line.startswith(">>FROM:"):    buf["from"]    = line[7:]
            elif line.startswith(">>PAYLOAD:"): buf["payload"] = line[10:]
            elif line.startswith(">>RETRIES:"): buf["retries"] = line[10:]
            elif line.startswith(">>ML:"):      buf["ml"]      = line[5:]
            elif line.startswith(">>STATUS:"):  buf["status"]  = line[9:]
            elif line.startswith(">>ROUTE:"):   buf["route"]   = line[8:]

            # ── End of event ──────────────────────────────────
            elif line == ">>END":
                if event == "MSG":
                    print(f"\n[MESH]  MSG  from {buf.get('from','?')}: {buf.get('payload','')}")
                elif event == "BCAST_RECV":
                    payload = buf.get("payload", "")
                    print(f"\n[MESH]  BCAST from {buf.get('from','?')}: {payload}")
                    if payload.startswith("CID:"):
                        cid = payload[4:]
                        print(f"[IPFS]  CID received: {cid}")
                        print(f"[IPFS]  View: https://gateway.pinata.cloud/ipfs/{cid}")
                elif event == "BCAST_SENT":
                    print(f"[MESH]  Broadcast sent: {buf.get('payload','')}")
                elif event == "MSG_SENT":
                    print(f"[MESH]  Sent — ML:{buf.get('ml','?')}  "
                          f"Route:{buf.get('route','?')}  Status:{buf.get('status','?')}")
                event = None; buf = {}

            # ── One-liner events ──────────────────────────────
            elif line == ">>SYSTEM:READY":
                print("[BRIDGE] Node A is READY")
            elif line.startswith(">>IP:"):
                print(f"[BRIDGE] Dashboard → http://{line[5:]}")
            elif line == ">>WIFI:CONNECTED":
                print("[BRIDGE] Node A WiFi AP active")
            elif line == ">>WIFI:LOST":
                print("[BRIDGE] Node A WiFi lost")
            elif line.startswith(">>BCAST_DONE"):
                pass  # summary follows on next line
            elif not line.startswith(">>"):
                print(f"[A] {line}")

        except serial.SerialException:
            print("[BRIDGE] Serial disconnected")
            break
        except Exception as e:
            print(f"[BRIDGE] Reader error: {e}")

# ══════════════════════════════════════════════════════════════
# Helpers
# ══════════════════════════════════════════════════════════════
def send(ser, cmd):
    ser.write((cmd + "\n").encode())

def print_help():
    print("""
Commands:
  b:<msg>          Send message to Node B
  c:<msg>          Send message to Node C
  all:<msg>        Broadcast to all nodes
  upload <path>    Upload file to Pinata IPFS and broadcast CID
  quit             Exit bridge
""")

# ══════════════════════════════════════════════════════════════
# Main
# ══════════════════════════════════════════════════════════════
def main():
    print("=" * 52)
    print("  AI MESH  —  Bridge v1.0")
    print(f"  Port: {SERIAL_PORT}  |  Baud: {BAUD_RATE}")
    print("  Type 'help' for commands")
    print("=" * 52)

    try:
        ser = serial.Serial(SERIAL_PORT, BAUD_RATE, timeout=1)
        print(f"[BRIDGE] Connected to {SERIAL_PORT}\n")
    except Exception as e:
        print(f"[BRIDGE] Cannot open {SERIAL_PORT}: {e}")
        print("[BRIDGE] Check the COM port number in bridge.py (SERIAL_PORT)")
        sys.exit(1)

    threading.Thread(target=serial_reader, args=(ser,), daemon=True).start()

    while True:
        try:
            cmd = input("mesh> ").strip()
        except (KeyboardInterrupt, EOFError):
            break

        if not cmd:
            continue

        low = cmd.lower()

        if low in ("quit", "exit"):
            break
        elif low == "help":
            print_help()
        elif low.startswith("upload "):
            filepath = cmd[7:].strip().strip('"')
            if not os.path.exists(filepath):
                print(f"[BRIDGE] File not found: {filepath}")
                continue
            cid = upload_to_pinata(filepath)
            if cid:
                payload = f"CID:{cid}"
                if len(payload) > 63:
                    print(f"[BRIDGE] WARNING: CID too long ({len(payload)} chars), truncating")
                    payload = payload[:63]
                send(ser, f"ALL:{payload}")
                print(f"[BRIDGE] CID broadcast sent")
        else:
            send(ser, cmd)

    ser.close()
    print("[BRIDGE] Disconnected")

if __name__ == "__main__":
    main()
