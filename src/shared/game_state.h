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
    COLLECTIBLE_CARD = 2
} CollectibleType;

/* --- Cartes de compétences (Étape 8) --- */
#define CARD_NONE        0
#define CARD_SURVOLTAGE  1  /* soi-même : vitesse +45 % 3,0 s, percuter l'autre éjecte 1 gemme */
#define CARD_BROUILLAGE  2  /* adversaire : inverse GAUCHE/DROITE 3,5 s */
#define CARD_ONDE_CHOC   3  /* projectile horizontal 650 px/s, 1 rebond, étourdit 0,4 s, éjecte 1 gemme */
#define CARD_METEORE     4  /* ciblage mini-map : alerte 1,0 s puis explosion rayon 96 px, éjecte 2 gemmes */
#define CARD_COUNT       4

#define CARD_SPAWN_CHANCE 3 /* 30 % de cartes sur 10 tirages (70 % gemmes) */

/* Bits de status_flags */
#define STATUS_SURVOLTAGE      (1 << 0)
#define STATUS_BROUILLAGE      (1 << 1)
#define STATUS_STUN            (1 << 2)
#define STATUS_BROUILLAGE_WARN (1 << 3) /* avertissement : inversion dans 0,5 s */

#define SURVOLTAGE_MULT      1.45f
#define SURVOLTAGE_TICKS     180  /* 3,0 s à 60 Hz */
#define BROUILLAGE_TICKS     210  /* 3,5 s d'inversion effective */
#define BROUILLAGE_WARN_TICKS 120 /* 2,0 s d'avertissement (glitch croissant) avant inversion */
#define STUN_TICKS           24   /* 0,4 s */
#define KNOCKBACK_SPEED    550.0f
#define KNOCKBACK_COOLDOWN 30   /* 0,5 s entre 2 coups de survoltage */

#define PROJECTILE_SPEED   650.0f
#define PROJECTILE_W       18.0f
#define PROJECTILE_H       10.0f
#define PROJECTILE_LIFE    300  /* 5,0 s */
#define MAX_PROJECTILES    4

#define METEOR_ALERT_TICKS   60  /* 1,0 s d'alerte au sol */
#define METEOR_EXPLODE_TICKS 12  /* 0,2 s d'explosion visible */
#define METEOR_RADIUS        96.0f
#define MAX_ZONES            4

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
    uint8_t card_id;      /* CARD_NONE = aucune carte en main */
    uint8_t status_flags; /* STATUS_SURVOLTAGE / BROUILLAGE / STUN */
    uint8_t on_ground;
    uint16_t t_survoltage; /* ticks restants de chaque effet */
    uint16_t t_brouillage;
    uint16_t t_brouillage_warn; /* avertissement en cours avant inversion */
    uint16_t t_stun;
    uint16_t kb_cd;        /* cooldown anti double coup de survoltage */
    int8_t standing_on; /* -1 = aucun, 0 ou 1 = index du joueur sous ses pieds */
    int8_t facing;      /* -1 = gauche, 1 = droite */
} PlayerState;

/* Projectile horizontal (Onde de choc) */
typedef struct {
    float x;
    float y;
    float vx;
    uint16_t life;
    uint8_t active;
    uint8_t bounces; /* 0 = aucun, 1 = a rebondi, >1 = despawn */
    int8_t owner;    /* index du joueur tireur */
} Projectile;

/* Zone différée au sol (Frappe Météore) : 1 = alerte, 2 = explosion */
typedef struct {
    float x;
    float y;
    uint16_t timer;
    uint8_t state;
    int8_t owner;
} Zone;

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
    Projectile projectiles[MAX_PROJECTILES]; /* Étape 8 : Onde de choc */
    Zone zones[MAX_ZONES];                   /* Étape 8 : Frappe Météore */
} GameState;

#endif