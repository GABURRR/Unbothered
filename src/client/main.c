/**
 * @file main.c
 * @brief Point d'entrée du client : boucle de jeu, commandes, caméra et connexion au serveur.
 *
 * Le client suit le modèle à fonctions de rappel de SDL3 : SDL_AppInit(),
 * SDL_AppEvent(), SDL_AppIterate() et SDL_AppQuit(). L'affichage est confié à
 * ui.c et render.c.
 */
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <string.h>
#include "shared/physics.h"
#include "client/app.h"
#include "client/render.h"
#include "client/network.h"
#include "client/ui.h"
#include "client/audio.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

/** @brief Lit l'état du clavier et en déduit les commandes des deux joueurs
 *         (ZQSD et E pour le joueur 1, flèches et Maj droite pour le joueur 2). */
static void read_local_inputs(PlayerInput inputs[MAX_PLAYERS]) {
    const bool *keys = SDL_GetKeyboardState(NULL);

    inputs[0].buttons = 0;
    if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_Q]) inputs[0].buttons |= BTN_LEFT;
    if (keys[SDL_SCANCODE_D])                         inputs[0].buttons |= BTN_RIGHT;
    if (keys[SDL_SCANCODE_S])                         inputs[0].buttons |= BTN_DOWN;
    if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_Z] || keys[SDL_SCANCODE_SPACE]) {
        inputs[0].buttons |= BTN_JUMP;
    }
    if (keys[SDL_SCANCODE_E])                         inputs[0].buttons |= BTN_USE_CARD;

    inputs[1].buttons = 0;
    if (keys[SDL_SCANCODE_LEFT])  inputs[1].buttons |= BTN_LEFT;
    if (keys[SDL_SCANCODE_RIGHT]) inputs[1].buttons |= BTN_RIGHT;
    if (keys[SDL_SCANCODE_DOWN])  inputs[1].buttons |= BTN_DOWN;
    if (keys[SDL_SCANCODE_UP])    inputs[1].buttons |= BTN_JUMP;
    if (keys[SDL_SCANCODE_RSHIFT]) inputs[1].buttons |= BTN_USE_CARD;
}

/**
 * @brief Déplace la caméra vers le joueur suivi.
 *
 * La caméra glisse en douceur vers sa position idéale, sans sortir de la carte.
 *
 * @param state État de l'application.
 * @param dt Durée de la frame, en secondes.
 * @param instant 1 pour placer la caméra immédiatement, 0 pour la laisser glisser.
 */
static void update_camera(AppState *state, float dt, bool instant) {
    const PlayerState *target = &state->game.players[state->focus_player];
    float desired_x = (target->x + PLAYER_W * 0.5f) - state->cam_w * 0.5f;
    float desired_y = (target->y + PLAYER_H * 0.5f) - state->cam_h * 0.5f;

    desired_x = clampf(desired_x, 0.0f, MAP_WIDTH - state->cam_w);
    desired_y = clampf(desired_y, 0.0f, MAP_HEIGHT - state->cam_h);

    if (instant) {
        state->cam_x = desired_x;
        state->cam_y = desired_y;
    } else {
        float smooth = 1.0f - SDL_expf(-10.0f * dt);
        state->cam_x += (desired_x - state->cam_x) * smooth;
        state->cam_y += (desired_y - state->cam_y) * smooth;
    }
}

/* --- Réseau (Étape 7) : paramètres d'URL ?host=&create=1 ou ?code=XXXX --- */

#ifdef __EMSCRIPTEN__
static void read_query_string(char *out, int maxlen) {
    EM_ASM({
        var qs = location.search || "";
        if (qs.charAt(0) === "?") qs = qs.substring(1); /* query_param attend sans '?' */
        var n = Math.min(qs.length, $1 - 1);
        for (var i = 0; i < n; i++) HEAPU8[$0 + i] = qs.charCodeAt(i);
        HEAPU8[$0 + n] = 0;
    }, out, maxlen);
}

static void read_hostname(char *out, int maxlen) {
    EM_ASM({
        var h = location.hostname || 'localhost';
        var n = Math.min(h.length, $1 - 1);
        for (var i = 0; i < n; i++) HEAPU8[$0 + i] = h.charCodeAt(i);
        HEAPU8[$0 + n] = 0;
    }, out, maxlen);
}

static void set_tab_title(const char *txt) {
    EM_ASM({
        var s = "";
        for (var i = 0; HEAPU8[$0 + i]; i++) s += String.fromCharCode(HEAPU8[$0 + i]);
        document.title = s;
    }, txt);
}

/**
 * @brief Donne l'adresse du serveur de jeu présumée : la machine et le port de
 *        la page ouverte, avec une connexion chiffrée si la page est en HTTPS.
 *
 * C'est l'adresse qui convient quand le serveur de jeu sert lui-même les pages,
 * directement ou à travers un tunnel.
 *
 * @param out Tampon recevant l'adresse, terminée par un zéro.
 * @param maxlen Taille du tampon, en octets.
 */
static void read_page_ws_url(char *out, int maxlen) {
    EM_ASM({
        var s = (location.protocol === "https:" ? "wss://" : "ws://") + location.host;
        var n = Math.min(s.length, $1 - 1);
        for (var i = 0; i < n; i++) HEAPU8[$0 + i] = s.charCodeAt(i);
        HEAPU8[$0 + n] = 0;
    }, out, maxlen);
}
#endif

static void query_param(const char *qs, const char *key, char *out, int out_max) {
    size_t klen = strlen(key);
    const char *p = qs;
    out[0] = 0;
    while ((p = strstr(p, key)) != NULL) {
        if ((p == qs || p[-1] == '&') && p[klen] == '=') {
            p += klen + 1;
            int i = 0;
            while (*p && *p != '&' && i < out_max - 1) {
                out[i++] = *p++;
            }
            out[i] = 0;
            return;
        }
        p += klen;
    }
}

/* --- Callbacks WebSocket (thread principal) --- */

static void connect_ws_url(AppState *st); /* défini avec app_connect_default, plus bas */

/** @brief Ramène le joueur à l'écran titre, hors ligne, avec un message explicatif. */
static void go_title(AppState *st, const char *notice) {
    st->online = 0;
    st->started = 0;
    st->room_code[0] = 0;
    st->meteor_targeting = 0;
    snprintf(st->notice, sizeof st->notice, "%s", notice);
    st->ui_state = UI_TITLE;
    ui_set_game_view(st);
}

static void on_net_open(void *ctx) {
    AppState *st = (AppState *)ctx;
    if (strcmp(st->want_action, "create") == 0) {
        net_send_text("{\"type\":\"create\"}");
    } else {
        char msg[64];
        snprintf(msg, sizeof msg, "{\"type\":\"join\",\"code\":\"%s\"}", st->want_code);
        net_send_text(msg);
    }
}

static void on_net_text(void *ctx, const char *msg, int len) {
    AppState *st = (AppState *)ctx;
    char buf[256];
    if (len <= 0 || len >= (int)sizeof buf) return;
    memcpy(buf, msg, (size_t)len);
    buf[len] = 0;
    SDL_Log("[net] << %s", buf);

    if (strstr(buf, "\"type\":\"room\"")) {
        const char *c = strstr(buf, "\"code\":\"");
        if (c && strlen(c) >= 12) {
            memcpy(st->room_code, c + 8, 4);
            st->room_code[4] = 0;
        }
        const char *p = strstr(buf, "\"player\":");
        if (p && p[9] >= '0' && p[9] <= '9') {
            st->local_player = p[9] - '0';
        }
        st->online = 1;
        st->ui_state = UI_LOBBY;
        st->lobby_mode = 0;
#ifdef __EMSCRIPTEN__
        char title[48];
        snprintf(title, sizeof title, "Unbothered - salon %s", st->room_code);
        set_tab_title(title);
#endif
    } else if (strstr(buf, "\"type\":\"start\"")) {
        st->started = 1;
        physics_init(&st->game);
        st->client_tick = 0;
        st->snap_count = 0;
        st->remote_buttons = 0;
        st->start_countdown = 0;
        ui_set_game_view(st);
        st->ui_state = UI_GAME;
        audio_music("music"); /* musique normale en jeu */
        update_camera(st, 0.0f, true);
        SDL_Log("[net] partie démarrée, joueur local = %d", st->local_player);
    } else if (strstr(buf, "\"type\":\"error\"")) {
        /* Le serveur refuse la demande : on reste à l'écran titre en expliquant pourquoi. */
        if (strstr(buf, "no_room")) {
            go_title(st, "SALON INTROUVABLE : VERIFIEZ LE CODE");
        } else if (strstr(buf, "room_full")) {
            go_title(st, "CE SALON EST DEJA COMPLET");
        } else {
            go_title(st, "LE SERVEUR A RENCONTRE UNE ERREUR");
        }
        SDL_Log("[net] refus du serveur, retour au titre : %s", st->notice);
        net_close();
    } else if (strstr(buf, "\"type\":\"opponent_left\"")) {
        SDL_Log("[net] l'adversaire a quitté la salle");
        go_title(st, "L'ADVERSAIRE A QUITTE LA PARTIE");
        net_close();
    }
}

static void on_net_binary(void *ctx, const uint8_t *data, int len) {
    AppState *st = (AppState *)ctx;
    if (!st->started) return;
    if (len < SNAPSHOT_SIZE || data[0] != SNAPSHOT_MSG_TYPE) return;

    /* Décompte serveur avant le début de la sim (écrit par game_room.js) */
    st->start_countdown = (uint16_t)(data[SNAP_OFF_COUNTDOWN] | (data[SNAP_OFF_COUNTDOWN + 1] << 8));

    /* 1. Vues d'interpolation pour le joueur adverse et les gemmes */
    st->snap_prev = st->snap_curr;
    uint32_t ack = net_unpack_snapshot(data, len, &st->game, &st->snap_curr, 1 - st->local_player);
    if (st->snap_count == 0) {
        st->snap_prev = st->snap_curr;
    }
    st->snap_count++;
    st->snap_curr_time_ns = SDL_GetTicksNS();

    /* 2. Derniers boutons connus de l'adversaire (rejoués pendant la prédiction) */
    st->remote_buttons = data[SNAP_OFF_INPUTS + (1 - st->local_player)];

    /* 3. Réconciliation : net_unpack_snapshot a restauré l'état serveur dans
     *    st->game ; on rejoue les inputs locaux non acquittés (ack+1 .. client_tick-1) */
    uint32_t first = ack + 1;
    uint32_t max_replay = (st->client_tick > NET_HISTORY_SIZE) ? st->client_tick - NET_HISTORY_SIZE : 0;
    if (first < max_replay) first = max_replay;
    for (uint32_t t = first; t < st->client_tick; t++) {
        PlayerInput ins[MAX_PLAYERS];
        memset(ins, 0, sizeof ins);
        const SentInput *s = &st->history[t % NET_HISTORY_SIZE];
        ins[st->local_player].buttons = s->buttons;
        ins[st->local_player].target_x = s->target_x;
        ins[st->local_player].target_y = s->target_y;
        ins[1 - st->local_player].buttons = st->remote_buttons;
        physics_step(&st->game, ins, FIXED_DT);
    }
}

static void on_net_close(void *ctx, int code) {
    AppState *st = (AppState *)ctx;
    SDL_Log("[net] connexion fermée (code %d)", code);

    if (!st->net_wanted) {
        return; /* fermeture demandée par le joueur : rien à faire */
    }

    if (!st->online) {
        /* Le serveur n'a confirmé aucun salon : la connexion n'a pas abouti. */
#ifdef __EMSCRIPTEN__
        if (st->ws_url_is_page) {
            /* La page n'est peut-être pas servie par le serveur de jeu (autre
             * programme, autre port). Une seule autre tentative : le port 8090
             * de la machine qui sert la page. */
            char hostname[64];
            read_hostname(hostname, sizeof hostname);
            snprintf(st->ws_url, sizeof st->ws_url, "ws://%s:8090", hostname);
            st->ws_url_is_page = 0;
            SDL_Log("[net] nouvelle tentative sur %s", st->ws_url);
            connect_ws_url(st);
            return;
        }
#endif
        st->net_wanted = 0;
        st->conn_failed = 1;
        SDL_Log("[net] serveur injoignable");
        return;
    }

    /* Coupure en cours de salon ou de partie. */
    go_title(st, "CONNEXION PERDUE");
    net_close();
}

/** @brief Ouvre la connexion vers l'adresse retenue dans l'état de l'application. */
static void connect_ws_url(AppState *st) {
    NetHandlers h = { st, on_net_open, on_net_text, on_net_binary, on_net_close };
    net_set_handlers(&h);
    if (net_connect(st->ws_url) == 0) {
        SDL_Log("[net] connexion à %s (action=%s, code=%s)", st->ws_url, st->want_action, st->want_code);
    } else {
        SDL_Log("[net] échec de connexion à %s", st->ws_url);
        st->net_wanted = 0;
        st->conn_failed = 1;
    }
}

void app_connect_default(AppState *st, const char *action, const char *code) {
#ifdef __EMSCRIPTEN__
    if (!net_available()) {
        SDL_Log("[net] WebSocket non disponible dans ce navigateur");
        st->conn_failed = 1;
        return;
    }
    snprintf(st->want_action, sizeof st->want_action, "%s", action);
    snprintf(st->want_code, sizeof st->want_code, "%s", code);
    st->conn_failed = 0;
    st->notice[0] = 0;
    st->net_wanted = 1;

    /* Au premier essai, l'adresse est celle de la page ouverte. Si elle s'est
     * révélée mauvaise, on garde celle trouvée ensuite (voir on_net_close). */
    if (st->ws_url[0] == 0) {
        read_page_ws_url(st->ws_url, sizeof st->ws_url);
        st->ws_url_is_page = 1;
    }
    connect_ws_url(st);
#else
    (void)st; (void)action; (void)code;
    SDL_Log("[net] build natif : pas de serveur (utilise JOUER EN LOCAL)");
#endif
}

void app_disconnect(AppState *st) {
    st->net_wanted = 0;
    st->conn_failed = 0;
    net_close();
}

/**
 * @brief Initialise le jeu : fenêtre, rendu, interface et connexion demandée par la page.
 *
 * Appelée une fois par SDL au démarrage. En navigateur, si l'adresse de la page
 * contient un paramètre de salon (create ou code), la connexion au serveur est
 * lancée ici.
 *
 * @param appstate Reçoit le pointeur vers l'état de l'application, utilisé par
 *        les autres fonctions de rappel.
 * @param argc Nombre d'arguments de la ligne de commande (non utilisé).
 * @param argv Arguments de la ligne de commande (non utilisés).
 * @return SDL_APP_CONTINUE si le jeu démarre, SDL_APP_FAILURE si la fenêtre ou
 *         le moteur de rendu n'a pas pu être créé.
 */
SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("Erreur SDL_Init : %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    AppState *state = SDL_calloc(1, sizeof(AppState));
    if (!state) {
        return SDL_APP_FAILURE;
    }

    if (!SDL_CreateWindowAndRenderer("Unbothered",
                                     (int)SCREEN_W, (int)SCREEN_H, 0,
                                     &state->window, &state->renderer)) {
        SDL_Log("Erreur creation fenetre : %s", SDL_GetError());
        SDL_free(state);
        return SDL_APP_FAILURE;
    }

    SDL_SetRenderVSync(state->renderer, 1);
    SDL_SetRenderDrawBlendMode(state->renderer, SDL_BLENDMODE_BLEND);

    physics_init(&state->game);
    state->focus_player = 0;
    update_camera(state, 0.0f, true);

    state->last_ticks_ns = SDL_GetTicksNS();
    state->accumulator = 0.0f;

    ui_init(state); /* textures, sons, écran titre */
    SDL_StartTextInput(state->window); /* saisie du code de salon (SDL_EVENT_TEXT_INPUT) */

#ifdef __EMSCRIPTEN__
    /* Mode en ligne si l'URL contient ?create=1 ou ?code=XXXX (host= optionnel,
     * défaut : <hostname de la page>:8090). Sans paramètre : le menu s'affiche. */
    if (net_available()) {
        char qs[256];
        read_query_string(qs, sizeof qs);
        char host[128], code[8], create[4];
        query_param(qs, "host", host, sizeof host);
        query_param(qs, "code", code, sizeof code);
        query_param(qs, "create", create, sizeof create);
        SDL_Log("[net] query='%s' -> host='%s' code='%s' create='%s'", qs, host, code, create);
        if (code[0] || create[0]) {
            if (!host[0]) {
                char hostname[64];
                read_hostname(hostname, sizeof hostname);
                snprintf(host, sizeof host, "%s:8090", hostname);
            }
            char url[192];
            snprintf(url, sizeof url, "ws://%s", host);
            snprintf(state->want_action, sizeof state->want_action, "%s", create[0] ? "create" : "join");
            snprintf(state->want_code, sizeof state->want_code, "%s", code);
            snprintf(state->ws_url, sizeof state->ws_url, "%s", url);
            state->ws_url_is_page = 0; /* adresse imposée par la page : pas d'autre tentative */
            state->net_wanted = 1;
            connect_ws_url(state);
        }
    }
#endif

    *appstate = state;
    return SDL_APP_CONTINUE;
}

/**
 * @brief Traite un événement : fermeture, actions de l'interface, puis commandes de jeu.
 *
 * Appelée par SDL pour chaque événement (clavier, souris, fermeture). Les
 * événements de l'interface sont traités en premier ; seuls ceux qu'elle
 * laisse passer arrivent jusqu'au jeu, comme le choix d'une cible sur la
 * mini-map agrandie.
 *
 * @param appstate État de l'application.
 * @param event Événement à traiter.
 * @return SDL_APP_SUCCESS si l'utilisateur demande la fermeture, SDL_APP_CONTINUE sinon.
 */
SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
    AppState *state = (AppState *)appstate;

    if (event->type == SDL_EVENT_QUIT) {
        return SDL_APP_SUCCESS;
    }

    audio_try_init(); /* 1er geste utilisateur : ouvre l'audio (autoplay navigateur) */

    if (ui_handle_event(state, event)) {
        return SDL_APP_CONTINUE; /* l'UI a consommé (menus, cassette...) */
    }

    if (state->ui_state != UI_GAME) {
        return SDL_APP_CONTINUE;
    }

    /* Clic sur la mini-map agrandie = cible de la Frappe Météore */
    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && state->meteor_targeting &&
        event->button.button == SDL_BUTTON_LEFT) {
        float ox, oy, ow, oh;
        overlay_rect(state, &ox, &oy, &ow, &oh);
        float wx = (event->button.x - ox) / ow * MAP_WIDTH;
        float wy = (event->button.y - oy) / oh * MAP_HEIGHT;
        if (wx < 0.0f) wx = 0.0f;
        if (wx >= MAP_WIDTH) wx = MAP_WIDTH - 1.0f;
        if (wy < 0.0f) wy = 0.0f;
        if (wy >= MAP_HEIGHT) wy = MAP_HEIGHT - 1.0f;
        state->fire_player = state->targeting_player;
        state->fire_tx = (uint16_t)wx;
        state->fire_ty = (uint16_t)wy;
        state->meteor_targeting = 0;
        SDL_Log("[card] cible météore (%d, %d) pour joueur %d",
                state->fire_tx, state->fire_ty, state->fire_player);
    }

    if (event->type == SDL_EVENT_KEY_DOWN) {
        if (state->online) {
            /* En ligne, le serveur est autoritaire : pas de raccourcis locaux */
            return SDL_APP_CONTINUE;
        }
        if (event->key.scancode == SDL_SCANCODE_R) {
            physics_init(&state->game);
            update_camera(state, 0.0f, true);
        } else if (event->key.scancode == SDL_SCANCODE_TAB) {
            state->focus_player = 1 - state->focus_player;
        }
    }
    return SDL_APP_CONTINUE;
}

/**
 * @brief Exécute une frame : lit les commandes, simule les pas de temps dus, puis affiche.
 *
 * Appelée par SDL en boucle, à chaque frame. Le temps écoulé est accumulé puis
 * consommé par pas fixes de FIXED_DT, ce qui rend la simulation indépendante de
 * la fréquence d'affichage.
 *
 * En ligne, chaque pas est précédé d'une prédiction : la commande du joueur
 * local est appliquée tout de suite et envoyée au serveur, qui la confirme plus
 * tard par ses instantanés.
 *
 * @param appstate État de l'application.
 * @return SDL_APP_CONTINUE.
 */
SDL_AppResult SDL_AppIterate(void *appstate) {
    AppState *state = (AppState *)appstate;

    Uint64 now_ns = SDL_GetTicksNS();
    float frame_dt = (float)(now_ns - state->last_ticks_ns) / 1000000000.0f;
    state->last_ticks_ns = now_ns;

    if (frame_dt > 0.25f) {
        frame_dt = 0.25f;
    }

    state->accumulator += frame_dt;

    PlayerInput inputs[MAX_PLAYERS];
    read_local_inputs(inputs);

    if (state->ui_state == UI_GAME) {
    /* Étape 8 : ouvrir la mini-map agrandie si un joueur a la carte Météore + USE_CARD */
    if (!state->meteor_targeting) {
        for (int p = 0; p < MAX_PLAYERS; p++) {
            if (state->online && p != state->local_player) continue;
            if ((inputs[p].buttons & BTN_USE_CARD) && state->game.players[p].card_id == CARD_METEORE) {
                state->meteor_targeting = 1;
                state->targeting_player = p;
                SDL_Log("[card] ciblage météore ouvert pour joueur %d", p);
            }
        }
    }

    while (state->accumulator >= FIXED_DT) {
        if (state->online && state->started && state->start_countdown == 0) {
            /* Prédiction côté client : le joueur local joue WASD ou flèches,
             * l'input est historisé puis envoyé au serveur à chaque tick */
            int lp = state->local_player;
            uint8_t b = (uint8_t)(inputs[0].buttons | inputs[1].buttons);
            uint16_t tx = 0, ty = 0;
            if (state->fire_player == lp) { /* one-shot : Frappe Météore ciblée */
                b |= BTN_USE_CARD;
                tx = state->fire_tx;
                ty = state->fire_ty;
            }
            state->history[state->client_tick % NET_HISTORY_SIZE] = (SentInput){ b, tx, ty };
            inputs[lp].buttons = b;
            inputs[lp].target_x = tx;
            inputs[lp].target_y = ty;
            inputs[1 - lp].buttons = state->remote_buttons;
            physics_step(&state->game, inputs, FIXED_DT);
            net_send_input(state->client_tick, b, tx, ty);
            state->client_tick++;
            if (state->fire_player == lp) state->fire_player = -1;
        } else if (!state->online) {
            /* Mode local : injecte la cible du clic dans l'input du joueur concerné */
            for (int p = 0; p < MAX_PLAYERS; p++) {
                if (state->fire_player == p) {
                    inputs[p].buttons |= BTN_USE_CARD;
                    inputs[p].target_x = state->fire_tx;
                    inputs[p].target_y = state->fire_ty;
                }
            }
            physics_step(&state->game, inputs, FIXED_DT);
            if (state->fire_player >= 0) state->fire_player = -1;
        }
        /* en ligne pendant le décompte serveur : on ne simule pas, on draine juste */
        state->accumulator -= FIXED_DT;
    }

    /* Avertissement brouillage : prévient le joueur local quand ça démarre (2 s avant) */
    {
        uint8_t flags = state->game.players[state->local_player].status_flags;
        if ((flags & STATUS_BROUILLAGE_WARN) && !(state->prev_local_flags & STATUS_BROUILLAGE_WARN)) {
            SDL_Log("[card] ATTENTION : tes commandes vont être INVERSEES dans 2 secondes !");
        }
        state->prev_local_flags = flags;
    }

    if (state->online) {
        state->focus_player = state->local_player; /* caméra toujours sur le joueur local */
    }
    update_camera(state, frame_dt, false);

    /* Alpha d'interpolation entre les 2 derniers snapshots (30 Hz = 2 ticks locaux) */
    if (state->snap_count >= 2) {
        float interval_ns = 2.0f * FIXED_DT * 1000000000.0f;
        state->interp_alpha = clampf((float)(SDL_GetTicksNS() - state->snap_curr_time_ns) / interval_ns, 0.0f, 1.0f);
    } else {
        state->interp_alpha = 1.0f;
    }
    } /* fin ui_state == UI_GAME */

    ui_after_step(state); /* sons + transition fin de partie */

    SDL_SetRenderDrawColor(state->renderer, 10, 12, 18, 255);
    SDL_RenderClear(state->renderer);
    ui_render(state); /* écran courant : menu, salon, ou jeu (+ cadre TV en ligne) */

    SDL_RenderPresent(state->renderer);
    return SDL_APP_CONTINUE;
}

/**
 * @brief Libère les ressources avant la fermeture du jeu.
 *
 * Appelée une fois par SDL à la fin, quelle que soit la manière dont le jeu
 * s'est arrêté.
 *
 * @param appstate État de l'application, libéré ici.
 * @param result Code de retour du jeu (non utilisé).
 */
void SDL_AppQuit(void *appstate, SDL_AppResult result) {
    (void)result;
    AppState *state = (AppState *)appstate;

    if (state) {
        net_close();
        render_free_textures();
        SDL_DestroyRenderer(state->renderer);
        SDL_DestroyWindow(state->window);
        SDL_free(state);
    }
}