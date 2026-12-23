#include "demo_values.h"

#include "demo_files/demo_reader.h"
#include "demo_files/demo_usercmds.h"
#include "demos.h"
#include "files.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// reads what the recording player did out of a demo, for the HUD while it plays.
namespace p2sr::demos {
	namespace {
		constexpr float ticks_per_second{ 60.0f };

		// faster than the game lets a player move (sv_maxvelocity on each axis): a portal, not a speed.
		constexpr float fastest{ 6100.0f };

		// moments passed since the last call that still count as one frame's; more is a seek.
		constexpr std::size_t frame_moments{ 30 };

		// the velocity between two moments; across a portal, the one before it.
		vector_t velocity( const demo_moment_t& from, const demo_moment_t& to ) noexcept {
			const float    part = ticks_per_second / static_cast< float >( to.m_tick - from.m_tick );
			const vector_t moved{ ( to.m_position.m_x - from.m_position.m_x ) * part,
			                      ( to.m_position.m_y - from.m_position.m_y ) * part,
			                      ( to.m_position.m_z - from.m_position.m_z ) * part };

			return std::hypot( moved.m_x, moved.m_y, moved.m_z ) < fastest ? moved : from.m_velocity;
		}

		// the user commands' buttons so far.
		struct buttons_t {
			std::uint32_t m_held{ };
			std::uint32_t m_seen{ };          // held on any command since the last moment
			std::int32_t  m_command_tick{ };  // the newest command's
		};

		void take_command( const frame_t& frame, buttons_t& buttons ) {
			// a command cut short still has the buttons if they came first.
			usercmd_t command{ };
			decode_usercmd( frame.m_body, frame.m_body_size, command );

			buttons.m_held = command.m_buttons;
			buttons.m_seen |= buttons.m_held;

			if( command.m_tick > 0 )
				buttons.m_command_tick = command.m_tick;
		}

		// a packet's moment, with the buttons since the one before.
		void take_packet( const frame_t& frame, buttons_t& buttons, std::vector< demo_moment_t >& moments ) {
			// each moment is later than the last.
			if( frame.m_tick < 0 || ( !moments.empty( ) && frame.m_tick <= moments.back( ).m_tick ) )
				return;

			// where the player was, and how fast they went.
			demo_moment_t moment{ };
			moment.m_tick = frame.m_tick;
			std::memcpy( &moment.m_position, frame.m_info + 4, sizeof( moment.m_position ) );
			std::memcpy( &moment.m_angles, frame.m_info + 16, sizeof( moment.m_angles ) );

			if( !moments.empty( ) )
				moment.m_velocity = velocity( moments.back( ), moment );

			// what they pressed.
			moment.m_buttons      = buttons.m_held;
			moment.m_buttons_seen = buttons.m_held | buttons.m_seen;
			moment.m_command_tick = buttons.m_command_tick;
			buttons.m_seen        = 0;

			moments.push_back( moment );
		}

		// always true: every frame is looked at.
		bool take_frame( const frame_t& frame, buttons_t& buttons, std::vector< demo_moment_t >& moments ) {
			if( frame.m_command == command_user_command )
				take_command( frame, buttons );
			else if( frame.m_command == command_packet )
				take_packet( frame, buttons, moments );

			return true;
		}
	}

	void read_moments( const std::uint8_t* bytes, std::size_t size, std::vector< demo_moment_t >& moments ) {
		moments.clear( );

		demo_header_t header{ };

		if( !parse_header( bytes, size, header ) )
			return;

		buttons_t buttons;
		walk_frames( bytes, size, header_size, false,
		             [ & ]( const frame_t& frame ) { return take_frame( frame, buttons, moments ); } );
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
		// the last moment at or before the tick.
		const auto after = std::upper_bound(
		    m_moments.begin( ), m_moments.end( ), tick,
		    []( std::int32_t wanted, const demo_moment_t& moment ) { return wanted < moment.m_tick; } );

		if( after == m_moments.begin( ) )
			return { };

		const std::size_t    found  = static_cast< std::size_t >( after - m_moments.begin( ) ) - 1;
		const demo_moment_t& moment = m_moments[ found ];

		player_state_t player{ };
		player.m_position     = moment.m_position;
		player.m_velocity     = moment.m_velocity;
		player.m_angles       = moment.m_angles;
		player.m_buttons      = moment.m_buttons;
		player.m_buttons_seen = moment.m_buttons_seen;
		player.m_known        = true;

		// the presses of the moments a frame passed over.
		if( found > m_last && found - m_last < frame_moments ) {
			for( std::size_t passed = m_last + 1; passed < found; ++passed )
				player.m_buttons_seen |= m_moments[ passed ].m_buttons_seen;
		}

		m_last = found;

		return player;
	}
}
