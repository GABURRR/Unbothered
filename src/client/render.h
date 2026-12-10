#ifndef RENDER_H
#define RENDER_H

#include "client/app.h"

/**
 * @file render.h
 * @brief Rendu du jeu : monde, mini-map, HUD, effets et textures.
 *
 * Tous les dessins se font dans la zone de rendu décrite par AppState
 * (champs view_*). L'appelant est responsable du rectangle de découpe :
 * rien n'est dessiné en dehors de la zone.
 */

/**
 * @brief Bornne une valeur entre deux limites.
 * @param v Valeur à borner.
 * @param min_v Borne inférieure.
 * @param max_v Borne supérieure.
 * @return v si elle est comprise entre les limites, sinon la limite dépassée.
 */
float clampf(float v, float min_v, float max_v);

/**
 * @brief Charge en mémoire les textures des sprites (dossier assets/images).
 *
 * Les images sont lues au format BMP, la couleur magenta étant transparente, et
 * agrandies sans lissage pour conserver l'aspect pixel art.
 *
 * Une image introuvable est signalée dans le journal ; le jeu dessine alors
 * des formes simples à la place.
 *
 * @param r Moteur de rendu chargé de créer les textures.
 * @return 0.
 */
int render_load_textures(SDL_Renderer *r);

/** @brief Libère toutes les textures chargées. À appeler avant de détruire le moteur de rendu. */
void render_free_textures(void);

/**
 * @brief Donne la texture de l'icône d'une carte de compétence.
 * @param card_id Carte (CARD_SURVOLTAGE, CARD_BROUILLAGE, CARD_ONDE_CHOC ou CARD_METEORE).
 * @return Texture de l'icône, ou NULL si la carte n'existe pas ou si son image n'a pas pu être chargée.
 */
SDL_Texture *render_tex_icon(uint8_t card_id);

/**
 * @brief Donne la texture du curseur en forme de main.
 * @param grab 0 pour la main qui pointe, toute autre valeur pour la main agrippante.
 * @return Texture du curseur, ou NULL si l'image n'a pas pu être chargée.
 */
SDL_Texture *render_tex_hand(int grab);

/**
 * @brief Donne la position affichée d'un collectible.
 *
 * En ligne, la position est interpolée entre les deux derniers instantanés du
 * serveur ; sinon elle vient directement de la simulation locale.
 *
 * @param st État de l'application.
 * @param i Index du collectible (0 à MAX_COLLECTIBLES - 1).
 * @param x Reçoit l'abscisse, en pixels monde.
 * @param y Reçoit l'ordonnée, en pixels monde.
 * @param type Reçoit la nature du collectible (COLLECTIBLE_GEM ou COLLECTIBLE_CARD).
 * @param cstate Reçoit l'état du collectible ; COLLECTIBLE_INACTIVE s'il n'existe pas.
 * @param timer Reçoit le nombre de pas restants avant ramassage possible.
 */
void render_collectible(const AppState *st, int i, float *x, float *y,
                        uint8_t *type, uint8_t *cstate, uint16_t *timer);

/**
 * @brief Donne la position affichée d'un joueur.
 *
 * En ligne, seul l'adversaire est interpolé entre deux instantanés : le joueur
 * local vient de la prédiction, pour rester réactif aux commandes.
 *
 * @param st État de l'application.
 * @param i Index du joueur (0 ou 1).
 * @param x Reçoit l'abscisse, en pixels monde.
 * @param y Reçoit l'ordonnée, en pixels monde.
 * @param facing Reçoit la direction du regard (-1 à gauche, 1 à droite).
 * @param score Reçoit le nombre de gemmes.
 * @param card_id Reçoit la carte en main.
 * @param status_flags Reçoit les effets en cours (combinaison de STATUS_*).
 */
void render_player(const AppState *st, int i, float *x, float *y,
                   int8_t *facing, uint8_t *score, uint8_t *card_id,
                   uint8_t *status_flags);

/**
 * @brief Donne la couleur représentant une carte.
 * @param card_id Carte, ou CARD_NONE.
 * @param r Reçoit la composante rouge (0 à 255).
 * @param g Reçoit la composante verte (0 à 255).
 * @param b Reçoit la composante bleue (0 à 255).
 */
void card_color(uint8_t card_id, uint8_t *r, uint8_t *g, uint8_t *b);

/**
 * @brief Donne le rectangle de la mini-map agrandie utilisée pour cibler la Frappe Météore.
 *
 * Le rectangle occupe au plus 80 % de la zone de rendu, en conservant les
 * proportions de la carte, et il est centré dessus.
 *
 * @param st État de l'application.
 * @param ox Reçoit l'abscisse du bord gauche.
 * @param oy Reçoit l'ordonnée du bord haut.
 * @param w Reçoit la largeur.
 * @param h Reçoit la hauteur.
 */
void overlay_rect(const AppState *st, float *ox, float *oy, float *w, float *h);

/**
 * @brief Donne la cible de rendu en demi-résolution de l'écran de la télé.
 *
 * La texture est créée au premier appel, puis réutilisée. Elle est agrandie
 * sans lissage, ce qui donne à l'image son aspect pixélisé.
 *
 * @param r Moteur de rendu.
 * @param w Largeur de la cible, en pixels.
 * @param h Hauteur de la cible, en pixels.
 * @return Texture utilisable comme cible de rendu, ou NULL si le moteur de rendu n'en accepte pas.
 */
SDL_Texture *render_tv_target(SDL_Renderer *r, int w, int h);

/** @brief Dessine la carte, les collectibles, les projectiles, les zones d'impact et les joueurs. */
void render_world(const AppState *state);

/** @brief Dessine la mini-map : carte, collectibles, joueurs et cadre de la vue de la caméra. */
void render_minimap(const AppState *state);

/** @brief Dessine le HUD : score de gemmes et carte en main de chaque joueur. */
void render_hud(const AppState *state);

/**
 * @brief Dessine la mini-map agrandie de ciblage de la Frappe Météore.
 *
 * Ne fait rien si le ciblage n'est pas ouvert (champ meteor_targeting à 0).
 */
void render_meteor_overlay(const AppState *state);

/**
 * @brief Dessine les effets visuels subis par le joueur local.
 *
 * Carrés violets pendant le brouillage, teinte orangée et éclairs pendant le
 * survoltage.
 */
void render_effects(const AppState *state);

#endif
