#include "ghost_test_support.h"

#include "bridge/engine_bridge.h"
#include "private_member.h"

#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		using ghost::Ghost;
		using ghost::sample_t;

		bool Ghost::*           g_ready{ };
		std::vector< sample_t > Ghost::* g_samples{ };
		ghost::ghost_header_t Ghost::* g_header{ };
		std::vector< sample_t > Ghost::* g_recorded{ };
		bool Ghost::* g_shown{ };
		sample_t Ghost::* g_at{ };
		WorldDraw* Ghost::* g_draw{ };
		void ( Ghost::*g_take_loaded )( ){ };

		// its jobs are of a type of its own.
		template < auto jobs, auto mutex >
		struct ghost_jobs_t {
			friend bool idle( Ghost& ghost ) {
				const std::lock_guard lock{ ghost.*mutex };
				return ( ghost.*jobs ).empty( );
			}
		};

		template struct ghost_jobs_t< &Ghost::m_jobs, &Ghost::m_mutex >;

		bool idle( Ghost& ghost );
	}

	template struct private_member_t< g_ready, &Ghost::m_ghost_ready >;
	template struct private_member_t< g_samples, &Ghost::m_ghost >;
	template struct private_member_t< g_header, &Ghost::m_ghost_header >;
	template struct private_member_t< g_recorded, &Ghost::m_record >;
	template struct private_member_t< g_shown, &Ghost::m_shown >;
	template struct private_member_t< g_at, &Ghost::m_at >;
	template struct private_member_t< g_draw, &Ghost::m_draw >;
	template struct private_member_t< g_take_loaded, &Ghost::take_loaded >;

	ghost_contents_t contents( const Ghost& ghost ) {
		return { ghost.*g_ready,
		         ( ghost.*g_samples ).size( ),
		         ghost.*g_header,
		         ( ghost.*g_recorded ).size( ),
		         ghost.*g_shown,
		         ( ghost.*g_at ).m_position };
	}

	bool start_ghost( TestClient& client, bool on ) {
		client.client( ).features( )[ static_cast< std::size_t >( Ghost::which( ) ) ] = on ? 1 : 0;

		if( !client.start< Ghost >( ) )
			return false;

		client.get< Ghost >( ).*g_draw = &client.client( ).game( ).world_draw( );
		return true;
	}

	void switch_ghost( TestClient& client, bool on ) {
		client.client( ).features( )[ static_cast< std::size_t >( Ghost::which( ) ) ] = on ? 1 : 0;
		client.client( ).apply_enabled_state( );
	}

	void settle( Ghost& ghost ) {
		while( !idle( ghost ) )
			std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );

		( ghost.*g_take_loaded )( );
	}
}
