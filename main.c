#include "headers/std.h"
#include "raylib.h" 
#include "headers/Game.h"
#include "scenes/api/EndStartLoader.h"
#include "scenes/menu/MenuState.h"
#include "core/Crash.h"
 
int main() { 
	Crash_Install();
	RayGame_Start("FN/FC");

	Image icon = LoadImage("assets/images/title/logo.png");
	if (icon.data) {
		ImageResize(&icon, 128, 128);
		SetWindowIcon(icon);
		UnloadImage(icon);
	}

	AllScenes_StartGame();
	MenuState_SetScene();

	RayGame_GameLoop();
	AllScenes_DestroyGame();
	RayGame_Destroy();

	return 0;
}
