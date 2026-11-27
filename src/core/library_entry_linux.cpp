#include "version.h"

// the real start-up arrives with tasks 0.3 and 1.6, which run it from this
// file's library constructor so the core initialises before the engine loads.
extern "C" __attribute__( ( visibility( "default" ) ) ) const char* p2sr_core_version( ) {
	return p2sr::version( );
}
