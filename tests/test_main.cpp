#include "version.h"

#include <cstdio>
#include <cstring>

namespace {
	// the version string comes from CMake and is never empty.
	bool test_version( ) {
		const char* value = p2sr::version( );
		if( !value || !value[ 0 ] )
			return false;

		return std::strchr( value, '.' ) != nullptr;
	}
}

// task 0.5 splits this into one table per area.
int main( ) {
	struct test_t {
		const char* m_name;
		bool ( *m_run )( );
	};
	constexpr test_t tests[]{
	    { "version", test_version },
	};

	bool passed = true;
	for( const test_t& test : tests ) {
		const bool ok = test.m_run( );
		std::printf( "%s=%s ", test.m_name, ok ? "ok" : "FAIL" );
		passed = passed && ok;
	}
	std::printf( "\n" );

	return passed ? 0 : 1;
}
