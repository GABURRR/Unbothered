#ifndef APP_H
#define APP_H

#include <SDL3/SDL.h>
#include "shared/game_state.h"
#include "client/network.h"

#define SCREEN_W 1280.0f
#define SCREEN_H 720.0f

#define MINIMAP_W      260.0f
#define MINIMAP_H      146.0f
#define MINIMAP_MARGIN 16.0f

/* État global de l'application (défini ici pour être partagé entre main.c et render.c) */
typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    GameState game;
    Uint64 last_ticks_ns;
    float accumulator;
    float cam_x;
    float cam_y;
    float cam_w, cam_h;                   /* étendue monde couverte par la caméra */
    int focus_player;
    /* --- Réseau (Étape 7) --- */
    int online;          /* 1 si connecté à un serveur */
    int started;         /* 1 quand le serveur a lancé la partie */
    int local_player;    /* index du joueur local (0 ou 1) */
    uint32_t client_tick;
    SentInput history[NET_HISTORY_SIZE]; /* inputs envoyés, pour la réconciliation */
    uint8_t remote_buttons;               /* derniers boutons connus de l'adversaire */
    SnapshotView snap_prev;               /* 2 derniers snapshots reçus */
    SnapshotView snap_curr;
    int snap_count;
    Uint64 snap_curr_time_ns;
    float interp_alpha;                   /* alpha d'interpolation [0..1] */
    char room_code[8];
    char want_action[16];                 /* "create" ou "join" (paramètres d'URL) */
    char want_code[8];
    /* --- Étape 8 : ciblage Frappe Météore --- */
    int meteor_targeting;                 /* mini-map agrandie ouverte */
    int targeting_player;                 /* joueur qui choisit la cible */
    int fire_player;                      /* one-shot : tick portant BTN_USE_CARD + cible (-1 = aucun) */
    uint16_t fire_tx, fire_ty;
    uint8_t prev_local_flags;             /* pour détecter l'apparition de l'avertissement brouillage */
    /* --- UI (Étape 9) --- */
    int ui_state;                         /* UI_TITLE / UI_LOBBY / UI_GAME / UI_OVER (voir ui.h) */
    char input_code[8];                   /* saisie du code de salon */
    int input_len;
    int lobby_mode;                       /* 0 = salle créée (code affiché), 1 = saisie du code */
    float mouse_x, mouse_y;
    /* Zone de rendu du jeu (pixels de la cible courante) : plein écran en
     * local, écran de la télé en ligne (rendu alors en demi-résolution). */
    float view_ox, view_oy, view_w, view_h;
    uint16_t start_countdown;             /* décompte serveur (snapshots) */
    int cassette_anim;                    /* timer d'animation d'insertion de la cassette dans la fente */
    int cassette_anim_card;
    int glitch_tick;                      /* horloge pour varier les effets aléatoires */
    uint8_t hit_flash[MAX_PLAYERS];       /* contour rouge après un coup subi */
    uint8_t prev_scores[MAX_PLAYERS];     /* états précédents pour déclencher les sons */
    uint8_t prev_ground[MAX_PLAYERS];
    uint8_t prev_stun[MAX_PLAYERS];
    uint8_t prev_card[MAX_PLAYERS];
    uint8_t prev_survolt[MAX_PLAYERS];
    uint8_t prev_bwarn[MAX_PLAYERS];
    uint8_t prev_brou[MAX_PLAYERS];
    uint8_t prev_proj_active;             /* nombre de projectiles actifs à la frame d'avant */
    uint8_t prev_zone_state[MAX_ZONES];
} AppState;

/* Connecte le client au serveur par défaut (ws://<host page>:8090 en web).
 * action = "create" ou "join", code = code de salon (vide si create).
 * Implémenté dans main.c (build web uniquement ; no-op en natif). */
void app_connect_default(AppState *st, const char *action, const char *code);

#endif
