#include "run_id.h"

#include <cstddef>
#include <random>

namespace p2sr {
	run_id_t new_run_id( ) {
		run_id_t id{ };

		// the system's own random numbers: two players' ids must never meet.
		std::random_device source;

		while( id == run_id_t{ } ) {
			for( std::uint8_t& byte : id )
				byte = static_cast< std::uint8_t >( source( ) & 0xff );
		}

		return id;
	}
}
