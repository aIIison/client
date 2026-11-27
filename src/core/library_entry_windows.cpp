#include <Windows.h>

// the real start-up (Client::install_features) arrives with task 0.3; until
// then the library only has to load and unload cleanly.
BOOL WINAPI DllMain( HINSTANCE instance, DWORD reason, LPVOID reserved ) {
	static_cast< void >( reserved );
	if( reason == DLL_PROCESS_ATTACH )
		DisableThreadLibraryCalls( instance );

	return TRUE;
}
