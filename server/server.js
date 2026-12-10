'use strict';

/*
 * server.js — Serveur autoritaire d'Unbothered : pages du jeu et salles de jeu.
 *
 * Un seul programme, un seul port (8090 par défaut) :
 *   - les pages du jeu sont servies en HTTP depuis build-web/ ;
 *   - les connexions WebSocket arrivent sur le même port.
 *
 * Messages échangés :
 *   - hors partie (salons) : JSON texte {type:'create'|'join'|'rematch', ...} ;
 *   - en partie : uniquement des paquets binaires (InputPacket / SnapshotPacket).
 *
 * Usage :
 *   node server.js                  port 8090, accessible depuis cette machine
 *   $env:HOST="0.0.0.0"             idem, et aussi depuis le réseau local
 *   $env:PORT="9000"                autre port
 *
 * Pour jouer à distance, lancer jouer_en_ligne.ps1 : il démarre ce serveur et
 * un tunnel Cloudflare qui rend ce port accessible depuis Internet.
 */

const fs = require('fs');
const http = require('http');
const path = require('path');
const { WebSocketServer } = require('ws');
const { GameRoom, generateRoomCode } = require('./game_room');

const PORT = Number(process.env.PORT || 8090);
const HOST = process.env.HOST || '127.0.0.1';
const WEB_DIR = path.join(__dirname, '..', 'build-web');
const PING_INTERVAL_MS = 30000; // maintient les connexions actives (salon sans échange)

/* Types des fichiers du jeu servis aux navigateurs. */
const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.wasm': 'application/wasm',
  '.data': 'application/octet-stream',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
};

const rooms = new Map(); // Map<code, GameRoom>

/** Sert un fichier de build-web ; la racine du site donne la page du jeu. */
function serveStatic(req, res) {
  let urlPath;
  try {
    urlPath = decodeURIComponent(new URL(req.url, 'http://localhost').pathname);
  } catch {
    res.writeHead(400).end('Requete invalide');
    return;
  }
  if (urlPath === '/') urlPath = '/game_client.html';

  // Reste volontairement dans build-web : un chemin contenant ".." est refusé.
  const filePath = path.normalize(path.join(WEB_DIR, urlPath));
  if (!filePath.startsWith(WEB_DIR + path.sep)) {
    res.writeHead(403).end('Acces refuse');
    return;
  }
  if (!MIME[path.extname(filePath).toLowerCase()]) {
    res.writeHead(404).end('Fichier introuvable');
    return;
  }

  fs.readFile(filePath, (err, data) => {
    if (err) {
      const missing = !fs.existsSync(path.join(WEB_DIR, 'game_client.html'));
      res.writeHead(missing ? 503 : 404, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end(missing
        ? 'Version navigateur non compilee : lancez "emcmake cmake -B build-web" puis "cmake --build build-web".'
        : 'Fichier introuvable');
      return;
    }
    res.writeHead(200, {
      'Content-Type': MIME[path.extname(filePath).toLowerCase()],
      'Content-Length': data.length,
      // le navigateur doit reverifier le fichier à chaque visite, pour que
      // toute recompilation soit prise en compte sans vider le cache
      'Cache-Control': 'no-cache',
    });
    if (req.method === 'HEAD') res.end();
    else res.end(data);
  });
}

const server = http.createServer(serveStatic);
const wss = new WebSocketServer({ server });

server.on('error', (err) => {
  if (err.code === 'EADDRINUSE') {
    console.error(`[server] Le port ${PORT} est deja utilise par un autre programme.`);
    console.error('[server] Fermez cet autre programme (ou un autre serveur de jeu deja lance), puis relancez.');
  } else {
    console.error('[server] Impossible de demarrer :', err.message);
  }
  process.exit(1);
});

server.listen(PORT, HOST, () => {
  console.log(`[server] Jeu disponible sur http://localhost:${PORT}`);
  console.log(`[server] Serveur de jeu en ecoute sur le port ${PORT} (${HOST})`);
  if (HOST === '127.0.0.1') {
    console.log('[server] Accessible uniquement depuis cette machine (utiliser un tunnel ou HOST=0.0.0.0 pour plus).');
  }
});

// Vérifie périodiquement que les clients sont toujours là ; le navigateur
// répond à la requête de lui-même, sans que le jeu ait à s'en occuper.
const pingTimer = setInterval(() => {
  for (const ws of wss.clients) {
    if (ws.isAlive === false) {
      ws.terminate();
      continue;
    }
    ws.isAlive = false;
    ws.ping();
  }
}, PING_INTERVAL_MS);
pingTimer.unref();

wss.on('connection', (ws) => {
  ws.room = null;
  ws.isAlive = true;
  ws.on('pong', () => { ws.isAlive = true; });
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
        if (ws.readyState !== ws.OPEN) {
          // le joueur est parti pendant le chargement : la salle est inutile
          room.close();
          return;
        }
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
