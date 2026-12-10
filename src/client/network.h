#ifndef NETWORK_H
#define NETWORK_H

#include <stdbool.h>
#include <stdint.h>
#include "shared/game_state.h"
#include "shared/wasm_bridge.h" /* taille et offsets d'un instantané */

/**
 * @file network.h
 * @brief Connexion WebSocket du client et décodage des instantanés du serveur.
 *
 * En build web (Emscripten), ce module échange avec le serveur Node.js :
 *   - du texte (JSON), uniquement pour gérer les salons ;
 *   - du binaire pendant une partie : des paquets d'entrée de 8 octets vers le
 *     serveur, et des instantanés de SNAPSHOT_SIZE octets en retour.
 *
 * En build natif, les mêmes fonctions sont fournies mais n'établissent aucune
 * connexion : le jeu reste jouable en local.
 */

/** Taille de l'historique des entrées envoyées, en pas (environ 2,1 s à 60 Hz). */
#define NET_HISTORY_SIZE 128

/** @brief Entrée déjà envoyée au serveur, conservée pour rejouer les pas non confirmés. */
typedef struct {
    uint8_t buttons;   /**< Boutons pressés, combinaison de BTN_*. */
    uint16_t target_x; /**< Cible de la carte Météore au moment de l'envoi. */
    uint16_t target_y; /**< Ordonnée de cette cible ; (0, 0) signifie « aucune cible ». */
} SentInput;

/**
 * @brief Valeurs extraites d'un instantané pour l'affichage.
 *
 * Pendant une partie en ligne, l'adversaire et les collectibles sont affichés
 * entre deux instantanés successifs pour compenser leur faible fréquence
 * (30 Hz). Le client garde donc deux exemplaires de cette structure.
 */
typedef struct {
    uint32_t server_tick;      /**< Numéro de pas du serveur au moment de l'instantané. */
    float x;                   /**< Position horizontale de l'adversaire. */
    float y;                   /**< Position verticale de l'adversaire. */
    int8_t facing;             /**< Direction du regard de l'adversaire. */
    uint8_t score;             /**< Score de l'adversaire. */
    uint8_t card_id;           /**< Carte en main de l'adversaire. */
    uint8_t status_flags;      /**< Effets en cours sur l'adversaire (STATUS_*). */
    float gem_x[MAX_COLLECTIBLES];    /**< Positions horizontales des collectibles. */
    float gem_y[MAX_COLLECTIBLES];    /**< Positions verticales des collectibles. */
    uint8_t gem_type[MAX_COLLECTIBLES];   /**< Nature de chaque collectible. */
    uint8_t gem_state[MAX_COLLECTIBLES];  /**< État de chaque collectible. */
    uint16_t gem_timer[MAX_COLLECTIBLES]; /**< Pas restants avant ramassage possible. */
    float proj_x[MAX_PROJECTILES];       /**< Positions horizontales des projectiles. */
    float proj_y[MAX_PROJECTILES];       /**< Positions verticales des projectiles. */
    float proj_vx[MAX_PROJECTILES];      /**< Vitesse horizontale des projectiles. */
    uint8_t proj_active[MAX_PROJECTILES]; /**< Existence de chaque projectile. */
    float zone_x[MAX_ZONES];        /**< Abscisses des zones d'impact. */
    float zone_y[MAX_ZONES];        /**< Ordonnées des zones d'impact. */
    uint16_t zone_timer[MAX_ZONES]; /**< Pas restants dans l'état de chaque zone. */
    uint8_t zone_state[MAX_ZONES];  /**< État de chaque zone (0 libre, 1 alerte, 2 explosion). */
} SnapshotView;

/**
 * @brief Fonctions appelées par le module réseau lors des événements de la connexion.
 *
 * Toutes sont appelées sur le thread principal. Un champ laissé à NULL n'est
 * jamais appelé.
 */
typedef struct {
    void *ctx; /**< Pointeur quelconque, transmis en premier argument de chaque fonction. */
    /** @brief Connexion établie. */
    void (*on_open)(void *ctx);
    /** @brief Message texte reçu (JSON de salon). Le texte n'est pas forcément terminé par un zéro : utiliser len. */
    void (*on_text)(void *ctx, const char *msg, int len);
    /** @brief Message binaire reçu (instantané de la partie). */
    void (*on_binary)(void *ctx, const uint8_t *data, int len);
    /** @brief Connexion fermée ; code vaut -1 en cas d'erreur, sinon le code de fermeture WebSocket. */
    void (*on_close)(void *ctx, int code);
} NetHandlers;

/**
 * @brief Indique si une connexion WebSocket est possible.
 *
 * @return true en build web si le navigateur gère les WebSockets, false sinon
 *         (toujours en build natif).
 */
bool net_available(void);

/**
 * @brief Enregistre les fonctions à appeler lors des événements de la connexion.
 *
 * À appeler avant net_connect(). La structure est recopiée.
 *
 * @param h Fonctions de rappel ; leur champ ctx recevra le pointeur transmis ici.
 */
void net_set_handlers(const NetHandlers *h);

/**
 * @brief Lance la connexion à un serveur.
 *
 * La connexion est asynchrone : la fonction revient tout de suite et la
 * fonction on_open est appelée une fois la liaison établie.
 *
 * @param ws_url Adresse du serveur, par exemple "ws://localhost:8090".
 * @return 0 si la connexion est lancée, -1 si elle est impossible
 *         (toujours en build natif).
 */
int net_connect(const char *ws_url);

/**
 * @brief Envoie un message texte au serveur.
 *
 * Réservé aux échanges de salon, écrits en JSON. Sans effet si la connexion
 * n'est pas établie.
 *
 * @param msg Message se terminant par un zéro.
 */
void net_send_text(const char *msg);

/**
 * @brief Envoie l'état des commandes du joueur local pour un pas de simulation.
 *
 * Le paquet envoyé compte 8 octets : type (1), boutons (1), numéro de pas du
 * client (2), puis cible de la carte Météore (2 + 2). Le serveur confirme
 * ensuite ce numéro dans ses instantanés, ce qui permet au client de savoir
 * quelles entrées rejouer. Sans effet si la connexion n'est pas établie.
 *
 * @param client_tick Numéro local du pas, incrémenté à chaque envoi.
 * @param buttons Boutons pressés, combinaison de BTN_*.
 * @param tx Abscisse visée dans le monde, pour la carte Météore.
 * @param ty Ordonnée visée dans le monde ; (0, 0) signifie « aucune cible ».
 */
void net_send_input(uint32_t client_tick, uint8_t buttons, uint16_t tx, uint16_t ty);

/** @brief Ferme la connexion et libère la socket. Sans effet si aucune connexion n'est ouverte. */
void net_close(void);

/**
 * @brief Décode un instantané reçu du serveur.
 *
 * Recopie dans @p gs l'état du serveur, à l'exception de la carte, qui est
 * supposée déjà initialisée par physics_init(). Si @p view est fourni, le
 * remplit avec les valeurs utiles à l'affichage du joueur d'index
 * @p remote_idx (en pratique, l'adversaire).
 *
 * Le paquet est refusé s'il est trop court ou si son type ne correspond pas à
 * un instantané ; @p gs et @p view restent alors inchangés.
 *
 * @param buf Paquet reçu.
 * @param len Longueur du paquet, en octets.
 * @param gs État du jeu à remplir.
 * @param view Vue d'affichage à remplir, ou NULL pour ne pas la remplir.
 * @param remote_idx Index du joueur à décrire dans @p view (0 ou 1). Si aucun
 *        joueur ne correspond, @p view n'est pas remplie.
 * @return Numéro de pas confirmé par le serveur (ack_tick) ; vaut aussi 0 si le
 *         paquet a été refusé.
 */
uint32_t net_unpack_snapshot(const uint8_t *buf, int len, GameState *gs,
                             SnapshotView *view, int remote_idx);

#endif
