#include "demo_lag.h"

#include <algorithm>
#include <utility>

namespace p2sr::demos {
	std::int32_t command_lag( const std::vector< demo_usercmd_t >& commands,
	                          const std::vector< server_tick_t >&  ticks ) {
		// each command's tick_count by its number.
		std::vector< std::pair< std::int32_t, std::int32_t > > made;
		made.reserve( commands.size( ) );

		for( const demo_usercmd_t& command : commands ) {
			if( command.m_slot == 0 && command.m_command.m_tick > 0 )
				made.emplace_back( command.m_command.m_number, command.m_command.m_tick );
		}

		std::sort( made.begin( ), made.end( ) );

		// the fewest ticks late per window of the server's ticks, in order.
		std::vector< std::int32_t > fewest;
		std::int32_t                window{ -1 };

		for( const server_tick_t& tick : ticks ) {
			const auto found = std::lower_bound( made.begin( ), made.end( ), std::make_pair( tick.m_acknowledged, 0 ) );

			if( found == made.end( ) || found->first != tick.m_acknowledged )
				continue;

			// the packet of server tick S shows what ran up to S - 1.
			const std::int32_t late = tick.m_server - 1 - found->second;

			if( late < 0 || late > max_command_lag )
				continue;

			if( tick.m_server / lag_window != window ) {
				window = tick.m_server / lag_window;
				fewest.push_back( late );
			} else
				fewest.back( ) = std::min( fewest.back( ), late );
		}

		if( fewest.empty( ) )
			return -1;

		const auto middle = fewest.begin( ) + static_cast< std::ptrdiff_t >( fewest.size( ) / 2 );
		std::nth_element( fewest.begin( ), middle, fewest.end( ) );

		return *middle;
	}

	void take_server_ticks( std::vector< demo_moment_t >& moments, const std::vector< server_tick_t >& ticks ) {
		auto tick = ticks.begin( );

		for( demo_moment_t& moment : moments ) {
			tick = std::find_if( tick, ticks.end( ),
			                     [ & ]( const server_tick_t& one ) { return one.m_tick >= moment.m_tick; } );

			if( tick != ticks.end( ) && tick->m_tick == moment.m_tick && moment.m_command_tick > 0 )
				moment.m_command_tick = tick->m_server - 1;
		}
	}

	std::vector< server_tick_t >::const_iterator packet_after( const std::vector< server_tick_t >& ticks,
	                                                           std::int32_t                        number ) noexcept {
		const auto to = std::lower_bound(
		    ticks.begin( ), ticks.end( ), number,
		    []( const server_tick_t& tick, std::int32_t wanted ) { return tick.m_acknowledged < wanted; } );
		return to == ticks.begin( ) ? ticks.end( ) : to;
	}

	std::vector< server_tick_t >::const_iterator packet_showing( const std::vector< server_tick_t >& ticks,
	                                                             std::int32_t                        server ) noexcept {
		const auto to =
		    std::lower_bound( ticks.begin( ), ticks.end( ), server,
		                      []( const server_tick_t& tick, std::int32_t wanted ) { return tick.m_server < wanted; } );
		return to == ticks.begin( ) ? ticks.end( ) : to;
	}

	std::int32_t ran_tick( const std::vector< server_tick_t >& ticks, std::int32_t number ) noexcept {
		const auto to = packet_after( ticks, number );

		if( to == ticks.end( ) )
			return -1;

		const server_tick_t& from     = *( to - 1 );
		const std::int32_t   commands = to->m_acknowledged - from.m_acknowledged;

		// rounded up: packet S shows what ran up to S - 1.
		return from.m_server - 1 +
		       ( ( number - from.m_acknowledged ) * ( to->m_server - from.m_server ) + commands - 1 ) / commands;
	}
}
