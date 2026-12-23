#include "practice_logic.h"

#include "text.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::practice {

	bool Bookmarks::save( std::size_t slot, const char* map, const player_state_t& player ) noexcept {
		if( slot < 1 || slot > bookmark_slots )
			return false;

		if( !map || !map[ 0 ] )
			return false;

		bookmark_t& bookmark = m_slots[ slot - 1 ];
		bookmark.m_set       = true;
		copy_text( bookmark.m_map, sizeof( bookmark.m_map ), map );
		bookmark.m_position = player.m_position;
		bookmark.m_angles   = player.m_angles;
		bookmark.m_velocity = player.m_velocity;

		return true;
	}

	const bookmark_t* Bookmarks::find( std::size_t slot, const char* map ) const noexcept {
		if( slot < 1 || slot > bookmark_slots || !map )
			return nullptr;

		const bookmark_t& bookmark = m_slots[ slot - 1 ];
		return bookmark.m_set && std::strcmp( bookmark.m_map, map ) == 0 ? &bookmark : nullptr;
	}

	bool reached_end( const segment_t& segment, const vector_t& point ) noexcept {
		if( segment.m_end_is_zone )
			return triggers::in_zone( segment.m_zone, point );

		// close enough to the spot it ends at?
		const float x = point.m_x - segment.m_end.m_x;
		const float y = point.m_y - segment.m_end.m_y;
		const float z = point.m_z - segment.m_end.m_z;

		return x * x + y * y + z * z <= segment_end_radius * segment_end_radius;
	}

	vector_t zone_floor( const triggers::zone_t& zone ) noexcept {
		// a little above it, so the player doesn't start inside the ground.
		const float floor = zone.m_center.m_z - zone.m_size.m_z / 2.0f;
		return { zone.m_center.m_x, zone.m_center.m_y, floor + 1.0f };
	}

	void SegmentLoop::start( const segment_t& segment, std::int32_t tick ) noexcept {
		m_segment    = segment;
		m_start_tick = tick;
		m_running    = true;
	}

	bool SegmentLoop::frame( const vector_t& position, std::int32_t tick, std::int32_t& ticks ) noexcept {
		// the first frames after the teleport may still report the old spot;
		// a pass takes at least one tick.
		if( !m_running || tick <= m_start_tick || !reached_end( m_segment, position ) )
			return false;

		ticks = tick - m_start_tick;
		return true;
	}

	bool pick_split_zones( const triggers::trigger_set_t& set, const char* start, const char* end,
	                       const triggers::rule_t*& first, const triggers::rule_t*& second ) noexcept {
		first  = nullptr;
		second = nullptr;

		if( !start || !end )
			return false;

		const bool from_first = std::strcmp( start, first_zone_choice ) == 0;
		const bool to_first   = std::strcmp( end, first_zone_choice ) == 0;
		const bool to_next    = std::strcmp( end, next_zone_choice ) == 0;

		// the start: the first zone, or the one with that name.
		for( const triggers::rule_t& rule : set.m_rules ) {
			if( !triggers::uses_zone( rule.m_kind ) )
				continue;

			if( !first && ( from_first || equal_without_case( rule.m_name.c_str( ), start ) ) )
				first = &rule;

			// the end can be the zone after it.
			else if( first && !second && to_next )
				second = &rule;
		}

		if( !first )
			return false;

		// or the first zone, or the one with that name.
		for( const triggers::rule_t& rule : set.m_rules ) {
			if( second )
				break;

			if( triggers::uses_zone( rule.m_kind ) && ( to_first || equal_without_case( rule.m_name.c_str( ), end ) ) )
				second = &rule;
		}

		return second && second != first;
	}

	SplitZones::SplitZones( ) : m_lists{ std::make_unique< lists_t >( ) } {
		clear( );
	}

	void SplitZones::clear( ) noexcept {
		m_lists->m_start = { };
		m_lists->m_end   = { };

		// the choices that name no zone are always there.
		m_lists->m_start[ 0 ] = { first_zone_choice, "First split zone" };
		m_lists->m_end[ 0 ]   = { next_zone_choice, "Next split zone" };
		m_count               = 0;
	}

	void SplitZones::set( const triggers::trigger_set_t& set ) noexcept {
		clear( );

		// then the set's zones, by name.
		for( const triggers::rule_t& rule : set.m_rules ) {
			if( m_count == max_split_zones )
				break;

			const bool fits = !rule.m_name.empty( ) && rule.m_name.size( ) < split_zone_name_length;
			if( !fits || !triggers::uses_zone( rule.m_kind ) )
				continue;

			char* name = m_lists->m_names[ m_count ];
			copy_text( name, split_zone_name_length, rule.m_name );

			// after the choice that names no zone.
			++m_count;
			m_lists->m_start[ m_count ] = { name, name };
			m_lists->m_end[ m_count ]   = { name, name };
		}
	}

	void Restore::remember( std::int32_t cheats, float timescale ) noexcept {
		if( m_saved )
			return;

		m_saved     = true;
		m_cheats    = cheats;
		m_timescale = timescale;
	}

	std::size_t Restore::take_commands( char ( &out )[ max_commands ][ command_length ] ) noexcept {
		std::size_t count = 0;

		// noclip first: it needs cheats.
		if( m_noclip )
			copy_text( out[ count++ ], command_length, "noclip 0" );

		if( m_saved ) {
			char value[ 24 ];
			format_fixed( value, sizeof( value ), m_timescale, 3 );
			std::snprintf( out[ count++ ], command_length, "host_timescale %s", value );
			std::snprintf( out[ count++ ], command_length, "sv_cheats %d", static_cast< int >( m_cheats ) );
		}

		// forget, so the next change remembers again.
		m_saved  = false;
		m_noclip = false;

		return count;
	}

	bool parse_slot( const char* text, std::size_t& slot ) noexcept {
		// one digit, from 1.
		if( !text || !text[ 0 ] || text[ 1 ] )
			return false;

		if( text[ 0 ] < '1' || text[ 0 ] > '9' )
			return false;

		slot = static_cast< std::size_t >( text[ 0 ] - '0' );
		return slot <= bookmark_slots;
	}

	bool parse_timescale( const char* text, float& value ) noexcept {
		double parsed = 0.0;
		if( !text || !parse_decimal( text, parsed ) )
			return false;

		if( parsed < 0.1 || parsed > 10.0 )
			return false;

		value = static_cast< float >( parsed );
		return true;
	}
}
