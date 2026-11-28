#include "store.h"
#include "tests.h"

#include <string>
#include <type_traits>

namespace p2sr::tests {
	namespace {
		// records are plain data, so the game thread can hand them to the
		// worker by copy; until task 1.4 the stub store never opens and every
		// read is empty.
		bool test_store_stub( ) {
			static_assert( std::is_trivially_copyable_v< attempt_t > );
			static_assert( std::is_trivially_copyable_v< split_t > );
			static_assert( std::is_trivially_copyable_v< chamber_stats_t > );
			static_assert( std::is_trivially_copyable_v< demo_t > );

			Store store;
			if( store.open( "p2sr_test_data" ) || store.opened( ) )
				return false;

			const attempt_t attempt{ "sp_a2_column_blocker", "cm", attempt_result_t::finished, 565, 0, false, false, "" };
			const split_t   split{ "exit", 565 };
			store.record_attempt( attempt, &split, 1 );

			chamber_stats_t stats{ };
			std::int32_t    history[ max_store_history ]{ };
			std::string     body;
			std::int64_t    fetched_at{ };
			return !store.chamber( "sp_a2_column_blocker", "cm", stats ) && store.history( "sp_a2_column_blocker", "cm", history, max_store_history ) == 0 &&
			       !store.cached_response( "map/sp/1", body, fetched_at ) && !store.mod_get( "test", "key", body );
		}

		constexpr test_t tests[]{
		    { "store_stub", test_store_stub },
		};
	}

	test_table_t data_tests( ) noexcept {
		return make_table( tests );
	}
}
