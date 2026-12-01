#include "headers/std.h"
#include "raylib.h" 
#include "headers/Game.h"
#include "scenes/api/EndStartLoader.h"
#include "scenes/menu/EnterToPlay.h"
#include "core/Crash.h"
 
int main() { 
	Crash_Install();
	RayGame_Start("Funkin'Cengine");
	AllScenes_StartGame();
	EnterToPlay_SetScene();

	RayGame_GameLoop();
	AllScenes_DestroyGame();
	RayGame_Destroy();

	return 0;
}
