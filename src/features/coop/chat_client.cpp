#include "chat.h"

#include "client.h"
#include "client/game_part.h"
#include "client/part_callbacks.h"
#include "feature_table.h"
#include "text.h"

// what the chat asks of the client: the say lines it runs, the game's own filter, and whether the HUD shows.
namespace p2sr::chat {
	namespace {
		// the player's cl_chatfilters, or the game's default while it can't be read.
		std::int32_t filter_flags( void* context ) {
			const char*  value = static_cast< Client* >( context )->game( ).m_engine.console_variable( "cl_chatfilters" );
			std::int32_t flags{ };

			return value && parse_whole( value, flags ) ? flags : default_filter_flags;
		}

		bool hud_on( void* context ) {
			return static_cast< Client* >( context )->feature_active( feature_t::hud );
		}
	}

	void Chat::install( ) {
		std::string problem = client( ).game( ).ui_problem( document );

		if( problem.empty( ) && !install( client_sources( ) ) )
			problem = "the UI refused its document or data";

		if( !problem.empty( ) )
			fail( problem );
	}

	chat_sources_t Chat::client_sources( ) const {
		chat_sources_t sources{ };

		sources.m_ui           = &ui( );
		sources.m_events       = &events( );
		sources.m_config       = &config( );
		sources.m_run          = member_callback< &Client::run_command >;
		sources.m_filter_flags = &filter_flags;
		sources.m_hud          = &hud_on;
		sources.m_context      = &client( );

		return sources;
	}
}
