#ifndef GAME_STATE_H
#define GAME_STATE_H

#include <stdint.h>
#include "map.h"

/**
 * @file game_state.h
 * @brief Constantes de jeu et structures d'état partagées par le client et le serveur.
 *
 * Tout ce qui décrit une partie (GameState) et les entrées des joueurs
 * (PlayerInput) est défini ici. Ces structures circulent entre le client et le
 * serveur sous forme binaire : voir wasm_bridge.h pour la mise en page.
 * Ce fichier ne dépend pas de SDL.
 */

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

/** @brief Phase d'une partie. */
typedef enum {
    PHASE_LOBBY     = 0, /**< Partie non démarrée. */
    PHASE_PLAYING   = 1, /**< Partie en cours : la simulation avance. */
    PHASE_GAME_OVER = 2  /**< Un joueur a atteint TARGET_SCORE : la simulation est arrêtée. */
} GamePhase;

/** @brief Nature d'un collectible apparaissant sur la carte. */
typedef enum {
    COLLECTIBLE_NONE = 0, /**< Emplacement libre. */
    COLLECTIBLE_GEM  = 1, /**< Gemme : vaut un point pour celui qui la ramasse. */
    COLLECTIBLE_CARD = 2  /**< Carte de compétence (CARD_*), tirée au hasard au ramassage. */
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
#define STATUS_BROUILLAGE      (1 << 1) /* commandes gauche/droite inversées */
#define STATUS_STUN            (1 << 2)
#define STATUS_BROUILLAGE_WARN (1 << 3) /* avertissement : l'inversion commence à la fin de t_brouillage_warn */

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

/** @brief État d'un collectible. */
typedef enum {
    COLLECTIBLE_INACTIVE = 0, /**< Emplacement libre : le collectible n'existe pas. */
    COLLECTIBLE_STATIC   = 1, /**< Posé sur la carte, immobile. */
    COLLECTIBLE_BOUNCING = 2  /**< Éjecté par un joueur : soumis à la gravité et aux rebonds. */
} CollectibleState;

/**
 * @brief Entrée d'un joueur pour un pas de simulation.
 *
 * Les entrées ne contiennent que des boutons : c'est la simulation (physics.c)
 * qui les traduit en déplacement. Un même état soumis aux mêmes entrées produit
 * donc toujours le même résultat, ce qui permet au client de rejouer les pas
 * que le serveur n'a pas encore confirmés.
 */
typedef struct {
    uint8_t buttons;   /**< Combinaison de BTN_LEFT, BTN_RIGHT, BTN_JUMP, BTN_USE_CARD et BTN_DOWN. */
    uint16_t target_x; /**< Abscisse visée dans le monde, pour la carte Météore. */
    uint16_t target_y; /**< Ordonnée visée dans le monde ; (0, 0) signifie « aucune cible ». */
} PlayerInput;

/**
 * @brief État d'un joueur.
 *
 * Les positions sont celles du coin supérieur gauche, en pixels ; les vitesses
 * sont en pixels par seconde ; les durées sont en pas de simulation.
 */
typedef struct {
    float x;               /**< Position horizontale. */
    float y;               /**< Position verticale. */
    float vx;              /**< Vitesse horizontale. */
    float vy;              /**< Vitesse verticale (négative vers le haut). */
    uint8_t score;         /**< Nombre de gemmes, au plus TARGET_SCORE. */
    uint8_t card_id;       /**< Carte en main (CARD_NONE si aucune). */
    uint8_t status_flags;  /**< Effets en cours, combinaison de STATUS_*. */
    uint8_t on_ground;     /**< 1 si le joueur repose sur le sol, une passerelle ou l'adversaire. */
    uint16_t t_survoltage;     /**< Pas restants de survoltage. */
    uint16_t t_brouillage;     /**< Pas restants d'inversion des commandes. */
    uint16_t t_brouillage_warn; /**< Pas restants avant le début de l'inversion. */
    uint16_t t_stun;           /**< Pas restants d'étourdissement. */
    uint16_t kb_cd;            /**< Pas restants avant qu'un nouveau coup de survoltage soit possible. */
    int8_t standing_on;    /**< Index du joueur sur la tête duquel on se tient, -1 si aucun. */
    int8_t facing;         /**< Direction du regard : -1 à gauche, 1 à droite. */
} PlayerState;

/** @brief Projectile horizontal tiré par la carte Onde de choc. */
typedef struct {
    float x;           /**< Position horizontale du coin supérieur gauche. */
    float y;           /**< Position verticale du coin supérieur gauche. */
    float vx;          /**< Vitesse horizontale, signe inclus. */
    uint16_t life;     /**< Pas restants avant disparition. */
    uint8_t active;    /**< 1 si le projectile existe, 0 si l'emplacement est libre. */
    uint8_t bounces;   /**< Nombre de rebonds effectués ; le projectile disparaît après le premier. */
    int8_t owner;      /**< Index du joueur tireur. */
} Projectile;

/**
 * @brief Zone d'impact de la carte Frappe Météore.
 *
 * La zone est d'abord annoncée (alerte d'une seconde), puis explose et fait
 * perdre deux gemmes aux joueurs situés dans le rayon.
 */
typedef struct {
    float x;        /**< Abscisse du point d'impact. */
    float y;        /**< Ordonnée du dessus du sol, au point d'impact. */
    uint16_t timer; /**< Pas restants dans l'état courant. */
    uint8_t state;  /**< 0 : libre, 1 : alerte, 2 : explosion. */
    int8_t owner;   /**< Index du joueur à l'origine de la frappe. */
} Zone;

/** @brief Gemme ou carte présente sur la carte. */
typedef struct {
    float x;               /**< Position horizontale du coin supérieur gauche. */
    float y;               /**< Position verticale du coin supérieur gauche. */
    float vx;              /**< Vitesse horizontale (gemme éjectée uniquement). */
    float vy;              /**< Vitesse verticale (gemme éjectée uniquement). */
    uint8_t type;          /**< Nature du collectible (COLLECTIBLE_GEM ou COLLECTIBLE_CARD). */
    uint8_t state;         /**< État du collectible (COLLECTIBLE_* de CollectibleState). */
    uint16_t pickup_timer; /**< Pas restants avant ramassage possible. */
    int8_t spawn_index;    /**< Point d'apparition d'origine, -1 si le collectible a été éjecté par un joueur. */
} Collectible;

/**
 * @brief État complet d'une partie.
 *
 * C'est la seule source de vérité de la simulation : le serveur le fait
 * évoluer et en envoie une copie aux clients à chaque instantané.
 */
typedef struct {
    uint32_t tick;        /**< Nombre de pas de simulation effectués depuis le début de la partie. */
    uint32_t rng_state;   /**< État du générateur aléatoire ; ne modifier que depuis physics.c. */
    uint8_t phase;        /**< Phase de la partie (GamePhase). */
    int8_t winner;        /**< Index du gagnant, -1 tant qu'il n'y en a pas. */
    uint16_t spawn_timer; /**< Pas restants avant la prochaine apparition d'un collectible. */
    TileMap map;
    PlayerState players[MAX_PLAYERS];
    Collectible collectibles[MAX_COLLECTIBLES];
    Projectile projectiles[MAX_PROJECTILES];
    Zone zones[MAX_ZONES];
} GameState;

#endif