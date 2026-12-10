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
 * Snapshot binaire serveur -> client (little-endian), 231 octets :
 *   [0]      uint8  msg_type = SNAPSHOT_MSG_TYPE (2)
 *   [1]      uint8  phase (PHASE_LOBBY/PLAYING/GAME_OVER)
 *   [2..5]   uint32 server_tick
 *   [6..9]   uint32 ack_tick (dernier client_tick reçu de CE client)
 *   [10..29] joueur 0 : float x, y, vx, vy, uint8 score, card_id,
 *            status_flags, int8 facing                      (20 octets)
 *   [30..49] joueur 1 : idem                                (20 octets)
 *   [50..129] 8 collectibles : float x, y, uint8 type, uint8 state (10 octets chacun)
 *   --- extension Étape 7 (réconciliation exacte côté client) ---
 *   [130..133] uint32 rng_state
 *   [134..135] uint16 spawn_timer
 *   [136]      int8  winner
 *   [137..140] uint8 p0.on_ground, int8 p0.standing_on,
 *              uint8 p1.on_ground, int8 p1.standing_on
 *   [141..142] uint8 derniers boutons reçus des joueurs 0 et 1
 *   [143..230] 8 collectibles x 11 octets : float vx, float vy,
 *              uint16 pickup_timer, int8 spawn_index
 *   --- extension Étape 8 (cartes, projectiles, zones, avertissement brouillage) ---
 *   [231..250] 2 joueurs x 5 x uint16 : t_survoltage, t_brouillage,
 *              t_brouillage_warn, t_stun, kb_cd
 *   [251..310] 4 projectiles x 15 octets : float x, y, vx, u8 active, u8 bounces,
 *              i8 owner
 *   [311..358] 4 zones x 12 octets : float x, y, uint16 timer, u8 state, i8 owner
 *   [359..360] uint16 start_countdown (décompte serveur avant le début, rempli
 *              par le serveur comme ack_tick ; 0 = la partie tourne)
 */
#define SNAPSHOT_MSG_TYPE 2
#define SNAP_OFF_RNG          130
#define SNAP_OFF_SPAWN_TIMER  134
#define SNAP_OFF_WINNER       136
#define SNAP_OFF_PLAYERS_EXT  137 /* 4 octets */
#define SNAP_OFF_INPUTS       141 /* 2 octets */
#define SNAP_OFF_COLLECT_EXT  143 /* 8 x 11 octets */
#define SNAP_OFF_P_TIMERS     231 /* 2 x 5 x u16 = 20 octets */
#define SNAP_OFF_PROJECTILES  251 /* 4 x 15 octets */
#define SNAP_OFF_ZONES        311 /* 4 x 12 octets */
#define SNAP_OFF_COUNTDOWN    359 /* u16, rempli par le serveur */
#define SNAPSHOT_SIZE         361

/* Buffer statique interne : aucun malloc côté JS pour lire le snapshot */
uint8_t *wasm_get_snapshot_buffer(void);

/* Sérialise l'état courant dans out (>= SNAPSHOT_SIZE octets), ack_tick laissé à 0
 * (rempli par le serveur pour chaque destinataire avant envoi) */
void wasm_pack_snapshot(uint8_t *out);

#endif
