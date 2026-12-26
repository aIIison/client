#pragma once

#include "config.h"
#include "config_file.h"
#include "events.h"
#include "practice/practice.h"
#include "practice/practice_logic.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "recorded_partner/view_check.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "text.h"

#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	using namespace practice;
	using namespace recorded_partner;

	inline player_state_t player_at( float x, float y, float z ) {
		player_state_t player{ };
		player.m_position = { x, y, z };
		player.m_angles   = { 10, 20, 0 };
		player.m_velocity = { 1, 2, 3 };

		return player;
	}

	// the engine and client the tools see.
	struct fake_engine_t {
		std::vector< std::string > m_commands;
		std::vector< vector_t >    m_teleports;
		std::vector< std::string > m_toasts;
		std::vector< std::string > m_lines;
		float                      m_cheats{ };
		float                      m_timescale{ 1.0f };
		run_mode_t                 m_mode{ run_mode_t::run };
		bool                       m_rows{ true };
		bool                       m_splitscreen{ };
		bool                       m_run_plays{ };
		bool                       m_noclips{ };
		game_state_t               m_state{ };

		// a coop guest's bookmarks: why its host can't take one,
		// the loads it sent, and the host's moves of its guest.
		const char*             m_host_problem{ };
		std::vector< vector_t > m_asked;
		std::vector< vector_t > m_guest_moves;

		static bool noclips( void* context, bool& on ) {
			on = static_cast< fake_engine_t* >( context )->m_noclips;

			return true;
		}

		static bool run( void* context, const char* command ) {
			static_cast< fake_engine_t* >( context )->m_commands.emplace_back( command );

			return true;
		}

		static bool teleport( void* context, const vector_t* position, const vector_t*, const vector_t* ) {
			static_cast< fake_engine_t* >( context )->m_teleports.push_back( position ? *position : vector_t{ } );

			return true;
		}

		static bool cvar( void* context, const char* name, float& value ) {
			const auto& engine = *static_cast< fake_engine_t* >( context );
			value              = std::strcmp( name, "sv_cheats" ) == 0 ? engine.m_cheats : engine.m_timescale;

			return true;
		}

		static void toast( void* context, const char* text ) {
			static_cast< fake_engine_t* >( context )->m_toasts.emplace_back( text );
		}

		static run_mode_t mode( void* context ) {
			return static_cast< fake_engine_t* >( context )->m_mode;
		}

		static bool row( void* context, feature_t ) {
			return static_cast< fake_engine_t* >( context )->m_rows;
		}

		static bool run_plays( void* context ) {
			return static_cast< fake_engine_t* >( context )->m_run_plays;
		}

		static bool instant( void* context, bool load, std::size_t slot ) {
			static_cast< fake_engine_t* >( context )->m_commands.emplace_back(
			    ( load ? "instant load " : "instant save " ) + std::to_string( slot ) );

			return true;
		}

		static const char* host_problem( void* context ) {
			return static_cast< fake_engine_t* >( context )->m_host_problem;
		}

		static bool ask_host( void* context, const bookmark_t& bookmark ) {
			static_cast< fake_engine_t* >( context )->m_asked.push_back( bookmark.m_position );

			return true;
		}

		static bool teleport_guest( void* context, const vector_t* position, const vector_t*, const vector_t* ) {
			static_cast< fake_engine_t* >( context )->m_guest_moves.push_back( position ? *position : vector_t{ } );

			return true;
		}

		bool said( const char* text ) const {
			for( const std::string& line : m_lines ) {
				if( line.find( text ) != std::string::npos )
					return true;
			}

			return false;
		}
	};

	inline void collect( void* context, const char* line ) {
		static_cast< fake_engine_t* >( context )->m_lines.emplace_back( line );
	}

	inline practice_sources_t fake_sources( fake_engine_t& engine, Events& events, Config& config ) {
		practice_sources_t sources{ };
		sources.m_events    = &events;
		sources.m_config    = &config;
		sources.m_state     = &engine.m_state;
		sources.m_context   = &engine;
		sources.m_run       = fake_engine_t::run;
		sources.m_teleport  = fake_engine_t::teleport;
		sources.m_cvar      = fake_engine_t::cvar;
		sources.m_toast     = fake_engine_t::toast;
		sources.m_mode      = fake_engine_t::mode;
		sources.m_row       = fake_engine_t::row;
		sources.m_run_plays = fake_engine_t::run_plays;

		return sources;
	}

	// writes count bits of value at the bit position, low bit first.
	inline void put_bits( std::vector< std::uint8_t >& body, std::size_t& at, std::uint32_t value, std::size_t count ) {
		for( std::size_t bit = 0; bit < count; ++bit, ++at ) {
			const std::uint32_t one = ( value >> bit ) & 1u;
			body[ at / 8 ]          = static_cast< std::uint8_t >( body[ at / 8 ] | one << ( at % 8 ) );
		}
	}

	// the player's conditions in partner_demo's packet of a tick; -1 for one that doesn't send them.
	inline std::int32_t conditions_at( std::int32_t tick ) noexcept {
		switch( tick ) {
		case 10:
		case 64:
		case 76:
			return 0;
		case 60:
			return 1;
		case 70:
		case 80:
			return 2;
		default:
			return -1;
		}
	}

	// a guest's demo of the partner: packets every 2 ticks from 10 to 100 at x = tick, server tick 500 + tick,
	// and a command a tick with that tick as yaw; 561 presses attack. with signals, taunt, point and countdown.
	inline std::string partner_demo( bool signals = false ) {
		std::vector< std::uint8_t > demo = demo_bytes( "mp_coop_doors", 100 );

		if( signals )
			add_coop_start( demo, 1 );

		for( std::int32_t tick = 10; tick <= 100; ++tick ) {
			const std::int32_t made = 501 + tick;

			if( signals && tick % 2 == 0 ) {
				coop_packet_t packet{ };
				packet.m_tick        = tick;
				packet.m_server_tick = static_cast< std::uint32_t >( 500 + tick );
				packet.m_origin      = { static_cast< float >( tick ), 0.0f, 0.0f };
				packet.m_enters      = tick == 10;
				packet.m_conditions  = conditions_at( tick );
				packet.m_taunt       = tick == 60 ? "laugh" : nullptr;

				if( tick == 80 ) {
					packet.m_ping    = "countdown";
					packet.m_pinger  = 2;
					packet.m_delay   = 3.0f;
					packet.m_ping_at = { -300.0f, 400.0f, 20.0f };
				}

				add_coop_packet( demo, packet );
			}
			else if( tick % 2 == 0 )
				add_server_packet( demo, tick, static_cast< std::uint32_t >( 500 + tick ),
				                   { static_cast< float >( tick ), 0.0f, 0.0f } );

			// number, tick, pitch absent, yaw, roll absent, forward,
			// side and up absent, buttons, then nothing (10 more absent
			// fields).
			std::vector< std::uint8_t > body( 32, 0 );
			std::size_t                 at{ };
			const float                 yaw = static_cast< float >( made ), forward = 175.0f;
			std::uint32_t               yaw_bits{ }, forward_bits{ };
			std::memcpy( &yaw_bits, &yaw, 4 );
			std::memcpy( &forward_bits, &forward, 4 );
			put_bits( body, at, 1, 1 ), put_bits( body, at, static_cast< std::uint32_t >( tick ), 32 );
			put_bits( body, at, 1, 1 ), put_bits( body, at, static_cast< std::uint32_t >( made ), 32 );
			put_bits( body, at, 0, 1 ), put_bits( body, at, 1, 1 ), put_bits( body, at, yaw_bits, 32 ),
			    put_bits( body, at, 0, 1 );
			put_bits( body, at, 1, 1 ), put_bits( body, at, forward_bits, 32 );
			put_bits( body, at, 0, 1 ), put_bits( body, at, 0, 1 ), put_bits( body, at, 1, 1 ),
			    put_bits( body, at, made == 561 || made == 562 ? sdk::IN_ATTACK : 0u, 32 );
			add_frame( demo, sdk::dem_usercmd, tick );
			add_int( demo, tick );
			add_int( demo, static_cast< std::int32_t >( body.size( ) ) );
			demo.insert( demo.end( ), body.begin( ), body.end( ) );
		}

		add_frame( demo, sdk::dem_stop, 101 );
		return std::string( demo.begin( ), demo.end( ) );
	}

	struct partner_rig_t {
		std::string                    m_path;
		recorded_partner::demo_state_t m_state{ recorded_partner::demo_state_t::ready };
		std::int32_t                   m_player{ -1 };
		command_source_fn_t            m_source{ };
		void*                          m_source_context{ };
		std::vector< vector_t >        m_teleports;  // moves
		std::vector< vector_t >        m_angles;     // a move's angles
		std::vector< vector_t >        m_placed;     // placements
		std::vector< vector_t >        m_placed_velocity;
		std::vector< std::string >     m_commands;
		std::vector< std::string >     m_toasts;
		std::vector< std::string >     m_maps;                // the maps a demo was asked for
		std::vector< robot_t >         m_robots;              // and the robots
		std::string                    m_blue_path;           // blue's demo, when not the same file
		std::string                    m_no_demo;             // a map whose run has no demo of the partner
		std::vector< std::string >     m_names;               // the scoreboard's partner names; "" gave it back
		std::int32_t                   m_partner_slot{ -1 };  // the recorded partner's player, for a test drive
		bool                           m_taken_over{ };       // a takeover plays the player's robot

		recorded_partner::RecordedPartner* m_partner{ };  // armed by a chamber start it asks for, as the client does
		std::vector< std::string >         m_starts;

		static recorded_partner::demo_state_t find_demo( void* context, const char* map, robot_t robot, char* path,
		                                                 std::size_t size, std::int32_t* ticks ) {
			auto& rig = *static_cast< partner_rig_t* >( context );
			rig.m_maps.emplace_back( map );
			rig.m_robots.push_back( robot );

			if( rig.m_no_demo == map )
				return recorded_partner::demo_state_t::no_demo;

			copy_text( path, size,
			           robot == robot_t::blue && !rig.m_blue_path.empty( ) ? rig.m_blue_path.c_str( )
			                                                               : rig.m_path.c_str( ) );

			if( ticks )
				*ticks = 60 - recorded_partner::demo_tail;

			return rig.m_state;
		}

		static bool set_source( void* context, std::int32_t player, command_source_fn_t source, void* source_context ) {
			auto& rig            = *static_cast< partner_rig_t* >( context );
			rig.m_player         = player;
			rig.m_source         = source;
			rig.m_source_context = source_context;

			return true;
		}

		static bool teleport( void* context, std::int32_t, const vector_t* position, const vector_t* angles,
		                      const vector_t* ) {
			auto& rig = *static_cast< partner_rig_t* >( context );

			if( position ) {
				rig.m_teleports.push_back( *position );
				rig.m_angles.push_back( angles ? *angles : vector_t{ } );
			}

			return true;
		}

		static bool place( void* context, std::int32_t, const vector_t& position, const vector_t& velocity ) {
			auto& rig = *static_cast< partner_rig_t* >( context );
			rig.m_placed.push_back( position );
			rig.m_placed_velocity.push_back( velocity );

			return true;
		}

		static bool run( void* context, const char* command ) {
			static_cast< partner_rig_t* >( context )->m_commands.emplace_back( command );
			return true;
		}

		static void toast( void* context, const char* text ) {
			static_cast< partner_rig_t* >( context )->m_toasts.emplace_back( text );
		}

		static bool sweep( void*, const vector_t&, const vector_t&, const vector_t&, const vector_t&,
		                   const std::int32_t*, std::size_t, std::int32_t, sweep_t& out ) {
			out = { };
			return true;
		}

		static bool name( void* context, const char* name ) {
			static_cast< partner_rig_t* >( context )->m_names.emplace_back( name ? name : "" );
			return true;
		}

		static bool start( void* context, const char* map ) {
			auto& rig = *static_cast< partner_rig_t* >( context );
			rig.m_starts.emplace_back( map );

			return rig.m_partner && rig.m_partner->arm( map );
		}

		recorded_partner::sources_t sources( Events& events, Config& config ) {
			recorded_partner::sources_t sources{ };
			sources.m_events     = &events;
			sources.m_config     = &config;
			sources.m_demo       = find_demo;
			sources.m_set_source = set_source;
			sources.m_teleport   = teleport;
			sources.m_place      = place;
			sources.m_run        = run;
			sources.m_toast      = toast;
			sources.m_sweep      = sweep;
			sources.m_name       = name;
			sources.m_start      = start;
			sources.m_in_step    = []( void* context ) { return static_cast< partner_rig_t* >( context )->m_taken_over; };
			sources.m_context    = this;
			return sources;
		}
	};
}
