'use strict';

/*
 * test_client.js — Test de bout en bout de l'Étape 6 (sans client C) :
 * deux clients WebSocket simulés créent/rejoignent une salle via un code à
 * 4 caractères, envoient des InputPacket binaires à 60 Hz, et vérifient qu'ils
 * reçoivent des SnapshotPacket à 30 Hz cohérents (positions qui bougent,
 * ack_tick qui avance, collectibles présents).
 *
 * Usage : node server.js dans un terminal, puis `node test_client.js`.
 */

const WebSocket = require('ws');

const PORT = Number(process.env.PORT || 8090);
const BTN_LEFT = 1 << 0;
const BTN_RIGHT = 1 << 1;
const DURATION_S = 4;

function makeInputPacket(clientTick, buttons, tx = 0, ty = 0) {
  const buf = Buffer.alloc(8);
  buf.writeUInt8(1, 0); // INPUT_STATE
  buf.writeUInt8(buttons, 1);
  buf.writeUInt16LE(clientTick, 2);
  buf.writeUInt16LE(tx, 4);
  buf.writeUInt16LE(ty, 6);
  return buf;
}

function parseSnapshot(buf) {
  const players = [];
  for (let i = 0; i < 2; i++) {
    const o = 10 + i * 20;
    players.push({
      x: buf.readFloatLE(o),
      y: buf.readFloatLE(o + 4),
      vx: buf.readFloatLE(o + 8),
      vy: buf.readFloatLE(o + 12),
      score: buf.readUInt8(o + 16),
      facing: buf.readInt8(o + 19),
      onGround: buf.readUInt8(137 + i * 2),
      standingOn: buf.readInt8(138 + i * 2),
    });
  }
  let gems = 0;
  let cards = 0;
  for (let i = 0; i < 8; i++) {
    const o = 50 + i * 10;
    if (buf.readUInt8(o + 9) === 0) continue;
    if (buf.readUInt8(o + 8) === 1) gems++;
    if (buf.readUInt8(o + 8) === 2) cards++;
  }
  return {
    msgType: buf.readUInt8(0),
    phase: buf.readUInt8(1),
    serverTick: buf.readUInt32LE(2),
    ackTick: buf.readUInt32LE(6),
    players,
    gems,
    cards,
    // extension Étape 7 (réconciliation)
    size: buf.length,
    countdown: buf.readUInt16LE(359),
    rngState: buf.readUInt32LE(130),
    spawnTimer: buf.readUInt16LE(134),
    winner: buf.readInt8(136),
    lastButtons: [buf.readUInt8(141), buf.readUInt8(142)],
    gem0Vy: buf.readFloatLE(143 + 4),
  };
}

async function run() {
  const url = `ws://127.0.0.1:${PORT}`;
  const A = new WebSocket(url);
  const B = new WebSocket(url);
  let roomCode = null;
  let aPlayer = -1;
  let bPlayer = -1;
  let started = false;
  let aSnapCount = 0;
  let bSnapCount = 0;
  let aLastAck = 0;
  let bLastAck = 0;
  let aStartX = null;
  let aLastX = null;
  let sawGems = 0;
  let tickA = 0;
  let tickB = 0;
  let aSnap = null;
  let bSnap = null;
  let firstCountdown = -1;
  const failures = [];

  const check = (cond, label) => {
    console.log(`  ${cond ? 'PASS' : 'FAIL'}  ${label}`);
    if (!cond) failures.push(label);
  };

  await new Promise((res) => A.on('open', res));
  await new Promise((res) => B.on('open', res));
  console.log('[test] 2 connexions WebSocket ouvertes');

  A.on('message', (data, isBinary) => {
    if (!isBinary) {
      const msg = JSON.parse(data.toString());
      if (msg.type === 'room') {
        roomCode = msg.code;
        aPlayer = msg.player;
        console.log(`[test] A a créé la salle ${roomCode} (joueur ${aPlayer})`);
      }
      if (msg.type === 'start') {
        started = true;
        console.log(`[test] A a reçu 'start'`);
      }
      return;
    }
    const s = parseSnapshot(data);
    aSnapCount++;
    aLastAck = s.ackTick;
    if (aSnapCount === 1) firstCountdown = s.countdown;
    aSnap = s;
    if (aStartX === null) aStartX = s.players[aPlayer].x;
    aLastX = s.players[aPlayer].x;
    sawGems = Math.max(sawGems, s.gems + s.cards);
  });

  B.on('message', (data, isBinary) => {
    if (!isBinary) {
      const msg = JSON.parse(data.toString());
      if (msg.type === 'room') {
        bPlayer = msg.player;
        console.log(`[test] B a rejoint la salle ${msg.code} (joueur ${bPlayer})`);
      }
      if (msg.type === 'start') console.log(`[test] B a reçu 'start'`);
      if (msg.type === 'error') {
        console.log(`[test] B erreur: ${msg.reason}`);
        failures.push('join error ' + msg.reason);
      }
      return;
    }
    const s = parseSnapshot(data);
    bSnapCount++;
    bLastAck = s.ackTick;
    bSnap = s;
  });

  // A crée la salle
  A.send(JSON.stringify({ type: 'create' }));
  await new Promise((r) => setTimeout(r, 300));
  check(/^[A-Z2-9]{4}$/.test(roomCode || ''), `code de salon à 4 caractères (reçu: ${roomCode})`);
  check(aPlayer === 0, `A est le joueur 0 (reçu: ${aPlayer})`);

  // B rejoint par code
  B.send(JSON.stringify({ type: 'join', code: roomCode }));
  await new Promise((r) => setTimeout(r, 300));
  check(bPlayer === 1, `B est le joueur 1 (reçu: ${bPlayer})`);
  check(started, `la partie démarre automatiquement à 2 joueurs`);

  // Envoi d'inputs binaires à 60 Hz : A court à droite, B à gauche
  const inputTimer = setInterval(() => {
    tickA++;
    tickB++;
    A.send(makeInputPacket(tickA, BTN_RIGHT));
    B.send(makeInputPacket(tickB, BTN_LEFT));
  }, 1000 / 60);

  await new Promise((r) => setTimeout(r, DURATION_S * 1000));
  clearInterval(inputTimer);

  console.log(`[test] snapshots reçus : A=${aSnapCount} B=${bSnapCount} (attendu ~${DURATION_S * 30})`);
  check(aSnapCount >= DURATION_S * 25 && aSnapCount <= DURATION_S * 35, 'A reçoit ~30 snapshots/s');
  check(bSnapCount >= DURATION_S * 25 && bSnapCount <= DURATION_S * 35, 'B reçoit ~30 snapshots/s');
  check(aLastAck > 0 && aLastAck >= tickA - 5, `ack_tick de A avance (ack=${aLastAck}, dernier tick envoyé=${tickA})`);
  check(bLastAck > 0 && bLastAck >= tickB - 5, `ack_tick de B avance (ack=${bLastAck}, dernier tick envoyé=${tickB})`);
  check(aStartX !== null && Math.abs(aLastX - aStartX) > 50, `le joueur A a bougé (x: ${aStartX?.toFixed(1)} -> ${aLastX?.toFixed(1)})`);
  check(sawGems >= 3, `collectibles (gemmes+cartes) présents dans les snapshots (max vu: ${sawGems})`);

  // --- Extension Étape 7 : champs de réconciliation présents et cohérents ---
  check(aSnap && aSnap.size === 361, `snapshot fait 361 octets (reçu: ${aSnap?.size})`);
  check(firstCountdown > 0, `décompte serveur présent au début (1er snapshot: ${firstCountdown} ticks restants)`);
  check(aSnap && aSnap.countdown === 0, `décompte terminé après 3 s (dernier snapshot: ${aSnap?.countdown})`);
  check(aSnap && aSnap.rngState !== 0, `rng_state présent dans le snapshot (${aSnap?.rngState})`);
  check(aSnap && bSnap && aSnap.rngState === bSnap.rngState, `les 2 clients voient le même rng_state (${aSnap?.rngState} vs ${bSnap?.rngState})`);
  check(aSnap && aSnap.players[0].onGround === 1, `p0.on_ground=1 au sol (reçu: ${aSnap?.players[0].onGround})`);
  check(aSnap && (aSnap.lastButtons[0] & BTN_RIGHT) !== 0, `derniers boutons p0 = RIGHT dans le snapshot (reçu: ${aSnap?.lastButtons[0]})`);
  check(aSnap && (aSnap.lastButtons[1] & BTN_LEFT) !== 0, `derniers boutons p1 = LEFT dans le snapshot (reçu: ${aSnap?.lastButtons[1]})`);

  A.close();
  B.close();
  await new Promise((r) => setTimeout(r, 300));

  if (failures.length) {
    console.error(`\n[test] ÉCHEC (${failures.length}): ${failures.join(' | ')}`);
    process.exit(1);
  }
  console.log('\n[test] SUCCÈS — Étape 6 validée : salle par code, appairage, simulation 60 Hz, snapshots 30 Hz.');
  process.exit(0);
}

run().catch((e) => {
  console.error('[test] erreur:', e);
  process.exit(1);
});
