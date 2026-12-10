# Unbothered
School project multiplayer game made in C with SDL3 and Emscripten to compile it for web browsers. This was made using generative AI.

cmake -B build-native
cmake --build build-native

emcmake cmake -B build-web
cmake --build build-web
emrun --port 8080 build-web/

node server\server.js

python -m http.server 8080 -d build-web

http://localhost:8080/game_client.html?create=1

http://localhost:8080/game_client.html?code=xxxx

## Jouer depuis le menu (sans paramètre d'URL)

Les liens ci-dessus fonctionnent toujours, mais le jeu a désormais un menu :

- Onglet A : ouvrir http://localhost:8080/game_client.html et choisir « CREER UN SALON ». Un code à 4 caractères s'affiche (il apparaît aussi dans le titre de l'onglet).
- Onglet B : même page, « REJOINDRE UN SALON », saisir le code puis appuyer sur Entrée.
- La partie commence après un compte à rebours de 3 secondes. En fin de partie, « REJOUER » lance une revanche et « QUITTER » ramène au menu.
- « JOUER EN LOCAL » lance une partie à deux sur le même clavier, sans serveur.

La première installation du serveur demande `cd server` puis `npm install`.

Pour jouer à distance, publier le port 8090 avec un tunnel (Playit.gg, Ngrok) et ouvrir la page avec `?host=adresse-du-tunnel`.

## Commandes

| Action | Joueur 1 | Joueur 2 (mode local uniquement) |
| --- | --- | --- |
| Se déplacer | Q et D (ou flèches) | flèches |
| Sauter | Espace (ou Z) | flèche haut |
| Descendre d'une passerelle | S (ou flèche bas) | flèche bas |
| Utiliser la carte en main | clic sur la cassette à gauche de la télé (ou E) | Maj droite |

## Organisation du code

- `src/shared/` : simulation (physique, carte, gemmes, compétences). Aucune dépendance SDL ; compilée aussi dans `physics_wasm` pour le serveur.
- `src/client/main.c` : boucle SDL, entrées, caméra, callbacks réseau.
- `src/client/ui.c` : états de l'interface (titre, salon, jeu, fin de partie) et cadre « télé cathodique ».
- `src/client/render.c` : rendu du monde, de la mini-map, du HUD et des effets visuels.
- `src/client/network.c` : WebSocket et décodage des instantanés serveur.
- `src/client/audio.c`, `font.c`, `assets.c` : sons, police bitmap, accès aux fichiers.
- `src/client/shell.html` : page hôte de la version navigateur.
- `server/` : serveur autoritaire Node.js (`server.js`, `game_room.js`) et son test (`server/test_client.js`).
- `assets/images/*.bmp` : sprites (le magenta est transparent). `assets/sounds/*.wav` : bruitages et musique.

Les sprites et les sons peuvent être remplacés par d'autres fichiers de mêmes noms et formats : une modification d'un fichier de `assets/` relance automatiquement le build web.