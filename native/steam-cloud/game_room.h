// Keeps game.dll off the 4 GB boundaries of the address space (game_room.c). Started from the stand-in's DllMain.
#pragma once

// Holds memory at the boundaries until game.dll is mapped.
void GameRoomStart(void);
