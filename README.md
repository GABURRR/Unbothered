# Unbothered
School project multiplayer game made in C with SDL3 and Emscripten to compile it for web browsers. This was made using generative AI.

cmake -B build-native
cmake --build build-native

emcmake cmake -B build-web
cmake --build build-web
emrun --port 8080 build-web/

http://localhost:8080/game_client.html