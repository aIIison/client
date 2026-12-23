#include "fixes.h"

#include "client.h"
#include "console.h"

#include <cstdlib>
#include <cstring>

// the fixes' console commands: p2sr_performance, p2sr_loads and the development
// tests.

namespace p2sr {
	namespace {
		// a strict 0 or 1, as p2boost's parse_toggle accepts.
		bool parse_toggle( const sdk::CCommand& command, bool& enabled ) noexcept {
			if( command.ArgC( ) != 2 )
				return false;

			const char* text = command.Arg( 1 );
			if( !text || ( text[ 0 ] != '0' && text[ 0 ] != '1' ) || text[ 1 ] )
				return false;

			enabled = text[ 0 ] == '1';
			return true;
		}
	}

	Fixes* Fixes::running( ) noexcept {
		return m_instance && m_instance->m_installed && !m_instance->m_hooks_removed ? m_instance : nullptr;
	}

	bool Fixes::development_allowed( const char* command ) const {
		return !m_host.m_development || m_host.m_development( *m_host.m_client, command );
	}

	// p2sr_performance, p2boost_enable's global A/B switch: 0 switches every
	// performance row off and remembers the values, 1 brings them back (or the
	// defaults). the rows themselves change, so the run-status badge follows.
	void Fixes::set_performance( bool on ) {
		Client& client = *m_host.m_client;

		if( !on && !m_performance_off ) {
			for( std::size_t index = 0; index < feature_count; ++index )
				m_performance_saved[ index ] = client.feature( static_cast< feature_t >( index ) );

			m_performance_off = true;
		}

		feature_values_t values{ };

		if( on )
			values = m_performance_off ? m_performance_saved : default_features( );

		if( m_host.m_set_performance )
			m_host.m_set_performance( client, values );

		if( on )
			m_performance_off = false;
	}

	void Fixes::performance_command( const sdk::CCommand& command ) {
		Client& client = *m_host.m_client;

		if( command.ArgC( ) == 1 ) {
			bool any{ };

			for( std::size_t index = 0; index < feature_count; ++index )
				any = any || ( performance_row( index ) && client.feature_active( static_cast< feature_t >( index ) ) &&
				               client.feature( static_cast< feature_t >( index ) ) >
				                   settings::row_minimum( static_cast< feature_t >( index ) ) );

			console_print( "[p2sr] performance fixes %s (p2sr_performance 0|1)\n", any ? "on" : "off" );
			return;
		}

		bool on{ };
		if( !parse_toggle( command, on ) ) {
			console_print( "[p2sr] usage: p2sr_performance 0|1\n" );
			return;
		}

		set_performance( on );
		console_print( "[p2sr] performance fixes %s; run status %s\n", on ? "on" : "off",
		               run_status_name( client.run_status( ) ) );
	}

	// p2sr_loads: every kept load, the last one, or mark the start of the
	// next (the load benchmark sends "p2sr_loads mark; restart_level").
	void Fixes::loads_command( const sdk::CCommand& command ) {
		const char* what = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
		if( !std::strcmp( what, "mark" ) ) {
			m_load_trace.mark( load_clock_ms( ), m_state ? m_state->m_tick : -1 );
			return;
		}

		if( !std::strcmp( what, "clear" ) ) {
			m_load_trace.clear( );
			console_print( "[p2sr] loads cleared\n" );

			return;
		}

		const bool        last  = !std::strcmp( what, "last" );
		const std::size_t count = m_load_trace.count( );

		if( what[ 0 ] && !last ) {
			console_print( "[p2sr] usage: p2sr_loads [last|mark|clear]\n" );
			return;
		}

		console_print( "[p2sr] loads finished: %u\n", static_cast< unsigned >( m_load_trace.finished( ) ) );
		const std::size_t first = last && count ? count - 1 : 0;
		for( std::size_t index = first; index < count; ++index ) {
			char line[ 256 ];
			format_load_record( m_load_trace.record( index ), m_load_trace.finished( ) - count + index + 1, line,
			                    sizeof( line ) );
			console_print( "[p2sr] %s\n", line );
		}
	}

	void P2SR_CDECL Fixes::LoadsCommand( const sdk::CCommand& command ) {
		if( Fixes* fixes = running( ) )
			fixes->loads_command( command );
	}

	void P2SR_CDECL Fixes::PerformanceCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( fixes && fixes->m_host.m_client )
			fixes->performance_command( command );
	}

	void P2SR_CDECL Fixes::PacingTestCommand( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		// forcing the pacing is development, refused in Run mode;
		// giving it back works in every mode.
		const double milliseconds = command.ArgC( ) == 2 ? std::atof( command.Arg( 1 ) ) : -1.0;
		if( milliseconds >= 0.0 && milliseconds <= 100.0 &&
		    ( milliseconds == 0.0 || fixes->development_allowed( "p2sr_pacing_test" ) ) )
			fixes->m_frame_limiter.force_pace_interval( milliseconds / 1000.0 );

		console_print( "[p2sr] low_latency pacing forced to %.3f ms; 0 is off (p2sr_pacing_test <0..100 ms>)\n",
		               fixes->m_frame_limiter.forced_pace_interval( ) * 1000.0 );
	}

	void P2SR_CDECL Fixes::LatencyTimingsCommand( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		VulkanLayer& layer = vulkan_layer( );

		if( command.ArgC( ) == 2 &&
		    ( std::strcmp( command.Arg( 1 ), "0" ) == 0 || std::strcmp( command.Arg( 1 ), "1" ) == 0 ) ) {
			layer.collect_timings( command.Arg( 1 )[ 0 ] == '1' );
			console_print( "[p2sr] latency timings %s\n", command.Arg( 1 )[ 0 ] == '1' ? "collecting" : "stopped" );

			return;
		}

		char summary[ 384 ];

		if( layer.timings_summary( summary, sizeof( summary ) ) )
			console_print( "[p2sr] latency timings: %s\n", summary );
		else
			console_print( "[p2sr] latency timings: none (an NVIDIA GPU with the client's Vulkan layer, after "
			               "p2sr_latency_timings 1)\n" );
	}

	void P2SR_CDECL Fixes::CoopSpawnTestCommand( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		// turning it on is development, refused in Run mode; off
		// works in every mode.
		bool on{ };
		if( parse_toggle( command, on ) && ( !on || fixes->development_allowed( "p2sr_coop_spawn_test" ) ) )
			fixes->m_coop_spawn.set_test( on );

		console_print( "[p2sr] coop_spawn_fix test %s (p2sr_coop_spawn_test 0|1)\n",
		               fixes->m_coop_spawn.test( ) ? "on" : "off" );
	}

	void P2SR_CDECL Fixes::AngleDecayTestCommand( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		// development, refused in Run mode. it changes no game state:
		// the angles are the command's own, never the view's.
		if( !fixes->development_allowed( "p2sr_angle_decay_test" ) )
			return;

		const int   passes  = command.ArgC( ) > 1 ? std::atoi( command.Arg( 1 ) ) : 0;
		const float pitch   = command.ArgC( ) > 2 ? static_cast< float >( std::atof( command.Arg( 2 ) ) )
		                                          : angle_decay_test_pitch;
		const float mouse_y = command.ArgC( ) > 3 ? static_cast< float >( std::atof( command.Arg( 3 ) ) ) : 0.0f;
		float       angles[ 3 ]{ pitch, angle_decay_test_yaw, 0.0f };

		if( passes <= 0 || !fixes->m_angle_decay.hold_still( passes, mouse_y, angles ) ) {
			console_print( "[p2sr] angle_decay test: needs a level, a positive pass count and the fixes' signatures "
			               "(p2sr_angle_decay_test <passes> [pitch] [mouse y])\n" );

			return;
		}

		console_print(
		    "[p2sr] angle_decay test: %d passes, mouse y %g, from %.6f %.6f to %.6f %.6f (minor %s, small %s)\n",
		    passes, mouse_y, pitch, angle_decay_test_yaw, angles[ 0 ], angles[ 1 ],
		    fixes->m_angle_decay.minor_enabled( ) ? "on" : "off",
		    fixes->m_angle_decay.small_enabled( ) ? "on" : "off" );
	}
}
