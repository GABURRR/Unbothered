'use strict';

/*
 * server.js — Serveur WebSocket autoritaire d'Unbothered.
 *
 * - Hors partie (salon) : messages JSON texte {type:'create'|'join', code}.
 * - En partie : uniquement des paquets binaires (InputPacket / SnapshotPacket).
 *
 * Usage : node server.js   (port 8090 par défaut, surchargeable via PORT=xxxx)
 * Exposition à distance : tunnel Playit.gg / Ngrok devant ce port.
 */

const { WebSocketServer } = require('ws');
const { GameRoom, generateRoomCode } = require('./game_room');

const PORT = Number(process.env.PORT || 8090);
const rooms = new Map(); // Map<code, GameRoom>

const wss = new WebSocketServer({ port: PORT });
console.log(`[server] WebSocket en écoute sur ws://0.0.0.0:${PORT}`);

wss.on('connection', (ws) => {
  ws.room = null;
  console.log(`[server] connexion (${wss.clients.size} client(s))`);

  ws.on('message', (data, isBinary) => {
    // --- Paquets binaires : uniquement des InputPacket en cours de partie ---
    if (isBinary) {
      if (ws.room) ws.room.handleInput(ws, data);
      return;
    }

    // --- Messages texte JSON : gestion des salons uniquement ---
    let msg;
    try {
      msg = JSON.parse(data.toString());
    } catch {
      return;
    }

    if (ws.room && msg.type === 'rematch') {
      ws.room.rematch(); // revanche après game over
      return;
    }

    if (msg.type === 'create') {
      if (ws.room) return;
      const code = generateRoomCode(rooms);
      const room = new GameRoom(code, rooms);
      rooms.set(code, room);
      room.init().then(() => {
        const index = room.addPlayer(ws);
        ws.room = room;
        ws.send(JSON.stringify({ type: 'room', code, player: index, state: 'lobby' }));
        console.log(`[server] salle ${code} créée par le joueur ${index}`);
      }).catch((err) => {
        console.error('[server] échec chargement physics_wasm:', err);
        ws.send(JSON.stringify({ type: 'error', reason: 'server_error' }));
        room.close();
      });
    } else if (msg.type === 'join') {
      if (ws.room) return;
      const code = String(msg.code || '').toUpperCase();
      const room = rooms.get(code);
      if (!room) {
        ws.send(JSON.stringify({ type: 'error', reason: 'no_room', code }));
        return;
      }
      if (room.started || room.playerCount >= 2) {
        ws.send(JSON.stringify({ type: 'error', reason: 'room_full', code }));
        return;
      }
      const index = room.addPlayer(ws);
      ws.room = room;
      ws.send(JSON.stringify({ type: 'room', code, player: index, state: 'lobby' }));
      console.log(`[server] joueur ${index} a rejoint la salle ${code}`);
      room.start(); // démarre automatiquement dès que 2 joueurs sont là
    }
  });

  ws.on('close', () => {
    console.log(`[server] déconnexion (${wss.clients.size} client(s))`);
    const room = ws.room;
    if (!room) return;
    const slot = room.removePlayer(ws);
    ws.room = null;
    if (!slot) return;
    if (room.started) {
      // Déconnexion en cours de match : on prévient l'adversaire et on ferme la salle
      for (const p of room.players) {
        if (p) p.ws.send(JSON.stringify({ type: 'opponent_left', code: room.code }));
      }
      room.close();
    } else if (room.playerCount === 0) {
      room.close();
    }
  });

  ws.on('error', (err) => console.error('[server] erreur ws:', err.message));
});
