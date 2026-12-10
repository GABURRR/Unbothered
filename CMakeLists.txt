cmake_minimum_required(VERSION 3.24)
project(Unbothered LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# --- 1. Options de SDL3 vendored ---
# Liaison statique : évite de gérer des .dll/.so en natif et requis pour le Web
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)

add_subdirectory(vendored/SDL EXCLUDE_FROM_ALL)

# --- 2. Listes des fichiers sources ---
set(SHARED_SOURCES
    src/shared/physics.c
    src/shared/map.c
)

set(CLIENT_SOURCES
    src/client/main.c
    src/client/network.c
    src/client/render.c
    src/client/ui.c
    src/client/font.c
    src/client/audio.c
    src/client/assets.c
    ${SHARED_SOURCES}
)

# --- 3. Cible principale : le Client (Natif + Navigateur) ---
add_executable(game_client ${CLIENT_SOURCES})
target_include_directories(game_client PRIVATE src)
target_link_libraries(game_client PRIVATE SDL3::SDL3)

# --- 4. Spécificités WebAssembly (Emscripten) ---
if(EMSCRIPTEN)
    # Génère game_client.html + .js + .wasm prêts à ouvrir dans un navigateur
    set_target_properties(game_client PROPERTIES SUFFIX ".html")
    target_link_options(game_client PRIVATE
        "-lwebsocket.js"
        "-sALLOW_MEMORY_GROWTH=1"
        # deux éléments de liste : emcc attend "--preload-file" et le chemin séparément.
        # "source@destination" fixe le chemin dans le système de fichiers virtuel (/assets),
        # sinon un chemin absolu serait recréé tel quel depuis la racine.
        "--preload-file" "${CMAKE_SOURCE_DIR}/assets@/assets"
        # page hôte personnalisée (à la place de la coquille par défaut d'Emscripten)
        "--shell-file" "${CMAKE_SOURCE_DIR}/src/client/shell.html"
    )

    # La page hôte et les assets sont des entrées de l'étape de lien : les
    # modifier doit relancer la génération de game_client.html et de game_client.data.
    file(GLOB_RECURSE GAME_ASSET_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/assets/*)
    set_property(TARGET game_client APPEND PROPERTY LINK_DEPENDS
        "${CMAKE_SOURCE_DIR}/src/client/shell.html;${GAME_ASSET_FILES}")

    # Deuxième cible : le noyau physique pur pour le serveur Node.js
    # Ne lie PAS SDL3 : garantit que src/shared reste 100 % indépendant
    add_executable(physics_wasm ${SHARED_SOURCES} src/shared/wasm_bridge.c)
    target_include_directories(physics_wasm PRIVATE src)
    target_link_options(physics_wasm PRIVATE
        "--no-entry"
        "-sMODULARIZE=1"
        "-sEXPORT_NAME=createPhysicsModule"
        "-sEXPORTED_FUNCTIONS=['_physics_init','_physics_step','_physics_eject_gems','_wasm_gamestate_size','_wasm_get_gamestate','_wasm_get_inputs','_wasm_reset_game','_wasm_step','_wasm_set_input','_wasm_get_snapshot_buffer','_wasm_pack_snapshot','_malloc','_free']"
        "-sEXPORTED_RUNTIME_METHODS=['HEAPU8']"
    )
endif()