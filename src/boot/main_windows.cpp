#include <Windows.h>

// the boot sequence (find the game, load the core, call LauncherMain) arrives
// with task 1.1; this stub only proves the executable builds.
int WINAPI wWinMain( HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show ) {
	static_cast< void >( instance );
	static_cast< void >( previous );
	static_cast< void >( command_line );
	static_cast< void >( show );

	return 0;
}
