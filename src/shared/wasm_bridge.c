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
}
