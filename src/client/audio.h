#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>

/**
 * @file audio.h
 * @brief Sons du jeu : bruitages, musique et effets sonores calculés.
 *
 * Le son utilise l'interface audio intégrée à SDL3. Les navigateurs interdisant
 * de jouer du son avant une action de l'utilisateur, le périphérique audio
 * n'est ouvert qu'au premier clic ou au premier appui sur une touche : tant
 * qu'il n'est pas ouvert, les demandes de son restent sans effet, à l'exception
 * de la musique, qui démarre à l'ouverture.
 *
 * Les fichiers sont au format WAV, 16 bits, mono, 22050 Hz.
 */

/**
 * @brief Met en route le son.
 *
 * Initialise l'audio de SDL et ouvre le périphérique de lecture. Sans effet si
 * le son est déjà en route. En cas d'échec, une nouvelle tentative a lieu à
 * l'appel suivant. À appeler lors d'une action de l'utilisateur.
 */
void audio_try_init(void);

/**
 * @brief Indique si le son est en route.
 * @return true si le périphérique audio est ouvert, false sinon.
 */
bool audio_ready(void);

/**
 * @brief Charge en mémoire les bruitages et les musiques du dossier assets/sounds.
 *
 * Ne lit aucun son et n'ouvre pas le périphérique audio. Un fichier manquant ou
 * illisible est signalé dans le journal.
 */
void audio_load_all(void);

/**
 * @brief Joue un bruitage chargé depuis un fichier.
 *
 * Les noms disponibles sont "pickup", "jump", "hit", "explosion", "click" et
 * "win". Sans effet si le son n'est pas en route ou si le nom est inconnu.
 *
 * @param name Nom du fichier, sans répertoire ni extension (par exemple "pickup").
 */
void audio_play(const char *name);

/**
 * @brief Joue un balayage de fréquence dont le volume diminue jusqu'à la fin.
 *
 * Le son est calculé au moment de l'appel ; il sert au lancement d'un
 * projectile et au survoltage. Sans effet si le son n'est pas en route.
 *
 * @param f0 Fréquence de départ, en hertz.
 * @param f1 Fréquence d'arrivée, en hertz.
 * @param dur_s Durée, en secondes.
 */
void audio_play_sweep(float f0, float f1, float dur_s);

/**
 * @brief Joue le sifflement d'une météore : la fréquence et le volume montent jusqu'à l'impact.
 *
 * Sans effet si le son n'est pas en route.
 *
 * @param f0 Fréquence de départ, en hertz.
 * @param f1 Fréquence d'arrivée, en hertz.
 * @param dur_s Durée, en secondes.
 */
void audio_play_whistle(float f0, float f1, float dur_s);

/**
 * @brief Joue un souffle de neige d'écran, utilisé pour le brouillage.
 *
 * Sans effet si le son n'est pas en route.
 *
 * @param dur_s Durée, en secondes.
 * @param rising 1 pour un volume croissant, 0 pour un volume décroissant.
 */
void audio_play_static(float dur_s, int rising);

/**
 * @brief Lance une musique en boucle, avec un fondu à l'ouverture du son.
 *
 * Les pistes disponibles sont "music", jouée pendant les parties, et
 * "music_muffled", sa version étouffée, jouée hors jeu. Sans effet si le nom
 * est inconnu ou si cette piste est déjà en lecture.
 *
 * @param name Nom du fichier, sans répertoire ni extension.
 */
void audio_music(const char *name);

/** @brief Arrête la musique. */
void audio_music_stop(void);

#endif
