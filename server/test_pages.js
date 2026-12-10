'use strict';
/* Vérifie le service de pages du serveur de jeu (lancé au préalable sur 8090). */
const BASE = process.env.BASE || 'http://127.0.0.1:8090';
const failures = [];
const check = (ok, label) => { console.log(`  ${ok ? 'PASS' : 'FAIL'}  ${label}`); if (!ok) failures.push(label); };

(async () => {
  const page = await fetch(BASE + '/');
  check(page.status === 200, `la racine donne la page du jeu (${page.status})`);
  check(/<canvas id="canvas"/.test(await page.text()), 'la page contient le canvas du jeu');

  const game = await fetch(BASE + '/game_client.html');
  check(game.status === 200 && /text\/html/.test(game.headers.get('content-type')), `game_client.html est du HTML (${game.headers.get('content-type')})`);

  const js = await fetch(BASE + '/game_client.js');
  check(js.status === 200 && /javascript/.test(js.headers.get('content-type')), `game_client.js est du JavaScript (${js.headers.get('content-type')})`);

  const wasm = await fetch(BASE + '/game_client.wasm');
  const buf = Buffer.from(await wasm.arrayBuffer());
  check(wasm.status === 200 && wasm.headers.get('content-type') === 'application/wasm', `game_client.wasm a le type application/wasm (${wasm.headers.get('content-type')})`);
  check(buf.length > 1000000 && buf[0] === 0 && buf[1] === 0x61, `game_client.wasm est complet (${buf.length} octets, en-tête wasm)`);

  const data = await fetch(BASE + '/game_client.data');
  check(data.status === 200 && (await data.arrayBuffer()).byteLength > 100000, `game_client.data est servi (${data.headers.get('content-length')} octets)`);

  const missing = await fetch(BASE + '/inexistant.html');
  check(missing.status === 404, `un fichier absent donne 404 (${missing.status})`);

  const outside = await fetch(BASE + '/..%2f..%2f..%2fCMakeLists.txt');
  check(outside.status === 403 || outside.status === 404, `un chemin sortant du dossier est refusé (${outside.status})`);

  const head = await fetch(BASE + '/game_client.js', { method: 'HEAD' });
  check(head.status === 200 && (await head.arrayBuffer()).byteLength === 0, 'HEAD répond sans corps');

  if (failures.length) { console.error(`ECHEC (${failures.length}) : ${failures.join(' | ')}`); process.exit(1); }
  console.log('SUCCES - pages servies correctement');
})().catch((e) => { console.error('ERREUR', e.message); process.exit(2); });
