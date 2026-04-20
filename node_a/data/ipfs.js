'use strict';
// ══════════════════════════════════════════════════════════════
//  ipfs.js  —  Pinata cloud IPFS upload + gateway fetch
// ══════════════════════════════════════════════════════════════

// ── Upload encrypted blob to Pinata ──────────────────────────
async function pinataUpload(blob, filename, apiKey, apiSecret) {
  const form = new FormData();
  form.append('file', blob, filename);
  form.append('pinataMetadata', JSON.stringify({ name: filename }));
  form.append('pinataOptions',  JSON.stringify({ cidVersion: 0 }));

  const res = await fetch('https://api.pinata.cloud/pinning/pinFileToIPFS', {
    method: 'POST',
    headers: { pinata_api_key: apiKey, pinata_secret_api_key: apiSecret },
    body: form
  });
  if (!res.ok) {
    const err = await res.text();
    throw new Error('Pinata error ' + res.status + ': ' + err);
  }
  const json = await res.json();
  return json.IpfsHash;  // CIDv0 e.g. "QmXxx..."
}

// ── Fetch from IPFS gateway ───────────────────────────────────
async function ipfsGet(cid) {
  const gateways = [
    'https://gateway.pinata.cloud/ipfs/',
    'https://ipfs.io/ipfs/',
    'https://cloudflare-ipfs.com/ipfs/'
  ];
  for (const gw of gateways) {
    try {
      const res = await fetch(gw + cid);
      if (res.ok) return res.arrayBuffer();
    } catch (_) { /* try next */ }
  }
  throw new Error('All IPFS gateways failed');
}
