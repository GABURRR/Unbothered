/**
 * @file wasm_bridge.c
 * @brief Fonctions exportées vers le serveur Node.js et sérialisation des instantanés.
 *
 * Chaque fonction exportée écrit les nombres octet par octet, dans l'ordre
 * little-endian, afin que le serveur puisse recopier l'instantané tel quel.
 */
#include "wasm_bridge.h"
#include "physics.h"
#include <string.h>

/* Instance unique par module WASM : une salle = un module = un GameState isolé */
static GameState g_state;
static PlayerInput g_inputs[MAX_PLAYERS];
static uint8_t g_snapshot[SNAPSHOT_SIZE];

size_t wasm_gamestate_size(void) {
    return sizeof(GameState);
}

GameState *wasm_get_gamestate(void) {
    return &g_state;
}

PlayerInput *wasm_get_inputs(void) {
    return g_inputs;
}

void wasm_reset_game(void) {
    memset(g_inputs, 0, sizeof(g_inputs));
    physics_init(&g_state);
}

void wasm_step(float dt) {
    physics_step(&g_state, g_inputs, dt);
}

void wasm_set_input(int player_idx, uint8_t buttons, uint16_t target_x, uint16_t target_y) {
    if (player_idx < 0 || player_idx >= MAX_PLAYERS) {
        return;
    }
    g_inputs[player_idx].buttons = buttons;
    g_inputs[player_idx].target_x = target_x;
    g_inputs[player_idx].target_y = target_y;
}

uint8_t *wasm_get_snapshot_buffer(void) {
    return g_snapshot;
}

/* Écritures little-endian explicites : le WASM est LE, et cela évite tout
 * problème d'alignement en castant des structs C sur le buffer. */
static void put_u8(uint8_t *out, size_t off, uint8_t v) {
    out[off] = v;
}

static void put_u16(uint8_t *out, size_t off, uint16_t v) {
    out[off] = (uint8_t)(v & 0xFFu);
    out[off + 1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_u32(uint8_t *out, size_t off, uint32_t v) {
    out[off] = (uint8_t)(v & 0xFFu);
    out[off + 1] = (uint8_t)((v >> 8) & 0xFFu);
    out[off + 2] = (uint8_t)((v >> 16) & 0xFFu);
    out[off + 3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void put_f32(uint8_t *out, size_t off, float v) {
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    put_u32(out, off, bits);
}

void wasm_pack_snapshot(uint8_t *out) {
    put_u8(out, 0, SNAPSHOT_MSG_TYPE);
    put_u8(out, 1, g_state.phase);
    put_u32(out, 2, g_state.tick);
    put_u32(out, 6, 0); /* ack_tick : rempli par le serveur par destinataire */

    size_t off = 10;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const PlayerState *p = &g_state.players[i];
        put_f32(out, off + 0, p->x);
        put_f32(out, off + 4, p->y);
        put_f32(out, off + 8, p->vx);
        put_f32(out, off + 12, p->vy);
        put_u8(out, off + 16, p->score);
        put_u8(out, off + 17, p->card_id);
        put_u8(out, off + 18, p->status_flags);
        put_u8(out, off + 19, (uint8_t)p->facing);
        off += 20;
    }

    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        const Collectible *c = &g_state.collectibles[i];
        put_f32(out, off + 0, c->x);
        put_f32(out, off + 4, c->y);
        put_u8(out, off + 8, c->type);
        put_u8(out, off + 9, c->state);
        off += 10;
    }

    /* --- Extension Étape 7 : état complet rejouable pour la réconciliation --- */
    put_u32(out, SNAP_OFF_RNG, g_state.rng_state);
    put_u16(out, SNAP_OFF_SPAWN_TIMER, g_state.spawn_timer);
    put_u8(out, SNAP_OFF_WINNER, (uint8_t)g_state.winner);

    size_t ext = SNAP_OFF_PLAYERS_EXT;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        put_u8(out, ext++, g_state.players[i].on_ground);
        put_u8(out, ext++, (uint8_t)g_state.players[i].standing_on);
    }

    for (int i = 0; i < MAX_PLAYERS; i++) {
        put_u8(out, SNAP_OFF_INPUTS + i, g_inputs[i].buttons);
    }

    ext = SNAP_OFF_COLLECT_EXT;
    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        const Collectible *c = &g_state.collectibles[i];
        put_f32(out, ext + 0, c->vx);
        put_f32(out, ext + 4, c->vy);
        put_u16(out, ext + 8, c->pickup_timer);
        put_u8(out, ext + 10, (uint8_t)c->spawn_index);
        ext += 11;
    }

    /* --- Extension Étape 8 : timers d'effets, projectiles, zones --- */
    ext = SNAP_OFF_P_TIMERS;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        put_u16(out, ext + 0, g_state.players[i].t_survoltage);
        put_u16(out, ext + 2, g_state.players[i].t_brouillage);
        put_u16(out, ext + 4, g_state.players[i].t_brouillage_warn);
        put_u16(out, ext + 6, g_state.players[i].t_stun);
        put_u16(out, ext + 8, g_state.players[i].kb_cd);
        ext += 10;
    }

    ext = SNAP_OFF_PROJECTILES;
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        const Projectile *pr = &g_state.projectiles[i];
        put_f32(out, ext + 0, pr->x);
        put_f32(out, ext + 4, pr->y);
        put_f32(out, ext + 8, pr->vx);
        put_u8(out, ext + 12, pr->active);
        put_u8(out, ext + 13, pr->bounces);
        put_u8(out, ext + 14, (uint8_t)pr->owner);
        ext += 15;
    }

    ext = SNAP_OFF_ZONES;
    for (int i = 0; i < MAX_ZONES; i++) {
        const Zone *z = &g_state.zones[i];
        put_f32(out, ext + 0, z->x);
        put_f32(out, ext + 4, z->y);
        put_u16(out, ext + 8, z->timer);
        put_u8(out, ext + 10, z->state);
        put_u8(out, ext + 11, (uint8_t)z->owner);
        ext += 12;
    }

    put_u16(out, SNAP_OFF_COUNTDOWN, 0); /* écrasé par le serveur (décompte) */
}
