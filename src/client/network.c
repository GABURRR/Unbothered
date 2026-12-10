/**
 * @file network.c
 * @brief Connexion WebSocket du client et décodage des instantanés (voir network.h).
 */
#include "network.h"

#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/websocket.h>
#endif

/*
 * network.c — client WebSocket du jeu.
 *
 * - Build Emscripten : vraie connexion via emscripten/websocket.h
 *   (protocole "binary" pour recevoir les snapshots en binaire).
 * - Build natif : stub propre, net_available() == false, le jeu reste
 *   jouable en local 2 joueurs sans aucune dépendance Emscripten.
 */

static NetHandlers g_handlers;
static int g_socket = -1;
static bool g_connected = false;

#ifdef __EMSCRIPTEN__

static bool ws_on_open(int event_type, const EmscriptenWebSocketOpenEvent *ev, void *user_data) {
    (void)event_type; (void)user_data;
    if (ev->socket != g_socket) return true; /* événement d'une ancienne connexion */
    g_connected = true;
    if (g_handlers.on_open) g_handlers.on_open(g_handlers.ctx);
    return true;
}

static bool ws_on_message(int event_type, const EmscriptenWebSocketMessageEvent *ev, void *user_data) {
    (void)event_type; (void)user_data;
    if (ev->socket != g_socket) return true; /* événement d'une ancienne connexion */
    if (ev->isText) {
        if (g_handlers.on_text) {
            g_handlers.on_text(g_handlers.ctx, (const char *)ev->data, (int)ev->numBytes);
        }
    } else {
        if (g_handlers.on_binary) {
            g_handlers.on_binary(g_handlers.ctx, ev->data, (int)ev->numBytes);
        }
    }
    return true;
}

static bool ws_on_error(int event_type, const EmscriptenWebSocketErrorEvent *ev, void *user_data) {
    (void)event_type; (void)user_data;
    if (ev->socket != g_socket) return true; /* événement d'une ancienne connexion */
    if (g_handlers.on_close) g_handlers.on_close(g_handlers.ctx, -1);
    return true;
}

static bool ws_on_close(int event_type, const EmscriptenWebSocketCloseEvent *ev, void *user_data) {
    (void)event_type; (void)user_data;
    if (ev->socket != g_socket) return true; /* événement d'une ancienne connexion */
    g_connected = false;
    if (g_handlers.on_close) g_handlers.on_close(g_handlers.ctx, ev ? (int)ev->code : -1);
    return true;
}

#endif /* __EMSCRIPTEN__ */

bool net_available(void) {
#ifdef __EMSCRIPTEN__
    return emscripten_websocket_is_supported();
#else
    return false;
#endif
}

void net_set_handlers(const NetHandlers *h) {
    g_handlers = *h;
}

int net_connect(const char *ws_url) {
#ifdef __EMSCRIPTEN__
    EmscriptenWebSocketCreateAttributes attr;
    emscripten_websocket_init_create_attributes(&attr);
    attr.url = ws_url;
    attr.protocols = "binary"; /* permet de recevoir les snapshots en binaire */
    attr.createOnMainThread = true; /* les callbacks SDL tournent sur le thread principal */

    g_socket = emscripten_websocket_new(&attr);
    if (g_socket <= 0) {
        return -1;
    }
    emscripten_websocket_set_onopen_callback(g_socket, NULL, ws_on_open);
    emscripten_websocket_set_onmessage_callback(g_socket, NULL, ws_on_message);
    emscripten_websocket_set_onerror_callback(g_socket, NULL, ws_on_error);
    emscripten_websocket_set_onclose_callback(g_socket, NULL, ws_on_close);
    return 0;
#else
    (void)ws_url;
    return -1;
#endif
}

void net_send_text(const char *msg) {
#ifdef __EMSCRIPTEN__
    if (g_socket > 0 && g_connected) {
        emscripten_websocket_send_utf8_text(g_socket, msg);
    }
#else
    (void)msg;
#endif
}

void net_send_input(uint32_t client_tick, uint8_t buttons, uint16_t tx, uint16_t ty) {
#ifdef __EMSCRIPTEN__
    if (g_socket <= 0 || !g_connected) {
        return;
    }
    /* InputPacket, 8 octets little-endian :
     * [0] u8 msg_type=1, [1] u8 buttons, [2..3] u16 client_tick,
     * [4..5] u16 target_x, [6..7] u16 target_y */
    uint8_t pkt[8];
    pkt[0] = 1;
    pkt[1] = buttons;
    pkt[2] = (uint8_t)(client_tick & 0xFFu);
    pkt[3] = (uint8_t)((client_tick >> 8) & 0xFFu);
    pkt[4] = (uint8_t)(tx & 0xFFu);
    pkt[5] = (uint8_t)((tx >> 8) & 0xFFu);
    pkt[6] = (uint8_t)(ty & 0xFFu);
    pkt[7] = (uint8_t)((ty >> 8) & 0xFFu);
    emscripten_websocket_send_binary(g_socket, pkt, sizeof(pkt));
#else
    (void)client_tick; (void)buttons; (void)tx; (void)ty;
#endif
}

void net_close(void) {
#ifdef __EMSCRIPTEN__
    if (g_socket > 0) {
        emscripten_websocket_close(g_socket, 1000, "bye");
        emscripten_websocket_delete(g_socket);
        g_socket = -1;
    }
    g_connected = false;
#endif
}

/* --- Décodage little-endian explicite (identique au pack côté wasm_bridge.c) --- */

static uint16_t get_u16(const uint8_t *b, int off) {
    return (uint16_t)(b[off] | ((uint16_t)b[off + 1] << 8));
}

static uint32_t get_u32(const uint8_t *b, int off) {
    return (uint32_t)b[off] | ((uint32_t)b[off + 1] << 8) |
           ((uint32_t)b[off + 2] << 16) | ((uint32_t)b[off + 3] << 24);
}

static float get_f32(const uint8_t *b, int off) {
    uint32_t bits = get_u32(b, off);
    float f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

uint32_t net_unpack_snapshot(const uint8_t *buf, int len, GameState *gs,
                             SnapshotView *view, int remote_idx) {
    if (len < SNAPSHOT_SIZE || buf[0] != SNAPSHOT_MSG_TYPE) {
        return 0;
    }

    uint32_t ack = get_u32(buf, 6);

    gs->tick = get_u32(buf, 2);
    gs->phase = buf[1];
    gs->rng_state = get_u32(buf, SNAP_OFF_RNG);
    gs->spawn_timer = get_u16(buf, SNAP_OFF_SPAWN_TIMER);
    gs->winner = (int8_t)buf[SNAP_OFF_WINNER];

    for (int i = 0; i < MAX_PLAYERS; i++) {
        int o = 10 + i * 20;
        PlayerState *p = &gs->players[i];
        p->x = get_f32(buf, o + 0);
        p->y = get_f32(buf, o + 4);
        p->vx = get_f32(buf, o + 8);
        p->vy = get_f32(buf, o + 12);
        p->score = buf[o + 16];
        p->card_id = buf[o + 17];
        p->status_flags = buf[o + 18];
        p->facing = (int8_t)buf[o + 19];
        p->on_ground = buf[SNAP_OFF_PLAYERS_EXT + i * 2];
        p->standing_on = (int8_t)buf[SNAP_OFF_PLAYERS_EXT + i * 2 + 1];
        int t = SNAP_OFF_P_TIMERS + i * 10;
        p->t_survoltage = get_u16(buf, t + 0);
        p->t_brouillage = get_u16(buf, t + 2);
        p->t_brouillage_warn = get_u16(buf, t + 4);
        p->t_stun = get_u16(buf, t + 6);
        p->kb_cd = get_u16(buf, t + 8);
    }

    for (int i = 0; i < MAX_PROJECTILES; i++) {
        int o = SNAP_OFF_PROJECTILES + i * 15;
        Projectile *pr = &gs->projectiles[i];
        pr->x = get_f32(buf, o + 0);
        pr->y = get_f32(buf, o + 4);
        pr->vx = get_f32(buf, o + 8);
        pr->active = buf[o + 12];
        pr->bounces = buf[o + 13];
        pr->owner = (int8_t)buf[o + 14];
        pr->life = PROJECTILE_LIFE; /* non transmis ; recalculé visuellement */
    }

    for (int i = 0; i < MAX_ZONES; i++) {
        int o = SNAP_OFF_ZONES + i * 12;
        Zone *z = &gs->zones[i];
        z->x = get_f32(buf, o + 0);
        z->y = get_f32(buf, o + 4);
        z->timer = get_u16(buf, o + 8);
        z->state = buf[o + 10];
        z->owner = (int8_t)buf[o + 11];
    }

    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        int o = 50 + i * 10;
        Collectible *c = &gs->collectibles[i];
        c->x = get_f32(buf, o + 0);
        c->y = get_f32(buf, o + 4);
        c->type = buf[o + 8];
        c->state = buf[o + 9];
        int e = SNAP_OFF_COLLECT_EXT + i * 11;
        c->vx = get_f32(buf, e + 0);
        c->vy = get_f32(buf, e + 4);
        c->pickup_timer = get_u16(buf, e + 8);
        c->spawn_index = (int8_t)buf[e + 10];
    }

    if (view && remote_idx >= 0 && remote_idx < MAX_PLAYERS) {
        int o = 10 + remote_idx * 20;
        view->server_tick = gs->tick;
        view->x = get_f32(buf, o + 0);
        view->y = get_f32(buf, o + 4);
        view->facing = (int8_t)buf[o + 19];
        view->score = buf[o + 16];
        view->card_id = buf[o + 17];
        view->status_flags = buf[o + 18];
        for (int i = 0; i < MAX_COLLECTIBLES; i++) {
            int co = 50 + i * 10;
            view->gem_x[i] = get_f32(buf, co + 0);
            view->gem_y[i] = get_f32(buf, co + 4);
            view->gem_type[i] = buf[co + 8];
            view->gem_state[i] = buf[co + 9];
            view->gem_timer[i] = get_u16(buf, SNAP_OFF_COLLECT_EXT + i * 11 + 8);
        }
        for (int i = 0; i < MAX_PROJECTILES; i++) {
            int po = SNAP_OFF_PROJECTILES + i * 15;
            view->proj_x[i] = get_f32(buf, po + 0);
            view->proj_y[i] = get_f32(buf, po + 4);
            view->proj_vx[i] = get_f32(buf, po + 8);
            view->proj_active[i] = buf[po + 12];
        }
        for (int i = 0; i < MAX_ZONES; i++) {
            int zo = SNAP_OFF_ZONES + i * 12;
            view->zone_x[i] = get_f32(buf, zo + 0);
            view->zone_y[i] = get_f32(buf, zo + 4);
            view->zone_timer[i] = get_u16(buf, zo + 8);
            view->zone_state[i] = buf[zo + 10];
        }
    }

    return ack;
}
