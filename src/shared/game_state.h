#ifndef GAME_STATE_H
#define GAME_STATE_H

#include <stdint.h>
#include "map.h"

/* Cadence de simulation fixe (60 Hz) */
#define TICK_RATE        60
#define FIXED_DT         (1.0f / 60.0f)

/* Dimensions et physique des joueurs */
#define MAX_PLAYERS      2
#define PLAYER_W         28.0f
#define PLAYER_H         48.0f

#define GRAVITY          1800.0f
#define MAX_FALL_SPEED   900.0f
#define MAX_RUN_SPEED    320.0f
#define GROUND_ACCEL     2400.0f
#define GROUND_FRICTION  2000.0f
#define AIR_CONTROL      0.75f
#define JUMP_IMPULSE     -1000.0f

/* Masques binaires des boutons */
#define BTN_LEFT         (1 << 0)
#define BTN_RIGHT        (1 << 1)
#define BTN_JUMP         (1 << 2)
#define BTN_USE_CARD     (1 << 3)
#define BTN_DOWN         (1 << 4)

typedef struct {
    uint8_t buttons;
} PlayerInput;

typedef struct {
    float x;
    float y;
    float vx;
    float vy;
    uint8_t on_ground;
    int8_t standing_on; /* -1 = aucun, 0 ou 1 = index du joueur sous ses pieds */
    int8_t facing;      /* -1 = gauche, 1 = droite */
} PlayerState;

typedef struct {
    uint32_t tick;
    TileMap map;
    PlayerState players[MAX_PLAYERS];
} GameState;

#endif