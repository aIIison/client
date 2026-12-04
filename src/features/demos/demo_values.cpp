#include "demo_values.h"

#include "demo_reader.h"
#include "demos.h"
#include "files.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace p2sr::demos {
	namespace {
		constexpr float ticks_per_second{ 60.0f };
		// faster than the game lets a player move (sv_maxvelocity on each
		// axis): a portal, not a speed.
		constexpr float fastest{ 6100.0f };
		// moments passed since the last call that still count as one frame's;
		// more is a seek.
		constexpr std::size_t frame_moments{ 30 };

		// a user command's buttons (docs/re/demo_playback.md, "A demo's user
		// commands"): each field follows a bit that says whether it is there.
		std::uint32_t command_buttons( const std::uint8_t* bytes, std::size_t size ) noexcept {
			constexpr std::size_t fields_before{ 8 };  // number, tick, three angles, three moves
			std::size_t           at{ };
			const auto            bit = [ & ] {
                const bool set = at / 8 < size && ( bytes[ at / 8 ] >> ( at % 8 ) & 1 ) != 0;
                ++at;
                return set;
			};
			for( std::size_t field = 0; field < fields_before; ++field )
				at += bit( ) ? 32 : 0;
			std::uint32_t buttons{ };
			if( bit( ) ) {
				for( std::uint32_t index = 0; index < 32; ++index )
					buttons |= bit( ) ? 1u << index : 0u;
			}
			return buttons;
		}

		// the velocity between two moments; across a portal, the one before it.
		vector_t velocity( const demo_moment_t& from, const demo_moment_t& to ) noexcept {
			const float    part = ticks_per_second / static_cast< float >( to.m_tick - from.m_tick );
			const vector_t moved{ ( to.m_position.m_x - from.m_position.m_x ) * part, ( to.m_position.m_y - from.m_position.m_y ) * part, ( to.m_position.m_z - from.m_position.m_z ) * part };
			return std::hypot( moved.m_x, moved.m_y, moved.m_z ) < fastest ? moved : from.m_velocity;
		}
	}

	void read_moments( const std::uint8_t* bytes, std::size_t size, std::vector< demo_moment_t >& moments ) {
		moments.clear( );
		demo_header_t header{ };
		if( !parse_header( bytes, size, header ) )
			return;

		std::uint32_t held{ }, seen{ };
		walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
			if( frame.m_command == command_user_command ) {
				held = command_buttons( frame.m_body, frame.m_body_size );
				seen |= held;
			}

			if( frame.m_command != command_packet || frame.m_tick < 0 || ( !moments.empty( ) && frame.m_tick <= moments.back( ).m_tick ) )
				return true;

			demo_moment_t moment{ };
			moment.m_tick = frame.m_tick;
			std::memcpy( &moment.m_position, frame.m_info + 4, sizeof( moment.m_position ) );
			std::memcpy( &moment.m_angles, frame.m_info + 16, sizeof( moment.m_angles ) );
			if( !moments.empty( ) )
				moment.m_velocity = velocity( moments.back( ), moment );
			moment.m_buttons      = held;
			moment.m_buttons_seen = held | seen;
			seen                  = 0;
			moments.push_back( moment );
			return true;
		} );
	}

	void DemoValues::read( const std::string& path ) {
		std::string bytes;
		m_last = 0;
		m_moments.clear( );
		if( read_file( path, bytes ) )
			read_moments( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), m_moments );
		m_moments.shrink_to_fit( );
	}

	player_state_t DemoValues::at( std::int32_t tick ) noexcept {
		const auto after = std::upper_bound( m_moments.begin( ), m_moments.end( ), tick, []( std::int32_t wanted, const demo_moment_t& moment ) {
			return wanted < moment.m_tick;
		} );
		if( after == m_moments.begin( ) )
			return { };

		const std::size_t    found  = static_cast< std::size_t >( after - m_moments.begin( ) ) - 1;
		const demo_moment_t& moment = m_moments[ found ];
		player_state_t       player{ };
		player.m_position     = moment.m_position;
		player.m_velocity     = moment.m_velocity;
		player.m_angles       = moment.m_angles;
		player.m_buttons      = moment.m_buttons;
		player.m_buttons_seen = moment.m_buttons_seen;
		player.m_known        = true;
		if( found > m_last && found - m_last < frame_moments ) {
			for( std::size_t passed = m_last + 1; passed < found; ++passed )
				player.m_buttons_seen |= m_moments[ passed ].m_buttons_seen;
		}
		m_last = found;
		return player;
	}
}
