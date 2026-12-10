#ifndef WASM_BRIDGE_H
#define WASM_BRIDGE_H

#include <stddef.h>
#include <stdint.h>
#include "game_state.h"

/**
 * @file wasm_bridge.h
 * @brief Pont entre le serveur Node.js et la simulation compilée en WebAssembly.
 *
 * Ces fonctions ne sont compilées que dans la cible physics_wasm (voir
 * CMakeLists.txt), qui ne lie pas SDL. Le serveur Node.js les appelle par leur
 * nom exporté, préfixé d'un underscore (par exemple `_wasm_step`).
 *
 * Chaque instance du module possède son propre GameState : une salle de jeu
 * correspond à une instance.
 *
 * Ce même fichier sert aussi de référence pour la mise en page de l'instantané
 * (snapshot) envoyé par le serveur aux clients, que le client décode dans
 * network.c.
 */

/**
 * @brief Taille de la structure GameState.
 * @return Taille en octets.
 */
size_t wasm_gamestate_size(void);

/**
 * @brief Donne accès à l'état de la partie de ce module.
 *
 * Le pointeur désigne la mémoire du module WebAssembly : côté JavaScript, il
 * faut le convertir en index dans HEAPU8.
 *
 * @return Pointeur vers le GameState interne du module.
 */
GameState *wasm_get_gamestate(void);

/**
 * @brief Donne accès au tableau des entrées des joueurs.
 *
 * Il contient MAX_PLAYERS éléments, tous initialisés à zéro.
 *
 * @return Pointeur vers le tableau PlayerInput interne du module.
 */
PlayerInput *wasm_get_inputs(void);

/**
 * @brief Remet la partie à son état initial.
 *
 * Réinitialise la partie avec physics_init() et remet les entrées des deux
 * joueurs à zéro.
 */
void wasm_reset_game(void);

/**
 * @brief Avance la simulation d'un pas avec les entrées courantes.
 *
 * Appelle physics_step() avec les entrées définies par wasm_set_input().
 * N'a aucun effet si la partie n'est pas en cours.
 *
 * @param dt Durée du pas, en secondes (FIXED_DT, soit 1/60).
 */
void wasm_step(float dt);

/**
 * @brief Définit l'entrée d'un joueur pour les prochains pas.
 *
 * L'entrée reste valable jusqu'à son remplacement.
 *
 * @param player_idx Index du joueur (0 ou 1) ; toute autre valeur est ignorée.
 * @param buttons Boutons pressés, combinaison de BTN_*.
 * @param target_x Abscisse visée dans le monde, pour la carte Météore.
 * @param target_y Ordonnée visée dans le monde ; (0, 0) signifie « aucune cible ».
 */
void wasm_set_input(int player_idx, uint8_t buttons, uint16_t target_x, uint16_t target_y);

/** @brief Type de message d'un instantané, placé au premier octet. */
#define SNAPSHOT_MSG_TYPE 2

/* Offsets des champs de l'instantané, en octets. La mise en page complète est
   décrite avec wasm_pack_snapshot(). */
#define SNAP_OFF_RNG          130 /**< État du générateur aléatoire (uint32). */
#define SNAP_OFF_SPAWN_TIMER  134 /**< Pas restants avant la prochaine apparition (uint16). */
#define SNAP_OFF_WINNER       136 /**< Index du gagnant (int8). */
#define SNAP_OFF_PLAYERS_EXT  137 /**< on_ground et standing_on des deux joueurs (4 octets). */
#define SNAP_OFF_INPUTS       141 /**< Derniers boutons reçus de chaque joueur (2 octets). */
#define SNAP_OFF_COLLECT_EXT  143 /**< Compléments des collectibles (8 x 11 octets). */
#define SNAP_OFF_P_TIMERS     231 /**< Durées restantes des effets des joueurs (2 x 10 octets). */
#define SNAP_OFF_PROJECTILES  251 /**< Projectiles (4 x 15 octets). */
#define SNAP_OFF_ZONES        311 /**< Zones d'impact (4 x 12 octets). */
#define SNAP_OFF_COUNTDOWN    359 /**< Décompte avant le début, en pas (uint16, rempli par le serveur). */
#define SNAPSHOT_SIZE         361 /**< Taille totale de l'instantané, en octets. */

/**
 * @brief Donne accès à la zone mémoire où écrire un instantané.
 *
 * Le serveur y écrit l'instantané avec wasm_pack_snapshot(), puis en recopie
 * SNAPSHOT_SIZE octets pour chaque destinataire.
 *
 * @return Pointeur vers une zone de SNAPSHOT_SIZE octets, interne au module.
 */
uint8_t *wasm_get_snapshot_buffer(void);

/**
 * @brief Écrit l'instantané du jeu dans un tampon.
 *
 * Les nombres sont écrits en little-endian, sans remplissage : le client relit
 * les champs octet par octet. Les champs ack_tick et start_countdown sont mis à
 * zéro ; le serveur les remplit lui-même pour chaque destinataire.
 *
 * Mise en page, en octets :
 * @verbatim
 *   [0]        uint8   type de message (SNAPSHOT_MSG_TYPE)
 *   [1]        uint8   phase de la partie (GamePhase)
 *   [2..5]     uint32  numéro de pas du serveur
 *   [6..9]     uint32  acquittement : dernier numéro reçu de CE client
 *   [10..29]   joueur 0 : x, y, vx, vy (float), score, card_id, status_flags,
 *                       facing (20 octets)
 *   [30..49]   joueur 1 : idem
 *   [50..129]  8 collectibles : x, y (float), type, state (10 octets chacun)
 *   [130..133] état du générateur aléatoire
 *   [134..135] pas restants avant la prochaine apparition
 *   [136]      index du gagnant
 *   [137..140] on_ground, standing_on du joueur 0 puis du joueur 1
 *   [141..142] derniers boutons reçus des joueurs 0 et 1
 *   [143..230] 8 collectibles : vx, vy (float), pickup_timer, spawn_index
 *                       (11 octets chacun)
 *   [231..250] joueurs 0 et 1 : t_survoltage, t_brouillage,
 *                       t_brouillage_warn, t_stun, kb_cd (10 octets chacun)
 *   [251..310] 4 projectiles : x, y, vx (float), active, bounces, owner
 *                       (15 octets chacun)
 *   [311..358] 4 zones : x, y (float), timer, state, owner (12 octets chacun)
 *   [359..360] décompte avant le début (0 une fois la partie lancée)
 * @endverbatim
 *
 * @param out Tampon recevant l'instantané ; doit faire au moins SNAPSHOT_SIZE octets.
 */
void wasm_pack_snapshot(uint8_t *out);

#endif
