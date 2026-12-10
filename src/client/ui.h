#ifndef UI_H
#define UI_H

#include "client/app.h"

/**
 * @file ui.h
 * @brief Interface du jeu : menus, cadre « télé cathodique » et sons d'ambiance.
 *
 * L'interface passe par quatre écrans, dans cet ordre : titre, salon, partie,
 * fin de partie. Dans les menus et en mode en ligne, tout est dessiné dans
 * l'écran d'une télé cathodique ; en mode local, le jeu occupe tout l'écran.
 */

/** @brief Écran affiché par l'interface. */
typedef enum {
    UI_TITLE = 0, /**< Écran titre. */
    UI_LOBBY,     /**< Salon : code affiché après création, ou saisie d'un code pour rejoindre. */
    UI_GAME,      /**< Partie en cours. */
    UI_OVER       /**< Fin de partie : rejouer ou quitter. */
} UiState;

/**
 * @brief Prépare l'interface.
 *
 * Charge les textures et les sons, démarre la saisie de texte et place
 * l'interface sur l'écran titre. À appeler une seule fois, après la création
 * du moteur de rendu.
 *
 * @param st État de l'application.
 */
void ui_init(AppState *st);

/**
 * @brief Fixe la zone où le jeu est dessiné et l'étendue couverte par la caméra.
 *
 * La zone est l'écran de la télé dans les menus et en mode en ligne, l'écran
 * entier en mode local. À rappeler à chaque changement d'écran (champ
 * ui_state) ou de mode (champ online).
 *
 * @param st État de l'application.
 */
void ui_set_game_view(AppState *st);

/**
 * @brief Traite un événement de l'interface.
 *
 * Gère les clics sur les boutons et les cassettes, la saisie du code de salon
 * et le retour au titre. Au premier appel, le son est mis en route.
 *
 * @param st État de l'application.
 * @param ev Événement SDL reçu.
 * @return 1 si l'événement concerne l'interface et ne doit pas être traité ailleurs, 0 sinon.
 */
int ui_handle_event(AppState *st, SDL_Event *ev);

/**
 * @brief Dessine l'écran correspondant à l'état courant, curseur compris.
 *
 * À appeler une fois par frame, après avoir effacé le moteur de rendu.
 *
 * @param st État de l'application.
 */
void ui_render(AppState *st);

/**
 * @brief Met à jour les sons et les changements d'écran liés à la partie.
 *
 * À appeler une fois par frame, après la simulation : joue les sons des
 * événements survenus depuis la frame précédente (gemme gagnée ou perdue, saut,
 * coup reçu, compétence utilisée) et passe à l'écran de fin quand un joueur
 * gagne.
 *
 * @param st État de l'application.
 */
void ui_after_step(AppState *st);

#endif
