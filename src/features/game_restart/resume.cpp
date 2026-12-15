#include "resume.h"

#include "files.h"
#include "json.h"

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
	}

	std::string to_json( const resume_t& resume ) {
		return std::string{ "{\"instant\":" } + ( resume.m_instant ? "true" : "false" ) + ",\"mode\":" + ( resume.m_mode == run_mode_t::practice ? "\"practice\"" : "\"run\"" ) +
		       ",\"map\":" + json::quoted( resume.m_map ) + ",\"challenge\":" + ( resume.m_challenge ? "true" : "false" ) + ",\"screen\":" + json::quoted( resume.m_screen ) +
		       ",\"chamber\":" + json::quoted( resume.m_chamber ) + ",\"coop\":\"" + coop_name( resume.m_coop ) + "\",\"test_script\":" + json::quoted( resume.m_test_script ) +
		       ",\"written\":" + std::to_string( resume.m_written ) + "}\n";
	}

	bool parse( const std::string& text, resume_t& out ) {
		json::value_t root;
		if( !json::parse( text.data( ), text.size( ), root ) || root.m_type != json::type_t::object || !json::member( root, "written" ) )
			return false;

		resume_t resume{ };
		resume.m_instant     = json::boolean( root, "instant" );
		resume.m_mode        = json::text( root, "mode" ) == "practice" ? run_mode_t::practice : run_mode_t::run;
		resume.m_map         = json::text( root, "map" );
		resume.m_challenge   = json::boolean( root, "challenge" );
		resume.m_screen      = json::text( root, "screen" );
		resume.m_chamber     = json::text( root, "chamber" );
		const std::string co = json::text( root, "coop" );
		resume.m_coop        = co == "online" ? coop_t::online : co == "splitscreen" ? coop_t::splitscreen
		                                                                             : coop_t::none;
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
		// a coop session needs the other game, and split screen its second
		// player: neither comes back by itself.
		if( resume.m_coop == coop_t::online )
			return { action_t::main_menu, "Coop doesn't carry over a restart: start the session with your partner again." };
		if( resume.m_coop == coop_t::splitscreen )
			return { action_t::main_menu, "Split screen doesn't carry over a restart: start it again with the second player." };
		if( !resume.m_map.empty( ) )
			return { action_t::start_map, nullptr };
		if( resumable_screen( resume.m_screen ) )
			return { action_t::open_screen, nullptr };

		return { action_t::main_menu, nullptr };
	}
}
