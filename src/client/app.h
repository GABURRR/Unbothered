#ifndef APP_H
#define APP_H

#include <SDL3/SDL.h>
#include "shared/game_state.h"
#include "client/network.h"

/**
 * @file app.h
 * @brief État global de l'application cliente.
 *
 * Une seule structure AppState regroupe tout ce que les modules du client
 * (main.c, ui.c, render.c) doivent se transmettre : état du jeu, caméra,
 * connexion réseau et éléments d'interface.
 */

#define SCREEN_W 1280.0f /**< Largeur de l'écran du jeu, en pixels. */
#define SCREEN_H 720.0f  /**< Hauteur de l'écran du jeu, en pixels. */

#define MINIMAP_W      260.0f /**< Largeur de la mini-map, en pixels. */
#define MINIMAP_H      146.0f /**< Hauteur de la mini-map, en pixels. */
#define MINIMAP_MARGIN 16.0f  /**< Distance entre la mini-map et le bord de la vue. */

/**
 * @brief État complet de l'application cliente.
 *
 * La structure est allouée et initialisée à zéro au démarrage ; seuls les
 * champs qui ne peuvent pas valoir 0 sont précisés à la création.
 */
typedef struct {
    SDL_Window *window;     /**< Fenêtre du jeu. */
    SDL_Renderer *renderer; /**< Moteur de rendu de SDL. */
    GameState game;         /**< État du jeu affiché : simulation locale, ou état serveur rejoué par la prédiction. */
    Uint64 last_ticks_ns;   /**< Date de la frame précédente, en nanosecondes. */
    float accumulator;      /**< Temps restant à simuler, en secondes (pas fixe). */
    float cam_x;            /**< Abscisse monde du bord gauche de la vue. */
    float cam_y;            /**< Ordonnée monde du bord haut de la vue. */
    float cam_w;            /**< Largeur monde couverte par la caméra, en pixels. */
    float cam_h;            /**< Hauteur monde couverte par la caméra, en pixels. */
    int focus_player;       /**< Index du joueur suivi par la caméra. */
    /* --- Réseau --- */
    int online;             /**< 1 une fois que le serveur a confirmé un salon (créé ou rejoint). */
    int started;            /**< 1 quand le serveur a lancé la partie. */
    int local_player;       /**< Index du joueur commandé sur cette machine (0 ou 1). */
    uint32_t client_tick;   /**< Numéro du prochain pas de simulation local. */
    SentInput history[NET_HISTORY_SIZE]; /**< Dernières entrées envoyées, pour rejouer les pas non confirmés. */
    uint8_t remote_buttons;              /**< Derniers boutons connus de l'adversaire. */
    SnapshotView snap_prev;  /**< Instantané précédent, pour l'affichage interpolé. */
    SnapshotView snap_curr;  /**< Dernier instantané reçu. */
    int snap_count;          /**< Nombre d'instantanés reçus depuis le début de la partie. */
    Uint64 snap_curr_time_ns; /**< Date de réception du dernier instantané, en nanosecondes. */
    float interp_alpha;       /**< Position entre les deux derniers instantanés, de 0 à 1. */
    char room_code[8];        /**< Code du salon, terminé par un zéro ; vide hors salon. */
    char want_action[16];     /**< Action demandée à la connexion par la page : "create" ou "join". */
    char want_code[8];        /**< Code de salon attendu à la connexion par la page. */
    char ws_url[192];         /**< Adresse du serveur de jeu retenue, terminée par un zéro ; vide tant qu'aucune connexion n'a été demandée. */
    int ws_url_is_page;       /**< 1 tant que ws_url est l'adresse de la page ouverte (non encore vérifiée). */
    int net_wanted;           /**< 1 si le joueur veut être connecté ; évite toute reconnexion après un retour volontaire au menu. */
    int conn_failed;          /**< 1 si le serveur n'a pas pu être joint ; remis à 0 à la nouvelle tentative. */
    char notice[96];          /**< Message affiché sur l'écran titre (départ de l'adversaire, connexion impossible...) ; vide si aucun. */
    /* --- Carte Frappe Météore --- */
    int meteor_targeting;    /**< 1 si la mini-map agrandie de ciblage est ouverte. */
    int targeting_player;    /**< Index du joueur qui choisit sa cible. */
    int fire_player;         /**< Joueur dont la carte sera utilisée au prochain pas, -1 si aucun. */
    uint16_t fire_tx;        /**< Abscisse de la cible choisie. */
    uint16_t fire_ty;        /**< Ordonnée de la cible choisie. */
    uint8_t prev_local_flags; /**< Effets du joueur local à la frame précédente. */
    /* --- Interface --- */
    int ui_state;            /**< Écran affiché (valeurs de UiState, voir ui.h). */
    char input_code[8];      /**< Code de salon en cours de saisie, terminé par un zéro. */
    int input_len;           /**< Nombre de caractères déjà saisis. */
    int lobby_mode;          /**< 0 : salon créé, son code est affiché ; 1 : saisie d'un code. */
    float mouse_x;           /**< Abscisse du pointeur, en pixels de l'écran. */
    float mouse_y;           /**< Ordonnée du pointeur, en pixels de l'écran. */
    /**
     * Zone où le jeu est dessiné, en pixels de la cible de rendu courante.
     * Plein écran en mode local ; écran de la télé en mode en ligne, où le jeu
     * est alors rendu en demi-résolution.
     */
    float view_ox;
    float view_oy;
    float view_w;
    float view_h;
    uint16_t start_countdown;  /**< Pas restants avant le début de la partie, fixé par le serveur ; 0 une fois lancée. */
    int cassette_anim;         /**< Frames restantes de l'animation d'insertion d'une cassette, 0 si aucune. */
    int cassette_anim_card;    /**< Carte de la cassette en cours d'insertion. */
    uint8_t hit_flash[MAX_PLAYERS];       /**< Frames restantes du contour rouge signalant un coup reçu. */
    uint8_t prev_scores[MAX_PLAYERS];     /**< Scores à la frame précédente, pour déclencher les sons. */
    uint8_t prev_ground[MAX_PLAYERS];     /**< Appuis au sol à la frame précédente, pour le son de saut. */
    uint8_t prev_stun[MAX_PLAYERS];       /**< Joueurs étourdis à la frame précédente. */
    uint8_t prev_card[MAX_PLAYERS];       /**< Cartes en main à la frame précédente. */
    uint8_t prev_survolt[MAX_PLAYERS];    /**< Joueurs sous survoltage à la frame précédente. */
    uint8_t prev_bwarn[MAX_PLAYERS];      /**< Joueurs en avertissement de brouillage à la frame précédente. */
    uint8_t prev_brou[MAX_PLAYERS];       /**< Joueurs aux commandes inversées à la frame précédente. */
    uint8_t prev_proj_active;             /**< Nombre de projectiles à la frame précédente. */
    uint8_t prev_zone_state[MAX_ZONES];   /**< État des zones à la frame précédente. */
} AppState;

/**
 * @brief Demande la connexion au serveur de jeu et mémorise l'action souhaitée.
 *
 * L'adresse utilisée est, par défaut, celle de la page ouverte : une page servie
 * en HTTPS donne une connexion chiffrée (wss://), les autres une connexion
 * simple (ws://). Cela suffit si la page est servie par le serveur de jeu
 * lui-même, y compris à travers un tunnel. Si la page est servie par un autre
 * programme sur un autre port, une seconde tentative a lieu vers le port 8090
 * de la même machine (voir main.c).
 *
 * En build natif, aucune connexion n'est tentée.
 *
 * @param st État de l'application.
 * @param action "create" pour créer un salon, "join" pour en rejoindre un.
 * @param code Code du salon à rejoindre ; ignoré pour "create".
 */
void app_connect_default(AppState *st, const char *action, const char *code);

/**
 * @brief Ferme la connexion au serveur et ramène le jeu hors ligne.
 *
 * Contrairement à une coupure subie, cette fermeture est volontaire : elle ne
 * déclenche aucune reconnexion.
 *
 * @param st État de l'application.
 */
void app_disconnect(AppState *st);

#endif
