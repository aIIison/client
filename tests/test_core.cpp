#include "tests.h"
#include "version.h"

#include <cstring>

namespace p2sr::tests {
	namespace {
		// the version string comes from CMake and is never empty.
		bool test_version( ) {
			const char* value = version( );
			if( !value || !value[ 0 ] )
				return false;

			return std::strchr( value, '.' ) != nullptr;
		}

		constexpr test_t tests[]{
		    { "version", test_version },
		};
	}

	test_table_t core_tests( ) noexcept {
		return make_table( tests );
	}
}
