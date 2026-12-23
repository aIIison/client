#include "resume.h"

#include "files.h"
#include "json.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::game_restart {
	namespace {
		const char* coop_name( coop_t coop ) noexcept {
			switch( coop ) {
			case coop_t::online:
				return "online";
			case coop_t::splitscreen:
				return "splitscreen";
			case coop_t::none:
				break;
			}

			return "none";
		}

		std::string path_in( const std::string& folder ) {
			return folder + "/" + file_name;
		}

		// position, angles and velocity: nine numbers.
		std::string player_json( const player_t& player ) {
			std::string text = "[";

			for( const vector_t* vector : { &player.m_position, &player.m_angles, &player.m_velocity } ) {
				for( const float value : { vector->m_x, vector->m_y, vector->m_z } ) {
					char number[ 32 ];
					std::snprintf( number, sizeof( number ), "%.9g", static_cast< double >( value ) );
					text += ( text.size( ) > 1 ? "," : "" ) + std::string{ number };
				}
			}

			return text + "]";
		}

		bool read_player( const json::value_t& value, player_t& out ) {
			if( value.m_type != json::type_t::array || value.m_items.size( ) != 9 )
				return false;

			float numbers[ 9 ];

			for( std::size_t index = 0; index < 9; ++index ) {
				if( value.m_items[ index ].m_type != json::type_t::number )
					return false;

				numbers[ index ] = static_cast< float >( value.m_items[ index ].m_number );
			}

			out = { { numbers[ 0 ], numbers[ 1 ], numbers[ 2 ] },
			        { numbers[ 3 ], numbers[ 4 ], numbers[ 5 ] },
			        { numbers[ 6 ], numbers[ 7 ], numbers[ 8 ] } };

			return true;
		}
	}

	std::string to_json( const resume_t& resume ) {
		std::string players = "[";

		for( std::size_t index = 0; index < resume.m_player_count && index < max_players; ++index )
			players += ( index ? "," : "" ) + player_json( resume.m_players[ index ] );

		players += "]";

		return std::string{ "{\"instant\":" } + ( resume.m_instant ? "true" : "false" ) +
		       ",\"mode\":" + ( resume.m_mode == run_mode_t::practice ? "\"practice\"" : "\"run\"" ) +
		       ",\"map\":" + json::quoted( resume.m_map ) +
		       ",\"challenge\":" + ( resume.m_challenge ? "true" : "false" ) +
		       ",\"screen\":" + json::quoted( resume.m_screen ) + ",\"chamber\":" + json::quoted( resume.m_chamber ) +
		       ",\"coop\":\"" + coop_name( resume.m_coop ) + "\",\"players\":" + players +
		       ",\"test_script\":" + json::quoted( resume.m_test_script ) +
		       ",\"written\":" + std::to_string( resume.m_written ) + "}\n";
	}

	bool parse( const std::string& text, resume_t& out ) {
		json::value_t root;

		if( !json::parse( text.data( ), text.size( ), root ) || root.m_type != json::type_t::object ||
		    !json::member( root, "written" ) )
			return false;

		resume_t resume{ };
		resume.m_instant     = json::boolean( root, "instant" );
		resume.m_mode        = json::text( root, "mode" ) == "practice" ? run_mode_t::practice : run_mode_t::run;
		resume.m_map         = json::text( root, "map" );
		resume.m_challenge   = json::boolean( root, "challenge" );
		resume.m_screen      = json::text( root, "screen" );
		resume.m_chamber     = json::text( root, "chamber" );
		const std::string co = json::text( root, "coop" );
		resume.m_coop = co == "online" ? coop_t::online : co == "splitscreen" ? coop_t::splitscreen : coop_t::none;

		if( const json::value_t* players = json::member( root, "players" );
		    players && players->m_type == json::type_t::array ) {
			for( const json::value_t& player : players->m_items ) {
				if( resume.m_player_count == max_players ||
				    !read_player( player, resume.m_players[ resume.m_player_count ] ) )
					break;

				++resume.m_player_count;
			}
		}

		resume.m_test_script = json::text( root, "test_script" );
		resume.m_written     = json::integer( root, "written" );
		out                  = resume;

		return true;
	}

	bool put( const std::string& folder, const resume_t& resume ) {
		return write_file( path_in( folder ), to_json( resume ) );
	}

	bool take( const std::string& folder, std::int64_t now, resume_t& out ) {
		const std::string path = path_in( folder );
		std::string       text;

		if( !read_file( path, text, 64 * 1024 ) )
			return false;

		std::error_code error;
		std::filesystem::remove( std::filesystem::u8path( path ), error );
		resume_t resume;

		if( !parse( text, resume ) || resume.m_written > now || now - resume.m_written > max_age_seconds )
			return false;

		out = resume;
		return true;
	}

	bool resumable_screen( const std::string& screen ) noexcept {
		for( const char* id : { "challenge_mode", "fullgame", "practice", "demos", "settings" } ) {
			if( screen == id )
				return true;
		}

		return false;
	}

	plan_t plan( const resume_t& resume ) noexcept {
		// an online session needs the other game: it doesn't come back by
		// itself. split screen comes back on its map, both players in this game.
		if( resume.m_coop == coop_t::online )
			return { action_t::main_menu, false,
			         "Coop doesn't carry over a restart: start the session with your partner again." };

		if( resume.m_coop == coop_t::splitscreen && resume.m_map.empty( ) )
			return { action_t::main_menu, false,
			         "Split screen doesn't carry over a restart: start it again with the second player." };

		// a switch into Practice comes back to the very spot; runs start
		// the map from its start.
		if( !resume.m_map.empty( ) )
			return { action_t::start_map, resume.m_mode == run_mode_t::practice && resume.m_player_count > 0, nullptr };

		if( resumable_screen( resume.m_screen ) )
			return { action_t::open_screen, false, nullptr };

		return { action_t::main_menu, false, nullptr };
	}
}
