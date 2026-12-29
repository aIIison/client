#include "demo_lag.h"

#include <algorithm>
#include <utility>

// how late a demo's commands ran, from the newest command each packet says the server had.
namespace p2sr::demos {
	namespace {
		// a command's number, and its tick_count.
		using made_t = std::pair< std::int32_t, std::int32_t >;

		// when the recording player's commands were made, by their number.
		std::vector< made_t > made_commands( const std::vector< demo_usercmd_t >& commands ) {
			std::vector< made_t > made;
			made.reserve( commands.size( ) );

			for( const demo_usercmd_t& command : commands ) {
				if( command.m_slot == 0 && command.m_command.m_tick > 0 )
					made.emplace_back( command.m_command.m_number, command.m_command.m_tick );
			}

			std::sort( made.begin( ), made.end( ) );

			return made;
		}
	}

	std::int32_t command_lag( const std::vector< demo_usercmd_t >& commands,
	                          const std::vector< server_tick_t >&  ticks ) {
		const std::vector< made_t > made = made_commands( commands );

		// the fewest ticks late per window of the server's ticks, in order.
		std::vector< std::int32_t > fewest;
		std::int32_t                window{ -1 };

		for( const server_tick_t& tick : ticks ) {
			// when was the newest command the server had made?
			const auto found = std::lower_bound( made.begin( ), made.end( ), made_t{ tick.m_acknowledged, 0 } );

			if( found == made.end( ) || found->first != tick.m_acknowledged )
				continue;

			// the packet of server tick S shows what ran up to S - 1.
			const std::int32_t late = tick.m_server - 1 - found->second;

			if( late < 0 || late > max_command_lag )
				continue;

			// the first of a new window, or maybe the fewest of this one.
			const std::int32_t in = tick.m_server / lag_window;

			if( in != window ) {
				window = in;
				fewest.push_back( late );
			}
			else
				fewest.back( ) = std::min( fewest.back( ), late );
		}

		if( fewest.empty( ) )
			return -1;

		// the median of the windows is the run's lag.
		const auto middle = fewest.begin( ) + static_cast< std::ptrdiff_t >( fewest.size( ) / 2 );
		std::nth_element( fewest.begin( ), middle, fewest.end( ) );

		return *middle;
	}

	void take_server_ticks( std::vector< demo_moment_t >& moments, const std::vector< server_tick_t >& ticks ) {
		auto tick = ticks.begin( );

		for( demo_moment_t& moment : moments ) {
			// the packet it came in: both are in the demo's order.
			tick = std::find_if( tick, ticks.end( ),
			                     [ & ]( const server_tick_t& one ) { return one.m_tick >= moment.m_tick; } );

			const bool found = tick != ticks.end( ) && tick->m_tick == moment.m_tick;

			// without a server tick its client waited for the server, and its clock ran on alone.
			if( !found )
				moment.m_command_tick = 0;
			else if( moment.m_command_tick > 0 )
				moment.m_command_tick = tick->m_server - 1;
		}
	}

	std::vector< server_tick_t >::const_iterator packet_after( const std::vector< server_tick_t >& ticks,
	                                                           std::int32_t                        number ) noexcept {
		const auto to = std::lower_bound(
		    ticks.begin( ), ticks.end( ), number,
		    []( const server_tick_t& tick, std::int32_t wanted ) { return tick.m_acknowledged < wanted; } );

		// the first has none before it.
		return to == ticks.begin( ) ? ticks.end( ) : to;
	}

	std::vector< server_tick_t >::const_iterator packet_showing( const std::vector< server_tick_t >& ticks,
	                                                             std::int32_t                        server ) noexcept {
		const auto to =
		    std::lower_bound( ticks.begin( ), ticks.end( ), server,
		                      []( const server_tick_t& tick, std::int32_t wanted ) { return tick.m_server < wanted; } );

		// the first has none before it.
		return to == ticks.begin( ) ? ticks.end( ) : to;
	}

	std::int32_t ran_tick( const std::vector< server_tick_t >& ticks, std::int32_t number ) noexcept {
		// the packets around it.
		const auto to = packet_after( ticks, number );

		if( to == ticks.end( ) )
			return -1;

		const server_tick_t& from     = *( to - 1 );
		const std::int32_t   commands = to->m_acknowledged - from.m_acknowledged;

		// its share of the ticks between them.
		const std::int32_t after = number - from.m_acknowledged;
		const std::int32_t span  = to->m_server - from.m_server;

		// rounded up: packet S shows what ran up to S - 1.
		return from.m_server - 1 + ( after * span + commands - 1 ) / commands;
	}
}
