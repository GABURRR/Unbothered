#ifndef PHYSICS_H
#define PHYSICS_H

#include "game_state.h"

/**
 * @file physics.h
 * @brief Simulation du jeu : déplacement, collisions, gemmes et compétences.
 *
 * Ce module ne dépend pas de SDL. Il est compilé deux fois : dans le client
 * (mode local et prédiction) et dans physics_wasm (serveur autoritaire).
 * La simulation est déterministe : même état et mêmes entrées donnent le même
 * résultat sur le client et sur le serveur.
 */

/**
 * @brief Remet l'état à celui du début d'une partie.
 *
 * Réinitialise complètement l'état (carte, deux joueurs au sol, trois gemmes)
 * et place la partie en PHASE_PLAYING.
 *
 * @param state État à réinitialiser ; son contenu précédent est ignoré.
 */
void physics_init(GameState *state);

/**
 * @brief Avance la simulation d'un pas de temps.
 *
 * Applique les entrées des joueurs, résout les collisions avec la carte et
 * entre joueurs, fait apparaître les collectibles, puis met à jour les
 * compétences (projectiles, zones d'impact, effets temporaires).
 * Ne fait rien si la partie n'est pas en PHASE_PLAYING.
 *
 * Les durées sont comptées en pas : appeler cette fonction avec FIXED_DT
 * (1/60 s) à chaque pas.
 *
 * @param state État du jeu, modifié sur place.
 * @param inputs Entrée de chaque joueur (boutons et cible de la Météore).
 * @param dt Durée du pas, en secondes (FIXED_DT en pratique).
 */
void physics_step(GameState *state, const PlayerInput inputs[MAX_PLAYERS], float dt);

/**
 * @brief Fait perdre des gemmes à un joueur en les éjectant.
 *
 * Chaque gemme perdue est renvoyée en vol au-dessus du joueur, avec gravité et
 * rebonds, et ne peut être ramassée avant GEM_PICKUP_COOLDOWN pas. La fonction
 * s'arrête quand le joueur n'a plus de gemme ou qu'aucun emplacement de
 * collectible n'est libre.
 *
 * @param state État du jeu.
 * @param player_idx Index du joueur (0 ou 1) ; toute autre valeur est ignorée.
 * @param count Nombre maximal de gemmes à éjecter.
 */
void physics_eject_gems(GameState *state, int player_idx, int count);

#endif
