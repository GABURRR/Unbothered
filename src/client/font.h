#ifndef FONT_H
#define FONT_H

#include <SDL3/SDL.h>

/**
 * @file font.h
 * @brief Affichage de texte avec une police bitmap dessinée pixel par pixel.
 *
 * La police est définie dans font_data.h : chaque caractère tient dans une
 * grille de 5 par 7 pixels. Les lettres minuscules sont affichées comme des
 * majuscules ; les caractères absents de la police (notamment les lettres
 * accentuées) sont remplacés par un espace.
 */

/**
 * @brief Dessine un texte.
 *
 * @param r Moteur de rendu.
 * @param x Abscisse du coin supérieur gauche du texte.
 * @param y Ordonnée du coin supérieur gauche du texte.
 * @param scale Grossissement, d'au moins 1 : 1 donne des caractères de 5 par 7
 *             pixels, 2 des caractères de 10 par 14, et ainsi de suite.
 * @param cr Composante rouge de la couleur (0 à 255).
 * @param cg Composante verte de la couleur (0 à 255).
 * @param cb Composante bleue de la couleur (0 à 255).
 * @param text Texte à dessiner, terminé par un zéro.
 */
void draw_text(SDL_Renderer *r, float x, float y, int scale,
               uint8_t cr, uint8_t cg, uint8_t cb, const char *text);

/**
 * @brief Donne la largeur occupée par un texte.
 * @param scale Grossissement, identique à celui de draw_text().
 * @param text Texte à mesurer.
 * @return Largeur en pixels : 6 pixels par caractère, moins l'espace qui suit le dernier.
 */
int text_width(int scale, const char *text);

/**
 * @brief Dessine un texte centré horizontalement autour d'un point.
 *
 * Les paramètres ont le même sens que ceux de draw_text() ; @p cx remplace
 * l'abscisse du coin.
 *
 * @param r Moteur de rendu.
 * @param cx Abscisse du centre du texte.
 * @param y Ordonnée du coin supérieur gauche du texte.
 * @param scale Grossissement.
 * @param cr Composante rouge de la couleur.
 * @param cg Composante verte de la couleur.
 * @param cb Composante bleue de la couleur.
 * @param text Texte à dessiner.
 */
void draw_text_centered(SDL_Renderer *r, float cx, float y, int scale,
                        uint8_t cr, uint8_t cg, uint8_t cb, const char *text);

#endif
