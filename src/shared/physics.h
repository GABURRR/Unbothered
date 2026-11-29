#ifndef PHYSICS_H
#define PHYSICS_H

#include "game_state.h"

void physics_init(GameState *state);
void physics_step(GameState *state, const PlayerInput inputs[MAX_PLAYERS], float dt);
void physics_eject_gems(GameState *state, int player_idx, int count);

#endif