'use strict';

// ── DOM helper ────────────────────────────────────────────────
const $ = id => document.getElementById(id);

// ── Mode badge ────────────────────────────────────────────────
function setMode(mode) {
  const el = $('badge-mode');
  if (!el) return;
  el.textContent = mode;
  el.className = 'badge badge-' + (mode === 'WIFI' ? 'wifi' : 'mesh');
}

// ── Status fetch (used by both pages) ────────────────────────
function fetchStatus() {
  return fetch('/api/status')
    .then(r => r.json())
    .then(d => {
      const title = $('node-title');
      if (title) title.textContent = 'AI MESH \u2014 ' + d.name;

      if ($('meta-ip'))     $('meta-ip').textContent     = d.ip;
      if ($('meta-mac'))    $('meta-mac').textContent    = d.mac;
      if ($('meta-uptime')) $('meta-uptime').textContent = d.uptime + 's';

      setMode(d.mode);
      return d;
    });
}

// ── Stats rendering (data-driven, works for all node types) ──
const STAT_LABELS = {
  fwd:     'Forwarded',
  pB:      'Pending\u2192B',
  pC:      'Pending\u2192C',
  ratio:   'Delivery %',
  ml:      'ML State',
  route:   'Last Route',
  retries: 'Retries',
  pending: 'Pending',
  status:  'Last Status'
};

const ML_COLORS = {
  GOOD:     'text-green',
  DEGRADED: 'text-yellow',
  FAILING:  'text-red'
};

function renderStats(data) {
  const row = $('stats-row');
  if (!row) return;
  row.innerHTML = '';

  for (const [key, val] of Object.entries(data)) {
    const colorClass = (key === 'ml') ? (ML_COLORS[val] || '') : '';
    const label      = STAT_LABELS[key] || key;

    const box = document.createElement('div');
    box.className = 'stat-box';
    box.innerHTML =
      '<div class="stat-value ' + colorClass + '">' + val + '</div>' +
      '<div class="stat-label">' + label + '</div>';
    row.appendChild(box);
  }
}

// ── Mesh Dashboard ────────────────────────────────────────────
function refreshMesh() {
  fetchStatus().catch(() => {});

  fetch('/api/stats')
    .then(r => r.json())
    .then(renderStats)
    .catch(() => {});

  fetch('/api/log')
    .then(r => r.text())
    .then(text => {
      const el = $('log-box');
      if (!el) return;
      el.textContent = text;
      el.scrollTop   = el.scrollHeight;
    })
    .catch(() => {});
}

function initMeshDashboard() {
  refreshMesh();
  setInterval(refreshMesh, 2000);
}

// ── Group Broadcast (Week 4) ──────────────────────────────────
let _bcastTimer = null;

function sendBroadcastMsg() {
  const inp = $('bcast-msg');
  const msg = inp ? inp.value.trim() : '';
  if (!msg) { _setBcastSt('Enter a message', 'error'); return; }
  const btn = $('bcast-btn');
  if (btn) btn.disabled = true;
  _setBcastSt('Sending to all nodes...', 'info');
  fetch('/api/broadcast', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ msg })
  }).then(r => {
    if (!r.ok) return r.text().then(t => { throw new Error(t); });
    if (inp) inp.value = '';
    _pollBcast();
  }).catch(e => {
    _setBcastSt(e.message, 'error');
    if (btn) btn.disabled = false;
  });
}

function _pollBcast() {
  if (_bcastTimer) clearInterval(_bcastTimer);
  let ticks = 0;
  _bcastTimer = setInterval(() => {
    fetch('/api/bcast-status').then(r => r.json()).then(d => {
      const btn = $('bcast-btn');
      const p1  = d.peer1 || 'Peer1';
      const p2  = d.peer2 || 'Peer2';
      if (!d.active) {
        clearInterval(_bcastTimer); _bcastTimer = null;
        if (btn) btn.disabled = false;
        if (!d.hasResult) return;
        const r1 = d.ack1
          ? '<span class="text-green">' + p1 + ' \u2713</span>'
          : '<span class="text-red">'   + p1 + ' \u2717</span>';
        const r2 = d.ack2
          ? '<span class="text-green">' + p2 + ' \u2713</span>'
          : '<span class="text-red">'   + p2 + ' \u2717</span>';
        _setBcastSt('Delivered &mdash; ' + r1 + ' &nbsp; ' + r2 + '  <span class="text-muted">(recorded in blockchain)</span>', 'done');
        return;
      }
      const r1 = d.ack1
        ? '<span class="text-green">' + p1 + ':ACK</span>'
        : '<span class="text-muted">' + p1 + ':wait&hellip;</span>';
      const r2 = d.ack2
        ? '<span class="text-green">' + p2 + ':ACK</span>'
        : '<span class="text-muted">' + p2 + ':wait&hellip;</span>';
      _setBcastSt('Waiting &mdash; ' + r1 + ' &nbsp; ' + r2 + ' (' + d.elapsed + 'ms)', 'info');
      if (++ticks > 24) {
        clearInterval(_bcastTimer); _bcastTimer = null;
        if (btn) btn.disabled = false;
        _setBcastSt('Timeout &mdash; check log for partial delivery', 'error');
      }
    }).catch(() => {});
  }, 500);
}

function _setBcastSt(msg, type) {
  const el = $('bcast-status');
  if (!el) return;
  const cls = { error: 'text-red', info: 'text-accent', done: 'text-green' }[type] || '';
  el.innerHTML = cls ? '<span class="' + cls + '">' + msg + '</span>' : msg;
}

// ── Network Dashboard ─────────────────────────────────────────
function initNetworkDashboard() {
  fetchStatus()
    .then(d => {
      const el = $('wifi-status');
      if (!el) return;

      if (d.mode === 'WIFI') {
        el.className = 'status-bar status-connected';
        el.innerHTML =
          '<span class="text-green">Connected</span>' +
          ' &nbsp; IP: ' + d.ip +
          ' &nbsp; Uptime: ' + d.uptime + 's';
      } else {
        el.className = 'status-bar status-disconnected';
        el.innerHTML =
          '<span class="text-yellow">Not connected</span>' +
          ' \u2014 running in ESP-NOW mesh mode only';
      }
    })
    .catch(() => {});
}
