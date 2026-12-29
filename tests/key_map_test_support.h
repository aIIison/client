#pragma once

#include "settings/settings_keys.h"

#include <cstdint>
#include <cstdio>

// what the tests of the key map and of its screen share.
namespace p2sr::tests {
	inline std::int32_t key( const char* name ) {
		return settings::key_named( name );
	}

	// says which check failed.
	struct named_checks_t {
		bool m_passed{ true };

		void operator( )( bool passed, const char* what ) {
			if( !passed )
				std::printf( "\n  %s\n", what );

			m_passed = m_passed && passed;
		}
	};
}
