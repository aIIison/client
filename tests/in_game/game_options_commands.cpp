#include "game_options_commands.h"

#include "../private_member.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "game_options/game_options_screen.h"
#include "game_options/option_table.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <cstdint>
#include <cstring>

namespace p2sr::game_options {
	namespace {
		// the video mode as the model read it, and as the game has it now.
		bool GameOptionsModel::* g_video_known{ };
		video_mode_t GameOptionsModel::* g_video{ };
		bool ( GameOptionsModel::*g_video_mode )( video_mode_t& ) const { };

		// what the page does after an edit, after one on the key map, and for its Undo button.
		void ( GameOptionsScreen::*g_publish )( ){ };
		void ( GameOptionsScreen::*g_map_changed )( ){ };
		void ( GameOptionsScreen::*g_undo )( ){ };
	}
}

namespace p2sr::tests {
	template struct private_member_t< game_options::g_video_known, &game_options::GameOptionsModel::m_video_known >;
	template struct private_member_t< game_options::g_video, &game_options::GameOptionsModel::m_video >;
	template struct private_member_t< game_options::g_video_mode, &game_options::GameOptionsModel::video_mode >;
	template struct private_member_t< game_options::g_publish, &game_options::GameOptionsScreen::publish >;
	template struct private_member_t< game_options::g_map_changed, &game_options::GameOptionsScreen::map_changed >;
	template struct private_member_t< game_options::g_undo, &game_options::GameOptionsScreen::on_undo >;
}

namespace p2sr::game_options {
	namespace {
		// a place of the key map by its name; Everywhere for one it doesn't know.
		map_place_t place_named( const char* name ) {
			for( std::size_t index = 0; index < map_place_count; ++index ) {
				const auto place = static_cast< map_place_t >( index );
				if( equal_without_case( map_place_label( place ), name ) )
					return place;
			}

			return map_place_t::everywhere;
		}
	}

	// -- its lines --

	std::size_t mismatches( GameOptionsScreen& screen ) {
		const GameOptionsModel& model  = screen.model( );
		Client&                 client = screen.client( );
		std::size_t             count{ };

		// the options that are plain variables.
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			const bool      video  = option.m_special == special_t::resolution || option.m_special == special_t::display;
			std::string     shown;

			if( option.m_kind == option_kind_t::key || video || !model.sent_text( index, shown ) )
				continue;

			float  now{ };
			double value{ };
			parse_decimal( shown, value );

			if( !client.variable_value( option.m_variable, now ) || !same( now, static_cast< float >( value ) ) )
				++count;
		}

		// the video mode.
		const video_mode_t& video = model.*g_video;
		video_mode_t        mode{ 0, 0, display_mode_t::unknown };
		const bool          known = model.*g_video_known && ( model.*g_video_mode )( mode );

		if( known && ( mode.m_width != video.m_width || mode.m_height != video.m_height ) )
			++count;

		// the binds.
		for( std::int32_t code = 1; code < bind_code_end; ++code ) {
			const char* const now = client.game( ).key_binding( code );

			if( std::strcmp( now ? now : "", model.command_on( code ) ) != 0 )
				++count;
		}

		return count;
	}

	std::string options_answer( GameOptionsScreen& screen, int count, const char* const* arguments ) {
		const std::string verb  = count >= 2 && arguments[ 1 ] ? arguments[ 1 ] : "";
		const char*       name  = count > 2 && arguments[ 2 ] ? arguments[ 2 ] : "";
		const char*       value = count > 3 && arguments[ 3 ] ? arguments[ 3 ] : "";
		GameOptionsModel& model = screen.model( );

		// the page's rows.
		if( verb == "refresh" ) {
			model.refresh( );
			( screen.*g_publish )( );
			return std::to_string( *model.row_count( ) ) + " rows";
		}

		if( verb == "check" )
			return std::to_string( mismatches( screen ) ) + " values differ from the game's";

		// an option.
		if( verb == "set" && count == 4 ) {
			const bool done = model.set_value( model.find( name ), value );
			( screen.*g_publish )( );
			return std::string( done ? "set " : "couldn't set " ) + name + " to " + value;
		}

		// an action's keys. a Settings row's bind gets its row, as its menu's Bind does.
		if( verb == "bind" && count == 4 ) {
			std::size_t option = model.find( name );
			if( option == GameOptionsModel::option_count( ) )
				option = model.add_setting_bind( name );

			const bool done = model.begin_capture( option ) && model.capture_key( settings::key_named( value ) );
			model.cancel_capture( );
			( screen.*g_publish )( );
			return std::string( done ? "bound " : "couldn't bind " ) + value + " to " + name;
		}

		if( verb == "unbind" && count == 4 ) {
			const bool done = model.remove_key( model.find( name ), settings::key_named( value ) );
			( screen.*g_publish )( );
			return std::string( done ? "unbound " : "couldn't unbind " ) + value + " from " + name;
		}

		if( verb == "clear" && count == 3 ) {
			const bool done = model.clear_key( model.find( name ) );
			( screen.*g_publish )( );
			return std::string( done ? "cleared " : "couldn't clear " ) + name;
		}

		// a job for a place, as the key map gives it.
		if( verb == "give" && count == 5 ) {
			KeyEditor  editor{ model };
			const bool done = editor.give( settings::key_named( value ), name, place_named( arguments[ 4 ] ), false );
			( screen.*g_map_changed )( );
			return std::string( done ? "gave " : "couldn't give " ) + value + " " + name + " in " + arguments[ 4 ];
		}

		if( verb == "undo" ) {
			const std::string undone = model.undo_text( );
			( screen.*g_undo )( );
			return "undid: " + undone;
		}

		if( verb == "keys" && count == 3 )
			return std::string( name ) + " is on: " + model.keys_of( name );

		return "usage: p2sr_options refresh | check | set <variable> <value> | bind <command> <key> | unbind "
		       "<command> <key> | clear <command> | keys <command> | give <command> <key> <place> | undo";
	}

	// -- the command --

	namespace {
		// p2sr_options (tests/game/options.cfg).
		void options_command( const sdk::CCommand& command ) {
			const auto        arguments = arguments_of< 5 >( command );
			const std::string answer    = options_answer( g_client.get< GameOptionsScreen >( ), command.ArgC( ),
			                                              arguments.data( ) );

			console_print( "[p2sr] game options: %s\n", answer.c_str( ) );
		}
	}

	GameOptionsCommands::GameOptionsCommands( ) : SelfAdding{ "game_options_commands", stage_t::mods } {
	}

	void GameOptionsCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_word_command( "p2sr_options", "Check or change the game options pages (test mode only)",
		                          "refresh|check|set|bind|clear|keys|give", &options_command );
	}
}
