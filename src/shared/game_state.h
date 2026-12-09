#ifndef GAME_STATE_H
#define GAME_STATE_H

#include <stdint.h>
#include "map.h"

/* Cadence de simulation fixe (60 Hz) */
#define TICK_RATE              60
#define FIXED_DT               (1.0f / 60.0f)

/* Règles de partie et collectibles */
#define TARGET_SCORE           10
#define MAX_COLLECTIBLES       8
#define MAX_AUTO_SPAWN_ACTIVE  5
#define SPAWN_INTERVAL_TICKS   300   /* 5,0 secondes à 60 Hz */
#define COLLECTIBLE_SIZE       20.0f
#define GEM_PICKUP_COOLDOWN    36    /* 0,6 seconde avant ramassage après éjection */
#define GEM_BOUNCE             0.65f

/* Dimensions et physique des joueurs */
#define MAX_PLAYERS            2
#define PLAYER_W               28.0f
#define PLAYER_H               48.0f

#define GRAVITY                1800.0f
#define MAX_FALL_SPEED         900.0f
#define MAX_RUN_SPEED          320.0f
#define GROUND_ACCEL           2400.0f
#define GROUND_FRICTION        2000.0f
#define AIR_CONTROL            0.75f
#define JUMP_IMPULSE           -1000.0f

/* Masques binaires des boutons */
#define BTN_LEFT               (1 << 0)
#define BTN_RIGHT              (1 << 1)
#define BTN_JUMP               (1 << 2)
#define BTN_USE_CARD           (1 << 3)
#define BTN_DOWN               (1 << 4)

typedef enum {
    PHASE_LOBBY     = 0,
    PHASE_PLAYING   = 1,
    PHASE_GAME_OVER = 2
} GamePhase;

typedef enum {
    COLLECTIBLE_NONE = 0,
    COLLECTIBLE_GEM  = 1,
    COLLECTIBLE_CARD = 2 /* Utilisé à l'étape 8 */
} CollectibleType;

typedef enum {
    COLLECTIBLE_INACTIVE = 0,
    COLLECTIBLE_STATIC   = 1,
    COLLECTIBLE_BOUNCING = 2
} CollectibleState;

typedef struct {
    uint8_t buttons;
    uint16_t target_x; /* coordonnées monde visées sur la mini-map (carte Météore, Étape 8) */
    uint16_t target_y;
} PlayerInput;

typedef struct {
    float x;
    float y;
    float vx;
    float vy;
    uint8_t score;
    uint8_t card_id;      /* 0 = aucune carte en main (Étape 8) */
    uint8_t status_flags; /* bits d'état temporaires : survoltage/brouillage/étourdi (Étape 8) */
    uint8_t on_ground;
    int8_t standing_on; /* -1 = aucun, 0 ou 1 = index du joueur sous ses pieds */
    int8_t facing;      /* -1 = gauche, 1 = droite */
} PlayerState;

typedef struct {
    float x;
    float y;
    float vx;
    float vy;
    uint8_t type;
    uint8_t state;
    uint16_t pickup_timer;
    int8_t spawn_index; /* -1 si éjectée par un joueur, sinon index dans SPAWN_COORDS */
} Collectible;

typedef struct {
    uint32_t tick;
    uint32_t rng_state;
    uint8_t phase;
    int8_t winner; /* -1 = aucun, 0 ou 1 = gagnant */
    uint16_t spawn_timer;
    TileMap map;
    PlayerState players[MAX_PLAYERS];
    Collectible collectibles[MAX_COLLECTIBLES];
} GameState;

#endif