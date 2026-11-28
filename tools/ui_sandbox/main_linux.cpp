#include "version.h"

#include <cstdio>

// the Linux sandbox needs an SDL2 window and DXVK-native; it arrives with the
// Linux half of task 1.2 (#7). the Windows sandbox is in main_windows.cpp.
int main( ) {
	std::printf( "ui_sandbox %s: not available on Linux yet\n", p2sr::version( ) );
	return 0;
}
