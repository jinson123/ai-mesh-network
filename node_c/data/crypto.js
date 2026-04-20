'use strict';
// ══════════════════════════════════════════════════════════════
//  crypto.js  —  AES-256-GCM + HMAC-SHA256 (Web Crypto API)
//  All crypto runs in the browser — ESP32 never sees plaintext
// ══════════════════════════════════════════════════════════════

// ── Key derivation (PBKDF2 → AES-256-GCM key) ────────────────
async function deriveKey(passphrase) {
  const enc = new TextEncoder();
  const raw = await crypto.subtle.importKey(
    'raw', enc.encode(passphrase),
    { name: 'PBKDF2' }, false, ['deriveKey']
  );
  return crypto.subtle.deriveKey(
    { name: 'PBKDF2', salt: enc.encode('AI-MESH-V1'), iterations: 100000, hash: 'SHA-256' },
    raw,
    { name: 'AES-GCM', length: 256 },
    false, ['encrypt', 'decrypt']
  );
}

// ── AES-256-GCM encrypt ───────────────────────────────────────
// Returns Uint8Array: [12B IV] + [ciphertext + 16B tag]
async function encryptData(data, key) {
  const iv  = crypto.getRandomValues(new Uint8Array(12));
  const src = (data instanceof ArrayBuffer || ArrayBuffer.isView(data))
    ? data : new TextEncoder().encode(data);
  const enc = await crypto.subtle.encrypt({ name: 'AES-GCM', iv }, key, src);
  const out = new Uint8Array(12 + enc.byteLength);
  out.set(iv, 0);
  out.set(new Uint8Array(enc), 12);
  return out;
}

// ── AES-256-GCM decrypt ───────────────────────────────────────
async function decryptData(packed, key) {
  const buf = packed instanceof Uint8Array ? packed.buffer : packed;
  const iv  = buf.slice(0, 12);
  const enc = buf.slice(12);
  return crypto.subtle.decrypt({ name: 'AES-GCM', iv: new Uint8Array(iv) }, key, enc);
}

// ── HMAC-SHA256 node identity tag ─────────────────────────────
async function hmacSign(message, passphrase) {
  const enc  = new TextEncoder();
  const kmat = await crypto.subtle.importKey(
    'raw', enc.encode(passphrase),
    { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']
  );
  const sig = await crypto.subtle.sign('HMAC', kmat, enc.encode(message));
  return Array.from(new Uint8Array(sig))
    .map(b => b.toString(16).padStart(2, '0')).join('').slice(0, 16);
}

async function hmacVerify(message, tag, passphrase) {
  return (await hmacSign(message, passphrase)) === tag;
}

// ── Base64 helpers ────────────────────────────────────────────
function toBase64(buf) {
  return btoa(String.fromCharCode(...new Uint8Array(buf instanceof ArrayBuffer ? buf : buf.buffer)));
}
function fromBase64(b64) {
  return Uint8Array.from(atob(b64), c => c.charCodeAt(0));
}
