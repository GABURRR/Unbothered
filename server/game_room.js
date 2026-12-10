'use strict';

/*
 * game_room.js — Une salle de jeu privée (code à 4 caractères) avec son propre
 * module physics_wasm (mémoire WASM isolée par salle).
 *
 * Boucle de simulation : 60 Hz fixe, appelle _wasm_step(FIXED_DT).
 * Diffusion : SnapshotPacket binaire à 30 Hz (tous les 2 ticks), personnalisé
 * par joueur (champ ack_tick).
 *
 * Protocole binaire (little-endian), figé à l'Étape 1 :
 *   Client -> Serveur, InputPacket (8 octets, envoyé à 60 Hz) :
 *     [0]    uint8  msg_type = 1 (INPUT_STATE)
 *     [1]    uint8  buttons (BTN_LEFT/RIGHT/JUMP/USE_CARD/DOWN)
 *     [2..3] uint16 client_tick
 *     [4..5] uint16 target_x
 *     [6..7] uint16 target_y
 *   Serveur -> Client, SnapshotPacket (355 octets, voir wasm_bridge.h) :
 *     [0]    uint8  msg_type = 2
 *     [1]    uint8  phase
 *     [2..5] uint32 server_tick
 *     [6..9] uint32 ack_tick
 *     [10..] 2 joueurs x 20 octets (x,y,vx,vy,score,card_id,status_flags,facing)
 *     [50..] 8 collectibles x 10 octets (x,y,type,state)
 *     [130..] extension réconciliation (rng, spawn_timer, winner, on_ground,
 *             derniers boutons, vx/vy/pickup_timer des collectibles)
 */

const crypto = require('crypto');
const path = require('path');
// Chemin relatif à ce fichier : le serveur se lance depuis n'importe quel dossier.
const createPhysicsModule = require(path.join(__dirname, '..', 'build-web', 'physics_wasm.js'));

const TICK_RATE = 60;
const FIXED_DT = 1 / 60;
const SNAPSHOT_EVERY_N_TICKS = 2; // 60 Hz / 2 = 30 Hz
const INPUT_MSG_TYPE = 1;
const SNAPSHOT_MSG_TYPE = 2;
const SNAPSHOT_SIZE = 361; // doit correspondre à SNAPSHOT_SIZE dans src/shared/wasm_bridge.h
const SNAP_OFF_COUNTDOWN = 359;
const START_DELAY_TICKS = 180; // décompte de 3,0 s avant le début de la sim (60 Hz)
const MAX_PLAYERS = 2;

/* Alphabet sans caractères ambigus (pas de 0/O, 1/I/L) */
const CODE_ALPHABET = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789';
const CODE_LENGTH = 4;

function generateRoomCode(rooms) {
  let code;
  do {
    code = '';
    for (let i = 0; i < CODE_LENGTH; i++) {
      code += CODE_ALPHABET[crypto.randomInt(CODE_ALPHABET.length)];
    }
  } while (rooms.has(code));
  return code;
}

class GameRoom {
  constructor(code, rooms) {
    this.code = code;
    this.rooms = rooms; // Map<code, GameRoom> pour garantir l'unicité des codes
    this.players = [null, null]; // { ws, index, ackTick }
    this.module = null; // instance WASM privée à cette salle
    this.snapPtr = 0;
    this.tick = 0;
    this.started = false;
    this.interval = null;
  }

  async init() {
    // MODULARIZE : chaque appel crée un module avec sa propre mémoire WASM
    this.module = await createPhysicsModule();
    this.module._wasm_reset_game();
    this.snapPtr = this.module._wasm_get_snapshot_buffer();
  }

  get playerCount() {
    return this.players.filter(Boolean).length;
  }

  /* Retourne l'index du joueur (0 ou 1), ou -1 si la salle est pleine/complète */
  addPlayer(ws) {
    const idx = this.players.findIndex((p) => p === null);
    if (idx === -1) return -1;
    this.players[idx] = { ws, index: idx, ackTick: 0 };
    return idx;
  }

  removePlayer(ws) {
    const slot = this.players.find((p) => p && p.ws === ws);
    if (!slot) return null;
    this.players[slot.index] = null;
    return slot;
  }

  sendJson(ws, obj) {
    if (ws.readyState === ws.OPEN) ws.send(JSON.stringify(obj));
  }

  /* Démarre la partie dès que 2 joueurs sont connectés (avec décompte de 3 s) */
  start() {
    if (this.started || this.playerCount < MAX_PLAYERS) return false;
    this.started = true;
    this.module._wasm_reset_game();
    this.tick = 0;
    this.startDelay = START_DELAY_TICKS;
    for (const p of this.players) {
      if (p) this.sendJson(p.ws, { type: 'start', code: this.code, player: p.index });
    }
    console.log(`[room ${this.code}] partie démarrée (2 joueurs), décompte ${START_DELAY_TICKS} ticks`);
    this.interval = setInterval(() => this.loop(), 1000 / TICK_RATE);
    return true;
  }

  /* Revanche demandée par un joueur en fin de partie */
  rematch() {
    if (!this.started) return;
    this.module._wasm_reset_game();
    this.tick = 0;
    this.startDelay = START_DELAY_TICKS;
    this.overNotified = false;
    for (const p of this.players) {
      if (p) this.sendJson(p.ws, { type: 'start', code: this.code, player: p.index });
    }
    console.log(`[room ${this.code}] revanche lancée`);
  }

  /* Boucle à 60 Hz : la sim ne tourne qu'une fois le décompte terminé ;
   * snapshots à 30 Hz avec le champ start_countdown renseigné */
  loop() {
    if (this.startDelay > 0) {
      this.startDelay--;
    } else {
      this.module._wasm_step(FIXED_DT);
    }
    this.tick++;

    if (this.tick % SNAPSHOT_EVERY_N_TICKS === 0) {
      this.broadcastSnapshot();
    }
  }

  broadcastSnapshot() {
    const mod = this.module;
    mod._wasm_pack_snapshot(this.snapPtr);
    const heap = mod.HEAPU8;
    const phase = heap[this.snapPtr + 1];

    for (const p of this.players) {
      if (!p || p.ws.readyState !== p.ws.OPEN) continue;
      // ack_tick personnalisé : dernier client_tick reçu de CE client
      const ack = p.ackTick >>> 0;
      heap[this.snapPtr + 6] = ack & 0xff;
      heap[this.snapPtr + 7] = (ack >> 8) & 0xff;
      heap[this.snapPtr + 8] = (ack >> 16) & 0xff;
      heap[this.snapPtr + 9] = (ack >> 24) & 0xff;
      // start_countdown (décompte serveur avant le début de la sim)
      const cd = this.startDelay >>> 0;
      heap[this.snapPtr + SNAP_OFF_COUNTDOWN] = cd & 0xff;
      heap[this.snapPtr + SNAP_OFF_COUNTDOWN + 1] = (cd >> 8) & 0xff;
      // Buffer.from(TypedArray) copie les octets : sûr malgré la réutilisation du buffer
      p.ws.send(Buffer.from(heap.subarray(this.snapPtr, this.snapPtr + SNAPSHOT_SIZE)));
    }

    if (phase === 2 /* PHASE_GAME_OVER */ && !this.overNotified) {
      this.overNotified = true;
      for (const p of this.players) {
        if (p) this.sendJson(p.ws, { type: 'game_over' });
      }
      console.log(`[room ${this.code}] partie terminée au tick ${this.tick}`);
    }
  }

  /* Paquet binaire InputPacket reçu d'un client pendant la partie */
  handleInput(ws, data) {
    if (!this.started || data.length < 8 || data[0] !== INPUT_MSG_TYPE) return;
    const slot = this.players.find((p) => p && p.ws === ws);
    if (!slot) return;

    const buttons = data[1];
    const clientTick = data.readUInt16LE(2);
    const targetX = data.readUInt16LE(4);
    const targetY = data.readUInt16LE(6);

    this.module._wasm_set_input(slot.index, buttons, targetX, targetY);
    slot.ackTick = clientTick; // mémorisé pour le champ ack_tick du snapshot
  }

  close() {
    if (this.interval) {
      clearInterval(this.interval);
      this.interval = null;
    }
    this.rooms.delete(this.code);
    console.log(`[room ${this.code}] fermée`);
  }
}

module.exports = { GameRoom, generateRoomCode, SNAPSHOT_SIZE, SNAPSHOT_MSG_TYPE, TICK_RATE };
