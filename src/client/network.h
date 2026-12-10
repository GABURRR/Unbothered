#ifndef NETWORK_H
#define NETWORK_H

#include <stdbool.h>
#include <stdint.h>
#include "shared/game_state.h"
#include "shared/wasm_bridge.h" /* SNAPSHOT_SIZE + offsets du protocole */

/* Historique des inputs envoyés (ring buffer pour la réconciliation) */
#define NET_HISTORY_SIZE 128 /* ~2,1 s à 60 Hz */

typedef struct {
    uint8_t buttons;
    uint16_t target_x;
    uint16_t target_y;
} SentInput;

/* Vue décodée d'un snapshot, utilisée pour l'interpolation visuelle
 * (joueur adverse + gemmes) */
typedef struct {
    uint32_t server_tick;
    float x, y;
    int8_t facing;
    uint8_t score;
    uint8_t card_id;      /* carte en main du joueur adverse (Étape 8) */
    uint8_t status_flags; /* effets actifs du joueur adverse */
    float gem_x[MAX_COLLECTIBLES];
    float gem_y[MAX_COLLECTIBLES];
    uint8_t gem_type[MAX_COLLECTIBLES];
    uint8_t gem_state[MAX_COLLECTIBLES];
    uint16_t gem_timer[MAX_COLLECTIBLES];
    /* Étape 8 : projectiles et zones vus dans le snapshot */
    float proj_x[MAX_PROJECTILES];
    float proj_y[MAX_PROJECTILES];
    float proj_vx[MAX_PROJECTILES];
    uint8_t proj_active[MAX_PROJECTILES];
    float zone_x[MAX_ZONES];
    float zone_y[MAX_ZONES];
    uint16_t zone_timer[MAX_ZONES];
    uint8_t zone_state[MAX_ZONES];
} SnapshotView;

/* Callbacks posés par main.c (exécutés sur le thread principal) */
typedef struct {
    void *ctx;
    void (*on_open)(void *ctx);
    void (*on_text)(void *ctx, const char *msg, int len);
    void (*on_binary)(void *ctx, const uint8_t *data, int len);
    void (*on_close)(void *ctx, int code);
} NetHandlers;

/* false en build natif : le jeu retombe en mode local 2 joueurs */
bool net_available(void);

void net_set_handlers(const NetHandlers *h);

/* 0 = ok (connexion asynchrone, on_open suivra) */
int net_connect(const char *ws_url);

void net_send_text(const char *msg); /* JSON de salon uniquement */

/* InputPacket binaire (8 octets), envoyé à chaque tick local */
void net_send_input(uint32_t client_tick, uint8_t buttons, uint16_t tx, uint16_t ty);

void net_close(void);

/* Décode un SnapshotPacket : remplit gs (sauf la map, déjà initialisée côté
 * client via physics_init), remplit view pour le joueur remote_idx, et
 * retourne ack_tick. Retourne 0 si le paquet est invalide. */
uint32_t net_unpack_snapshot(const uint8_t *buf, int len, GameState *gs,
                             SnapshotView *view, int remote_idx);

#endif
