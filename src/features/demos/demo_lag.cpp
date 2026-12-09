#include "demo_lag.h"

#include <algorithm>
#include <utility>

namespace p2sr::demos {
	std::int32_t command_lag( const std::vector< demo_usercmd_t >& commands, const std::vector< server_tick_t >& ticks ) {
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
}
