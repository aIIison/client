#include "version.h"

#include <cstdio>

// the sandbox window and RmlUi host arrive with task 1.2.
int main( ) {
	std::printf( "ui_sandbox %s: nothing to show yet\n", p2sr::version( ) );
	return 0;
}
