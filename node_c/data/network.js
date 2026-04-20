'use strict';
// ══════════════════════════════════════════════════════════════
//  network.js  —  Network Dashboard logic
//  Depends on: app.js, crypto.js, ipfs.js
// ══════════════════════════════════════════════════════════════

let meshKey    = null;
let passphrase = '';

// ── Tab switching ─────────────────────────────────────────────
function showTab(name) {
  document.querySelectorAll('.tab-pane').forEach(el => el.classList.remove('active'));
  document.querySelectorAll('.tab-btn').forEach(el  => el.classList.remove('active'));
  document.getElementById('tab-' + name).classList.add('active');
  document.querySelector('[data-tab="' + name + '"]').classList.add('active');
}

// ── Status helper ─────────────────────────────────────────────
function setStatus(id, msg, type) {
  const el = document.getElementById(id);
  if (!el) return;
  const cls = { success: 'text-green', error: 'text-red', info: 'text-accent' }[type] || '';
  el.innerHTML = '<span class="' + cls + '">' + msg + '</span>';
}

// ── SECURITY TAB ──────────────────────────────────────────────
async function setupKey() {
  passphrase = document.getElementById('inp-passphrase').value;
  if (!passphrase) { setStatus('st-key', 'Enter a passphrase', 'error'); return; }
  try {
    meshKey = await deriveKey(passphrase);
    const tag = await hmacSign('NODE-' + (window.nodeID || '?'), passphrase);
    document.getElementById('node-hmac').innerHTML =
      '<span class="text-muted">Identity tag (HMAC): </span>' +
      '<code style="color:var(--accent);font-size:12px">' + tag + '</code><br>' +
      '<span class="text-muted" style="font-size:11px">Share this with mesh peers to verify your identity</span>';
    setStatus('st-key', 'AES-256-GCM key ready', 'success');
  } catch (e) { setStatus('st-key', e.message, 'error'); }
}

// ── FILES TAB ─────────────────────────────────────────────────
function savePinataKeys() {
  localStorage.setItem('p_key', document.getElementById('inp-pkey').value);
  localStorage.setItem('p_sec', document.getElementById('inp-psec').value);
  setStatus('st-pinata', 'Keys saved in browser (not sent to ESP32)', 'success');
}

async function uploadFile() {
  if (!meshKey) { setStatus('st-upload', 'Set encryption key first', 'error'); return; }
  const file = document.getElementById('inp-file').files[0];
  if (!file) { setStatus('st-upload', 'Select a file', 'error'); return; }
  const apiKey = localStorage.getItem('p_key');
  const apiSec = localStorage.getItem('p_sec');
  if (!apiKey) { setStatus('st-upload', 'Enter Pinata API keys first', 'error'); return; }
  try {
    setStatus('st-upload', 'Reading file...', 'info');
    const raw  = await file.arrayBuffer();
    setStatus('st-upload', 'Encrypting with AES-256-GCM...', 'info');
    const enc  = await encryptData(raw, meshKey);
    const blob = new Blob([enc], { type: 'application/octet-stream' });
    setStatus('st-upload', 'Uploading to IPFS via Pinata...', 'info');
    const cid  = await pinataUpload(blob, file.name + '.enc', apiKey, apiSec);
    setStatus('st-upload', 'Uploaded! CID: <code>' + cid + '</code>', 'success');
    // Share CID via mesh
    await fetch('/api/share-cid', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ cid })
    });
    setStatus('st-upload', 'CID: <code>' + cid + '</code> — shared with all nodes via mesh', 'success');
    loadCIDInbox();
  } catch (e) { setStatus('st-upload', e.message, 'error'); }
}

async function downloadDecrypt() {
  if (!meshKey) { setStatus('st-dl', 'Set encryption key first', 'error'); return; }
  const cid = document.getElementById('inp-cid').value.trim();
  if (!cid) { setStatus('st-dl', 'Enter a CID', 'error'); return; }
  try {
    setStatus('st-dl', 'Fetching from IPFS...', 'info');
    const data = await ipfsGet(cid);
    setStatus('st-dl', 'Decrypting...', 'info');
    const dec  = await decryptData(new Uint8Array(data), meshKey);
    // Try text first, then binary download
    try {
      const txt = new TextDecoder().decode(dec);
      setStatus('st-dl', 'Decrypted text: <pre style="margin:6px 0;white-space:pre-wrap;font-size:11px">' + escHtml(txt.slice(0, 500)) + '</pre>', 'success');
    } catch {
      const url = URL.createObjectURL(new Blob([dec]));
      const a   = Object.assign(document.createElement('a'), { href: url, download: 'decrypted_' + cid.slice(0, 8) });
      a.click(); URL.revokeObjectURL(url);
      setStatus('st-dl', 'Binary file downloaded', 'success');
    }
  } catch (e) { setStatus('st-dl', e.message + ' (wrong passphrase?)', 'error'); }
}

function useCID(cid) {
  document.getElementById('inp-cid').value = cid;
  showTab('files');
  document.getElementById('inp-cid').focus();
}

function loadCIDInbox() {
  fetch('/api/cids').then(r => r.json()).then(cids => {
    const el = document.getElementById('cid-inbox');
    if (!cids.length) { el.innerHTML = '<span class="text-muted">No CIDs received yet from mesh</span>'; return; }
    el.innerHTML = cids.slice().reverse().map(cid =>
      '<div style="display:flex;align-items:center;gap:8px;padding:5px 0;border-bottom:1px solid var(--border2)">' +
      '<code style="flex:1;font-size:11px;color:var(--accent);word-break:break-all">' + escHtml(cid) + '</code>' +
      '<button class="btn-sm" onclick="useCID(\'' + escHtml(cid) + '\')">Use</button>' +
      '</div>'
    ).join('');
  }).catch(() => {});
}

// ── LEDGER TAB ────────────────────────────────────────────────
const EVENT_COLORS = {
  GENESIS: 'text-muted', SEND: 'text-accent', RECV: 'text-green',
  RELAY: 'text-yellow', IPFS_SHARE: 'text-green', CID_RECV: 'text-accent'
};

function loadBlockchain() {
  const el = document.getElementById('bc-table');
  el.innerHTML = '<span class="text-muted">Loading...</span>';
  fetch('/api/blockchain').then(r => r.json()).then(blocks => {
    if (!blocks.length) { el.innerHTML = '<span class="text-muted">Empty ledger</span>'; return; }
    el.innerHTML =
      '<table><thead><tr>' +
      '<th>#</th><th>Time</th><th>Node</th><th>Event</th><th>Data</th><th>Hash</th>' +
      '</tr></thead><tbody>' +
      blocks.slice().reverse().map(b =>
        '<tr>' +
        '<td>' + b.i + '</td>' +
        '<td>' + b.t + 's</td>' +
        '<td>' + (b.s === 0 ? 'SYS' : 'Node ' + b.s) + '</td>' +
        '<td><span class="' + (EVENT_COLORS[b.e] || '') + '">' + escHtml(b.e) + '</span></td>' +
        '<td style="max-width:140px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap" title="' + escHtml(b.d) + '">' + escHtml(b.d) + '</td>' +
        '<td style="color:var(--muted);font-size:10px">' + (b.h || '').slice(0, 10) + '&hellip;</td>' +
        '</tr>'
      ).join('') +
      '</tbody></table>';
  }).catch(() => { el.innerHTML = '<span class="text-muted">WiFi mode required</span>'; });
}

function verifyChain() {
  fetch('/api/blockchain/verify').then(r => r.json()).then(d => {
    document.getElementById('verify-result').innerHTML = d.valid
      ? '<span class="text-green">✓ Chain intact — no tampering detected</span>'
      : '<span class="text-red">✗ TAMPERED — hash mismatch detected!</span>';
  });
}

// ── Utility ───────────────────────────────────────────────────
function escHtml(s) {
  return String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;');
}

// ── Page init ─────────────────────────────────────────────────
function initNetworkDashboard() {
  // Restore Pinata keys from localStorage
  const pk = localStorage.getItem('p_key'), ps = localStorage.getItem('p_sec');
  if (pk) document.getElementById('inp-pkey').value = pk;
  if (ps) document.getElementById('inp-psec').value = ps;

  // Tab buttons
  document.querySelectorAll('.tab-btn').forEach(btn =>
    btn.addEventListener('click', () => showTab(btn.dataset.tab))
  );

  // Load status
  fetchStatus().then(d => {
    window.nodeID = d.id;
    const el = document.getElementById('wifi-status');
    if (d.mode === 'WIFI') {
      el.className = 'status-bar status-connected';
      el.innerHTML = '<span class="text-green">Connected</span> &nbsp; IP: ' + d.ip + ' &nbsp; Uptime: ' + d.uptime + 's';
      loadBlockchain();
      loadCIDInbox();
      setInterval(loadCIDInbox, 6000);
    } else {
      el.className = 'status-bar status-disconnected';
      el.innerHTML = '<span class="text-yellow">Not connected</span> — features require WiFi';
    }
  }).catch(() => {});
}
