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
		// an unknown name is no coop.
		coop_t coop_of( const std::string& name ) noexcept {
			if( name == "online" )
				return coop_t::online;

			if( name == "splitscreen" )
				return coop_t::splitscreen;

			return coop_t::none;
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

			// the numbers in the order player_json writes them.
			float numbers[ 9 ];

			for( std::size_t index = 0; index < 9; ++index ) {
				if( value.m_items[ index ].m_type != json::type_t::number )
					return false;

				numbers[ index ] = static_cast< float >( value.m_items[ index ].m_number );
			}

			out.m_position = { numbers[ 0 ], numbers[ 1 ], numbers[ 2 ] };
			out.m_angles   = { numbers[ 3 ], numbers[ 4 ], numbers[ 5 ] };
			out.m_velocity = { numbers[ 6 ], numbers[ 7 ], numbers[ 8 ] };

			return true;
		}
	}

	std::string to_json( const resume_t& resume ) {
		// where the players stood.
		std::string players = "[";

		for( std::size_t index = 0; index < resume.m_player_count && index < max_players; ++index )
			players += ( index ? "," : "" ) + player_json( resume.m_players[ index ] );

		players += "]";

		// one line of JSON, read back by parse.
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

		// is it a resume file at all?
		if( !json::parse( text.data( ), text.size( ), root ) || root.m_type != json::type_t::object )
			return false;

		if( !json::member( root, "written" ) )
			return false;

		// what the game was doing.
		resume_t resume{ };
		resume.m_instant   = json::boolean( root, "instant" );
		resume.m_mode      = json::text( root, "mode" ) == "practice" ? run_mode_t::practice : run_mode_t::run;
		resume.m_map       = json::text( root, "map" );
		resume.m_challenge = json::boolean( root, "challenge" );
		resume.m_screen    = json::text( root, "screen" );
		resume.m_chamber   = json::text( root, "chamber" );
		resume.m_coop      = coop_of( json::text( root, "coop" ) );

		// where the players stood, up to the first one that doesn't read.
		const json::value_t* players = json::member( root, "players" );
		if( players && players->m_type == json::type_t::array ) {
			for( const json::value_t& player : players->m_items ) {
				if( resume.m_player_count == max_players )
					break;

				if( !read_player( player, resume.m_players[ resume.m_player_count ] ) )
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

		// it is used once, whatever it says.
		std::error_code error;
		std::filesystem::remove( std::filesystem::u8path( path ), error );

		resume_t resume;
		if( !parse( text, resume ) )
			return false;

		// one from the future or from long ago isn't this restart's.
		if( resume.m_written > now || now - resume.m_written > max_age_seconds )
			return false;

		out = resume;
		return true;
	}

	bool resumable_screen( const std::string& screen ) noexcept {
		for( const char* id : { "challenge_mode", "fullgame_menu", "practice", "workshop", "demos", "settings" } ) {
			if( screen == id )
				return true;
		}

		return false;
	}

	plan_t plan( const resume_t& resume ) noexcept {
		plan_t next{ };

		// an online session needs the other game: it doesn't come back by itself.
		if( resume.m_coop == coop_t::online ) {
			next.m_note = "Coop doesn't carry over a restart: start the session with your partner again.";
			return next;
		}

		// split screen comes back on its map, both players in this game.
		if( resume.m_coop == coop_t::splitscreen && resume.m_map.empty( ) ) {
			next.m_note = "Split screen doesn't carry over a restart: start it again with the second player.";
			return next;
		}

		// a switch into Practice comes back to the very spot; runs start
		// the map from its start.
		if( !resume.m_map.empty( ) ) {
			next.m_action = action_t::start_map;
			next.m_place  = resume.m_mode == run_mode_t::practice && resume.m_player_count > 0;
			return next;
		}

		if( resumable_screen( resume.m_screen ) )
			next.m_action = action_t::open_screen;

		return next;
	}
}
