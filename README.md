# Unbothered

Jeu de plateforme en duel, réalisé comme projet scolaire en C avec SDL3. Le même code se compile en programme natif et en version navigateur (WebAssembly, via Emscripten). Le mode en ligne oppose deux joueurs dans une salle privée, servis par un serveur Node.js. Ce projet a été réalisé à l'aide d'IA générative.

Le premier joueur à ramasser 10 gemmes gagne. Des cartes de compétence apparaissent sur la carte : Survoltage, Brouillage, Onde de choc et Frappe Météore.

## Prérequis

| Outil | Rôle | Version utilisée |
| --- | --- | --- |
| CMake | Compilation | 3.24 ou plus |
| Visual Studio (compilateur C) | Version native | 2022 |
| Emscripten SDK (`emcc`, `emcmake`) | Version navigateur | 7.0.1 |
| Node.js | Serveur de jeu | 22.11 |

La bibliothèque SDL3 n'est pas incluse dans le dépôt : voir la section suivante.

## Récupérer SDL3

Le projet compile SDL3 depuis le dossier `vendored/SDL`, qui est ignoré par git. Après un clonage, il faut donc y placer les sources de SDL3 :

```powershell
git clone https://github.com/libsdl-org/SDL vendored/SDL
```

La copie utilisée pour développer le projet provient de la branche `main`, au commit `3ebae2a70` (25 novembre 2026), qui se présente comme la version 3.5.0. Pour retrouver exactement cette copie :

```powershell
git -C vendored/SDL checkout 3ebae2a70
```

Une version plus récente de la branche `main` peut comporter des changements incompatibles.

## Compiler

Les deux versions se compilent dans des dossiers séparés. Les commandes se lancent depuis la racine du projet.

### Version native

```powershell
cmake -B build-native
cmake --build build-native
```

L'exécutable est `build-native\Debug\game_client.exe`. Dans cette version, le jeu ne se connecte pas à un serveur : seul le mode local à deux joueurs sur le même clavier fonctionne.

### Version navigateur

Les commandes Emscripten doivent être disponibles dans le terminal (sous Windows, dans un « Emscripten Command Prompt », ou après avoir exécuté `emsdk_env.ps1`).

```powershell
emcmake cmake -B build-web
cmake --build build-web
```

Le dossier `build-web` contient alors les fichiers à servir (`game_client.html`, `game_client.js`, `game_client.wasm`, `game_client.data`) ainsi que `physics_wasm.js` et `physics_wasm.wasm`, utilisés par le serveur de jeu.

Toute modification d'un fichier de `assets/` ou de `src/client/shell.html` est prise en compte au prochain `cmake --build build-web`.

## Lancer une partie

### En local (deux joueurs sur le même clavier)

Avec la version native :

```powershell
build-native\Debug\game_client.exe
```

Avec la version navigateur, choisir « JOUER EN LOCAL » dans le menu. Aucun serveur n'est nécessaire.

### En ligne (deux navigateurs)

La version navigateur doit être compilée : le serveur de jeu utilise `build-web/physics_wasm.js` et sert lui-même les pages du jeu.

Première utilisation uniquement, installer la dépendance du serveur :

```powershell
cd server
npm install
cd ..
```

Lancer ensuite le serveur de jeu, depuis la racine du projet :

```powershell
node server\server.js
```

Puis, dans deux onglets ou deux navigateurs :

1. Onglet A : ouvrir `http://localhost:8090` et choisir « CREER UN SALON ». Un code à 4 caractères s'affiche ; on le retrouve aussi dans le titre de l'onglet.
2. Onglet B : ouvrir la même adresse, choisir « REJOINDRE UN SALON », saisir ce code puis appuyer sur Entrée.

La partie démarre après un compte à rebours de 3 secondes. En fin de partie, « REJOUER » lance une revanche et « QUITTER » revient au menu.

Par défaut, le serveur n'est accessible que depuis sa propre machine. Pour jouer entre deux machines d'un même réseau local (Wi-Fi partagé, par exemple), il faut l'y autoriser et utiliser l'adresse locale de la machine qui héberge :

```powershell
$env:HOST = "0.0.0.0"
node server\server.js
```

Les autres machines ouvrent alors `http://ADRESSE_LOCALE:8090`, où `ADRESSE_LOCALE` est l'adresse IP de la machine qui héberge (par exemple `192.168.1.20`). Windows demande à la première fois l'autorisation de rendre Node accessible sur le réseau : il faut l'accepter.

Il est aussi possible de passer par l'adresse de la page :

- `game_client.html?create=1` crée un salon ;
- `game_client.html?code=XXXX` rejoint le salon `XXXX` ;
- `host=adresse:port` impose l'adresse du serveur de jeu (connexion non chiffrée, pour un réseau local).

Exemple : `http://localhost:8090/game_client.html?code=K7QD&host=localhost:8090`.

### Jouer à distance (par Internet)

Le script `jouer_en_ligne.ps1` rend le jeu accessible depuis Internet, avec votre PC comme serveur :

1. il lance le serveur de jeu ;
2. il ouvre un tunnel Cloudflare, qui donne une adresse publique en HTTPS ;
3. il affiche le lien à envoyer à l'autre joueur, le copie dans le presse-papiers et l'ouvre dans votre navigateur.

La première utilisation télécharge l'outil Cloudflare (`cloudflared`, environ 55 Mo) dans le dossier `tools/`, après avoir vérifié son empreinte SHA-256.

```powershell
.\jouer_en_ligne.ps1
```

Un double-clic sur `jouer_en_ligne.cmd` fait la même chose. L'autre joueur ouvre le lien, choisit « REJOINDRE UN SALON » et saisit le code affiché chez vous.

À savoir :

- le lien change à chaque lancement et cesse de fonctionner dès que le script est arrêté (touche Entrée dans sa fenêtre) ;
- toute personne qui possède le lien peut ouvrir la page du jeu ;
- votre PC doit rester allumé et ne pas se mettre en veille pendant la partie ;
- l'adresse peut mettre une à deux minutes à devenir accessible après l'ouverture du tunnel.

Ce mode de tunnel, appelé « Quick Tunnel », est proposé gratuitement par Cloudflare sans compte, pour des usages de test et sans garantie de disponibilité.

Après une recompilation, rechargez la page avec Ctrl+F5 pour ne pas conserver l'ancienne version.

## Commandes

| Action | Joueur 1 | Joueur 2 (mode local uniquement) |
| --- | --- | --- |
| Se déplacer | Q et D (ou flèches) | Flèches |
| Sauter | Espace (ou Z) | Flèche haut |
| Descendre d'une passerelle | S (ou flèche bas) | Flèche bas |
| Utiliser la carte en main | Clic sur la cassette, à gauche de la télé (ou E) | Maj droite |

En mode en ligne, les commandes des deux colonnes pilotent le joueur local. Avec la carte Frappe Météore, la mini-map agrandie s'ouvre : un clic sur celle-ci choisit le point d'impact.

## Tester le serveur

Deux tests vérifient le serveur sans navigateur. Le serveur doit tourner (`node server\server.js`) :

```powershell
node server\test_client.js
node server\test_pages.js
```

Le premier crée un salon, y associe deux clients, envoie des commandes et vérifie les états du jeu reçus. Le second vérifie que les pages du jeu sont correctement servies.

Chaque test affiche une ligne `PASS` ou `FAIL` par vérification, puis un bilan final.

## Organisation du projet

```
CMakeLists.txt       Compilation des deux versions et de physics_wasm
jouer_en_ligne.ps1   Rend le jeu jouable depuis Internet (serveur + tunnel Cloudflare)
jouer_en_ligne.cmd   Même chose, par double-clic
tools/               Outil Cloudflare téléchargé par le script (ignoré par git)
assets/
  images/            Sprites au format BMP (la couleur magenta est transparente)
  sounds/            Bruitages et musiques au format WAV
server/
  server.js          Serveur de jeu : pages du jeu, connexion WebSocket, salons
  game_room.js       Une salle de jeu et sa simulation
  test_client.js     Test des salons et de la simulation
  test_pages.js      Test du service de pages
src/
  shared/            Simulation du jeu, sans dépendance à SDL
    game_state.h     Constantes de jeu et structures d'état
    physics.c        Règles : déplacement, collisions, gemmes, compétences
    map.c            Carte en tuiles et points d'apparition
    wasm_bridge.c    Liaison avec le serveur Node.js et format des instantanés
  client/
    main.c           Boucle de jeu, commandes, caméra, connexion au serveur
    ui.c             Écrans de l'interface et cadre « télé cathodique »
    render.c         Dessin du monde, de la mini-map et du HUD
    network.c        Connexion WebSocket et décodage des instantanés
    audio.c          Sons et musique
    font.c           Affichage du texte
    assets.c         Recherche des fichiers de ressources
    shell.html       Page hôte de la version navigateur
```

Le serveur fait autorité : il fait évoluer la partie grâce à la simulation compilée en WebAssembly (`physics_wasm`), et envoie régulièrement son état aux clients. Ceux-ci affichent l'adversaire à partir de ces états, tout en anticipant le mouvement du joueur local pour qu'il réagisse sans attendre le serveur. Le format des échanges est décrit dans `src/shared/wasm_bridge.h` et en tête de `server/game_room.js`.

## Remplacer les images et les sons

Les fichiers de `assets/` peuvent être remplacés, à condition de garder les mêmes noms et formats :

- images : BMP 24 bits, couleur magenta (rouge 255, vert 0, bleu 255) transparente ;
- sons : WAV 16 bits, mono, 22050 Hz.

## Documentation du code

Les en-têtes (`.h`) sont commentés au format Doxygen : rôle de chaque fonction, paramètres et valeur de retour.

Pour générer une documentation HTML, il faut Doxygen. À la racine du projet :

```powershell
doxygen -g Doxyfile
```

Ouvrir ensuite `Doxyfile` et remplacer la ligne `INPUT = ` par `INPUT = src`, puis exécuter `doxygen Doxyfile`. La documentation est écrite dans le dossier `html`.
