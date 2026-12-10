#ifndef UI_H
#define UI_H

#include "client/app.h"

typedef enum {
    UI_TITLE = 0, /* écran titre */
    UI_LOBBY,     /* salon : code affiché (création) ou saisie du code (rejoindre) */
    UI_GAME,      /* partie en cours */
    UI_OVER       /* fin de partie : rejouer / quitter */
} UiState;

void ui_init(AppState *st);                          /* textures + sons + état initial */
void ui_set_game_view(AppState *st);                 /* plein écran (local) ou écran TV (online) */
int  ui_handle_event(AppState *st, SDL_Event *ev);   /* 1 si l'UI a consommé l'événement */
void ui_render(AppState *st);                        /* dessine l'écran courant */
void ui_after_step(AppState *st);                    /* sons + transitions (appelé chaque frame) */

#endif
