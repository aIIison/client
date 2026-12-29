#include "fixes.h"

#include "client.h"
#include "console.h"

#include <cstdlib>
#include <cstring>

// the fixes' console commands.

namespace p2sr {
	namespace {
		// exactly one argument, and it is 0 or 1.
		bool parse_toggle( const sdk::CCommand& command, bool& enabled ) noexcept {
			if( command.ArgC( ) != 2 )
				return false;

			const char* text = command.Arg( 1 );
			if( !text || text[ 0 ] == '\0' || text[ 1 ] )
				return false;

			enabled = text[ 0 ] == '1';
			return enabled || text[ 0 ] == '0';
		}

		// the argument at index as a number, or fallback when there are fewer.
		float number_or( const sdk::CCommand& command, int index, float fallback ) noexcept {
			return command.ArgC( ) > index ? static_cast< float >( std::atof( command.Arg( index ) ) ) : fallback;
		}
	}

	Fixes* Fixes::running( ) noexcept {
		return m_instance && m_instance->in_game( ) ? m_instance : nullptr;
	}

	bool Fixes::development_allowed( const char* command ) const {
		return !m_host.m_development || m_host.m_development( *m_host.m_client, command );
	}

	// the rows themselves change, so what the client says about the run follows them.
	void Fixes::set_performance( bool on ) {
		Client& client = *m_host.m_client;

		// switching off: remember every row, unless they are off already.
		if( !on && !m_performance_off ) {
			for( std::size_t index = 0; index < feature_count( ); ++index )
				m_performance_saved[ index ] = client.feature( static_cast< feature_t >( index ) );

			m_performance_off = true;
		}

		// switching on: what was remembered, or else the defaults. off is 0 for every row.
		feature_values_t values{ };

		if( on )
			values = m_performance_off ? m_performance_saved : default_features( );

		if( m_host.m_set_performance )
			m_host.m_set_performance( client, values );

		if( on )
			m_performance_off = false;
	}

	bool Fixes::any_performance( ) const {
		const Client& client = *m_host.m_client;

		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const auto which = static_cast< feature_t >( index );
			if( !performance_row( index ) || !client.feature_active( which ) )
				continue;

			if( client.feature( which ) > settings::row_minimum( which ) )
				return true;
		}

		return false;
	}

	void Fixes::performance_command( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( !fixes || !fixes->m_host.m_client )
			return;

		// without an argument it only answers.
		if( command.ArgC( ) == 1 ) {
			console_print( "[p2sr] performance fixes %s (p2sr_performance 0|1)\n", fixes->any_performance( ) ? "on" : "off" );
			return;
		}

		// with one it switches every row.
		bool on{ };
		if( !parse_toggle( command, on ) ) {
			console_print( "[p2sr] usage: p2sr_performance 0|1\n" );
			return;
		}

		fixes->set_performance( on );
		console_print( "[p2sr] performance fixes %s; run status %s\n", on ? "on" : "off",
		               run_status_name( fixes->m_host.m_client->run_status( ) ) );
	}

	// p2sr_loads prints the kept loads or the last one. the load benchmark sends "p2sr_loads mark;
	// restart_level", so the next load counts from the command.
	void Fixes::loads_command( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		const char* what = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";

		// the two that print no loads.
		if( !std::strcmp( what, "mark" ) ) {
			fixes->m_load_trace.mark( load_clock_ms( ), fixes->m_state ? fixes->m_state->m_tick : -1 );
			return;
		}

		if( !std::strcmp( what, "clear" ) ) {
			fixes->m_load_trace.clear( );
			console_print( "[p2sr] loads cleared\n" );

			return;
		}

		const bool        last  = !std::strcmp( what, "last" );
		const std::size_t count = fixes->m_load_trace.count( );

		// anything but "last" is a mistake.
		if( what[ 0 ] && !last ) {
			console_print( "[p2sr] usage: p2sr_loads [last|mark|clear]\n" );
			return;
		}

		const std::size_t finished = fixes->m_load_trace.finished( );
		console_print( "[p2sr] loads finished: %u\n", static_cast< unsigned >( finished ) );

		// a line for each, numbered from the first load of the session.
		const std::size_t first = last && count ? count - 1 : 0;

		for( std::size_t index = first; index < count; ++index ) {
			char line[ 256 ];
			format_load_record( fixes->m_load_trace.record( index ), finished - count + index + 1, line, sizeof( line ) );
			console_print( "[p2sr] %s\n", line );
		}
	}

	void Fixes::pacing_test_command( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		const double milliseconds = command.ArgC( ) == 2 ? std::atof( command.Arg( 1 ) ) : -1.0;
		const bool   valid        = milliseconds >= 0.0 && milliseconds <= 100.0;

		// forcing the pacing is refused in run mode. giving it back works in every mode.
		if( valid && ( milliseconds == 0.0 || fixes->development_allowed( "p2sr_pacing_test" ) ) )
			fixes->m_frame_limiter.force_pace_interval( milliseconds / 1000.0 );

		console_print( "[p2sr] low_latency pacing forced to %.3f ms; 0 is off (p2sr_pacing_test <0..100 ms>)\n",
		               fixes->m_frame_limiter.forced_pace_interval( ) * 1000.0 );
	}

	void Fixes::latency_timings_command( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		VulkanLayer& layer = vulkan_layer( );

		// start or stop collecting.
		bool collect{ };
		if( parse_toggle( command, collect ) ) {
			layer.collect_timings( collect );
			console_print( "[p2sr] latency timings %s\n", collect ? "collecting" : "stopped" );

			return;
		}

		// print what there is.

		char summary[ 384 ];

		if( layer.timings_summary( summary, sizeof( summary ) ) )
			console_print( "[p2sr] latency timings: %s\n", summary );
		else
			console_print( "[p2sr] latency timings: none (an NVIDIA GPU with the client's Vulkan layer, after "
			               "p2sr_latency_timings 1)\n" );
	}

	void Fixes::coop_spawn_test_command( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		// turning it on is refused in run mode. off works in every mode.
		bool on{ };
		if( parse_toggle( command, on ) && ( !on || fixes->development_allowed( "p2sr_coop_spawn_test" ) ) )
			fixes->m_coop_spawn.set_test( on );

		console_print( "[p2sr] coop_spawn_fix test %s (p2sr_coop_spawn_test 0|1)\n",
		               fixes->m_coop_spawn.test( ) ? "on" : "off" );
	}

	void Fixes::angle_decay_test_command( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		// refused in run mode, though it changes nothing in the game: the angles are the command's own.
		if( !fixes->development_allowed( "p2sr_angle_decay_test" ) )
			return;

		// the arguments, or a view at the pitch clamp and a mouse that doesn't move.
		const int   passes  = command.ArgC( ) > 1 ? std::atoi( command.Arg( 1 ) ) : 0;
		const float pitch   = number_or( command, 2, angle_decay_test_pitch );
		const float mouse_y = number_or( command, 3, 0.0f );
		float       angles[ 3 ]{ pitch, angle_decay_test_yaw, 0.0f };

		// run the passes, and print where the view ends.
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

	// asks for a slot's serial. the Set slot serial key runs it (practice/practice_actions.cpp).
	void Fixes::slot_serial_command( const sdk::CCommand& command ) {
		Fixes* fixes = running( );
		if( !fixes )
			return;

		std::int32_t slot{ };
		std::int32_t serial{ };

		// both numbers, and nothing else.
		if( command.ArgC( ) != 3 || !parse_bounded( command.Arg( 1 ), sdk::NUM_ENT_ENTRIES - 1, slot ) ||
		    !parse_bounded( command.Arg( 2 ), sdk::SERIAL_MASK, serial ) ) {
			console_print( "[p2sr] usage: p2sr_slot_serial <slot 0-8191> <serial 0-32767>\n" );
			return;
		}

		// does the row let it, and is there room?
		EntitySerials& serials = fixes->m_entity_serials;
		if( !serials.custom( ) ) {
			console_print( "[p2sr] custom_ehm is off: it works in Practice mode\n" );
			return;
		}

		if( !serials.request( slot, serial ) ) {
			console_print( "[p2sr] custom_ehm: %u slots already wait for their removal\n",
			               static_cast< unsigned >( EntitySerials::max_requests ) );

			return;
		}

		console_print( "[p2sr] custom_ehm: entity slot %d's serial becomes %d the next time its entity is removed\n",
		               slot, serial );
	}

}
