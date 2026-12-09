#ifndef WASM_BRIDGE_H
#define WASM_BRIDGE_H

#include <stddef.h>
#include <stdint.h>
#include "game_state.h"

/*
 * Pont d'accès mémoire pour le serveur autoritaire Node.js (cible physics_wasm).
 * Toutes ces fonctions ne sont compilées que dans physics_wasm (voir CMakeLists.txt)
 * et sont appelées depuis JS via les symboles exportés (_wasm_*).
 */

/* Taille en octets de GameState (lecture directe via HEAPU8 côté JS si besoin) */
size_t wasm_gamestate_size(void);

/* Pointeur vers l'instance GameState statique interne de ce module WASM */
GameState *wasm_get_gamestate(void);

/* Pointeur vers le buffer d'entrées PlayerInput[MAX_PLAYERS] (écrit par le serveur) */
PlayerInput *wasm_get_inputs(void);

/* (Re)initialise la partie : physics_init + entrées remises à zéro */
void wasm_reset_game(void);

/* Avance la simulation d'un pas fixe (FIXED_DT) avec les entrées courantes */
void wasm_step(float dt);

/* Écrit l'entrée d'un joueur (boutons + cible mini-map pour la carte Météore) */
void wasm_set_input(int player_idx, uint8_t buttons, uint16_t target_x, uint16_t target_y);

/*
 * Snapshot binaire serveur -> client (protocole figé, little-endian), 130 octets :
 *   [0]      uint8  msg_type = SNAPSHOT_MSG_TYPE (2)
 *   [1]      uint8  phase (PHASE_LOBBY/PLAYING/GAME_OVER)
 *   [2..5]   uint32 server_tick
 *   [6..9]   uint32 ack_tick (dernier client_tick reçu de CE client)
 *   [10..]   2 joueurs x 20 octets : float x, y, vx, vy, uint8 score, card_id,
 *            status_flags, int8 facing
 *   [50..]   8 collectibles x 10 octets : float x, y, uint8 type, uint8 state
 */
#define SNAPSHOT_MSG_TYPE 2
#define SNAPSHOT_SIZE     130

/* Buffer statique interne : aucun malloc côté JS pour lire le snapshot */
uint8_t *wasm_get_snapshot_buffer(void);

/* Sérialise l'état courant dans out (>= SNAPSHOT_SIZE octets), ack_tick laissé à 0
 * (rempli par le serveur pour chaque destinataire avant envoi) */
void wasm_pack_snapshot(uint8_t *out);

#endif
