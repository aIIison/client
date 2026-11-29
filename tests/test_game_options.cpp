#include "config.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "settings/settings_keys.h"
#include "settings/settings_screen.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

namespace p2sr::tests {
	namespace {
		using namespace game_options;

		// a made-up game: its cvars, the commands it was sent, and a video mode.
		// "<cvar> <value>" lines change the cvar, as the console would.
		struct fake_game_t {
			std::map< std::string, float > m_variables;
			std::string                    m_log;
			video_mode_t                   m_mode{ 1920, 1080, display_mode_t::unknown };

			sources_t sources( const char* config_file ) {
				sources_t sources{ };
				sources.m_variable = []( void* context, const char* name, float& value ) {
					auto&      game  = *static_cast< fake_game_t* >( context );
					const auto found = game.m_variables.find( name );
					if( found == game.m_variables.end( ) )
						return false;

					value = found->second;
					return true;
				};
				sources.m_command = []( void* context, const char* command ) {
					auto& game = *static_cast< fake_game_t* >( context );
					game.m_log += command;
					game.m_log += ";";
					const char* space = std::strchr( command, ' ' );
					if( space ) {
						const std::string name( command, space );
						if( game.m_variables.count( name ) )
							game.m_variables[ name ] = std::strtof( space + 1, nullptr );
					}
					return true;
				};
				sources.m_video_mode = []( void* context, video_mode_t& mode ) {
					mode = static_cast< fake_game_t* >( context )->m_mode;
					return true;
				};
				sources.m_config_file = config_file;
				sources.m_context     = this;
				return sources;
			}
		};

		fake_game_t sample_game( ) {
			fake_game_t game;
			game.m_variables = {
			    { "mat_monitorgamma", 2.2f },
			    { "fps_max", 300.0f },
			    { "mat_vsync", 0.0f },
			    { "mat_antialias", 4.0f },
			    { "mat_forceaniso", 3.0f },
			    { "gpu_level", 3.0f },
			    { "cpu_level", 2.0f },
			    { "mat_motion_blur_enabled", 1.0f },
			    { "volume", 0.35f },
			    { "snd_musicvolume", 0.0f },
			    { "voice_scale", 1.0f },
			    { "snd_mute_losefocus", 1.0f },
			    { "sensitivity", 0.42f },
			    { "m_pitch", 0.022f },
			    { "m_rawinput", 1.0f },
			};
			return game;
		}

		std::int32_t code_of( const char* name ) {
			for( std::int32_t code = 1; code <= settings::key_last; ++code ) {
				if( std::strcmp( settings::engine_key_name( code ), name ) == 0 )
					return code;
			}
			return settings::key_none;
		}

		const option_row_t* row_of( const GameOptionsModel& model, const char* label ) {
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( !model.rows( )[ index ].m_heading && std::strcmp( model.rows( )[ index ].m_label, label ) == 0 )
					return &model.rows( )[ index ];
			}
			return nullptr;
		}

		bool value_is( const GameOptionsModel& model, const char* label, const char* value ) {
			const option_row_t* row = row_of( model, label );
			if( !row || std::strcmp( row->m_value, value ) != 0 ) {
				std::printf( "\n  %s shows '%s', expected '%s'\n", label, row ? row->m_value : "(no row)", value );
				return false;
			}
			return true;
		}

		// the bind lines of a config.cfg, as the game writes them, and the odd hand-written one.
		bool test_parse_binds( ) {
			bind_table_t binds{ };
			parse_binds( "bind \"a\" \"+moveleft\"\nbind \"SPACE\" \"+jump\"\r\nbind w \"+forward; +remote_view\"\n"
			             "// bind \"b\" \"nope\"\nbind \"A_BUTTON\" \"+jump\"\nbind \"q\"\nbind \"MOUSE1\" \"+attack\" // fire\n",
			             binds );
			const auto bind = [ &binds ]( const char* name ) {
				return std::string( binds.m_commands[ static_cast< std::size_t >( code_of( name ) ) ].data( ) );
			};
			const bool read = bind( "a" ) == "+moveleft" && bind( "SPACE" ) == "+jump" && bind( "w" ) == "+forward; +remote_view" && bind( "b" ).empty( ) && bind( "q" ).empty( ) && bind( "MOUSE1" ) == "+attack";

			parse_binds( "unbind space\nbind \"MWHEELDOWN\" \"+jump\"", binds );
			const bool changed = bind( "SPACE" ).empty( ) && bind( "MWHEELDOWN" ) == "+jump" && bind( "a" ) == "+moveleft";
			parse_binds( "unbindall\nbind e +use", binds );
			const bool cleared = bind( "a" ).empty( ) && bind( "e" ) == "+use";

			return read && changed && cleared;
		}

		bool test_bind_parts( ) {
			return bind_has( "+forward; +remote_view", "+remote_view" ) && bind_has( " +jump ", "+jump" ) && !bind_has( "+jumpscript", "+jump" ) && !bind_has( "", "+jump" ) &&
			       bind_without( "+forward; +remote_view", "+forward" ) == "+remote_view" && bind_without( "+jump", "+jump" ).empty( ) &&
			       bind_without( "a;+jump; b", "+jump" ) == "a; b";
		}

		// every value shows what the game holds; an edit sends the stock
		// menu's command and the row follows it.
		bool test_values( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( nullptr ) );
			model.refresh( );

			const bool shown = value_is( model, "Brightness", "2.2" ) && value_is( model, "FPS cap", "300" ) && value_is( model, "Anti-aliasing", "4x MSAA" ) &&
			                   value_is( model, "Anisotropic filtering", "Custom (3)" ) && value_is( model, "Shader detail", "Very high" ) && value_is( model, "Master volume", "35%" ) &&
			                   value_is( model, "Mouse sensitivity", "0.42" ) && row_of( model, "Raw input" )->m_on && !row_of( model, "Invert mouse" )->m_on &&
			                   !row_of( model, "Vertical sync" )->m_on && model.mismatches( ) == 0;
			// a variable the game doesn't have is left out.
			const bool missing = !row_of( model, "Model and texture detail" );

			game.m_log.clear( );
			const std::size_t vsync = model.find( "mat_vsync" );
			const bool        video = model.toggle( vsync ) && game.m_log == "mat_vsync 1;mat_savechanges;" && row_of( model, "Vertical sync" )->m_on;
			game.m_log.clear( );
			const bool audio = model.step( model.find( "volume" ), 1 ) && game.m_log == "volume 0.4;" && value_is( model, "Master volume", "40%" ) &&
			                   model.set_value( model.find( "volume" ), "75%" ) && value_is( model, "Master volume", "75%" ) && !model.set_value( model.find( "volume" ), "120" ) &&
			                   !model.set_value( model.find( "volume" ), "loud" );
			game.m_log.clear( );
			const bool fps    = model.set_value( model.find( "fps_max" ), "144" ) && game.m_log == "fps_max 144;" && model.step( model.find( "fps_max" ), -1 ) && value_is( model, "FPS cap", "140" );
			const bool invert = model.toggle( model.find( "m_pitch" ) ) && row_of( model, "Invert mouse" )->m_on && game.m_variables[ "m_pitch" ] < 0.0f;
			// a choice off the list goes to the first one; then it steps on.
			const bool choice = model.step( model.find( "mat_forceaniso" ), 1 ) && value_is( model, "Anisotropic filtering", "Off" ) && model.step( model.find( "mat_forceaniso" ), -1 ) &&
			                    value_is( model, "Anisotropic filtering", "16x" ) && model.step( model.find( "gpu_level" ), 1 ) && value_is( model, "Shader detail", "Low" );
			const bool matches = model.mismatches( ) == 0;

			// a change made elsewhere shows as a difference until the page reads again.
			game.m_variables[ "sensitivity" ] = 1.5f;
			const bool differs                = model.mismatches( ) == 1;
			model.refresh( );
			const bool again = model.mismatches( ) == 0 && value_is( model, "Mouse sensitivity", "1.50" );

			return shown && missing && video && audio && fps && invert && choice && matches && differs && again;
		}

		// the display mode isn't known until it is picked; then the size and
		// the mode go out together, as mat_setvideomode takes them.
		bool test_video_mode( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( nullptr ) );
			model.refresh( );

			const bool unknown = value_is( model, "Resolution", "1920 x 1080" ) && row_of( model, "Resolution" )->m_disabled && value_is( model, "Display mode", "Unknown" ) &&
			                     !model.step( model.find( "" ), 1 ) && std::strcmp( model.summary( page_t::video ), "1920 x 1080" ) == 0;
			std::size_t resolution = GameOptionsModel::option_count( );
			std::size_t display    = resolution;
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const option_row_t& row = model.rows( )[ index ];
				if( std::strcmp( row.m_label, "Resolution" ) == 0 )
					resolution = static_cast< std::size_t >( row.m_id );
				if( std::strcmp( row.m_label, "Display mode" ) == 0 )
					display = static_cast< std::size_t >( row.m_id );
			}
			const bool blocked = !model.step( resolution, 1 ) && game.m_log.empty( );

			const bool picked = model.step( display, 1 ) && game.m_log == "mat_setvideomode 1920 1080 0 0;mat_savechanges;" && value_is( model, "Display mode", "Fullscreen" ) &&
			                    !row_of( model, "Resolution" )->m_disabled;
			game.m_log.clear( );
			const bool larger = model.step( resolution, 1 ) && game.m_log == "mat_setvideomode 1920 1200 0 0;mat_savechanges;" && value_is( model, "Resolution", "1920 x 1200" );
			game.m_log.clear( );
			const bool borderless = model.step( display, -1 ) && game.m_log == "mat_setvideomode 1920 1200 1 1;mat_savechanges;" && value_is( model, "Display mode", "Windowed, no border" );

			// a size that isn't offered steps to the nearest one past it.
			game.m_mode = { 1000, 700, display_mode_t::windowed };
			model.refresh( );
			game.m_log.clear( );
			const bool odd = value_is( model, "Display mode", "Windowed" ) && model.step( resolution, 1 ) && game.m_log == "mat_setvideomode 1280 720 1 0;mat_savechanges;";

			return unknown && blocked && picked && larger && borderless && odd;
		}

		// key bindings from config.cfg: pressing a key binds it, Escape
		// cancels, and a key two actions share is shown.
		bool test_bindings( ) {
			TempFolder        folder( "game_options" );
			const std::string config = folder.file( "config.cfg" );
			if( !write_file( config, "bind \"w\" \"+forward; +remote_view\"\nbind \"SPACE\" \"+jump\"\nbind \"MWHEELDOWN\" \"+jump\"\nbind \"e\" \"+use\"\nbind \"1\" \"toggle developer\"\n" ) )
				return false;

			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( config.c_str( ) ) );
			model.refresh( );

			const option_row_t* forward = row_of( model, "Move forward" );
			const bool          shown   = value_is( model, "Jump", "Space, Wheel Down" ) && value_is( model, "Move back", "Not bound" ) && forward && forward->m_conflict &&
			                   std::strstr( forward->m_note, "Remote view" ) && row_of( model, "Remote view" )->m_conflict;

			const std::size_t jump   = model.find( "+jump" );
			const bool        escape = model.begin_capture( jump ) && value_is( model, "Jump", "Press a key" ) && !model.capture_key( settings::key_escape ) && !model.capturing( ) &&
			                    game.m_log.empty( ) && value_is( model, "Jump", "Space, Wheel Down" );

			// E did Use: Jump takes it, leaves its other keys, and says what it took.
			const bool bound = model.begin_capture( jump ) && model.capture_key( code_of( "e" ) ) && game.m_log == "unbind \"SPACE\";unbind \"MWHEELDOWN\";bind \"e\" \"+jump\";" &&
			                   value_is( model, "Jump", "E" ) && value_is( model, "Use", "Not bound" ) && std::strstr( row_of( model, "Jump" )->m_note, "Use" ) && model.keys_of( "+jump" ) == "e";
			game.m_log.clear( );

			// a key bound to something off the list: the row says what it ran.
			const bool other = model.begin_capture( model.find( "+use" ) ) && model.capture_key( code_of( "1" ) ) && game.m_log == "bind \"1\" \"+use\";" &&
			                   std::strstr( row_of( model, "Use" )->m_note, "toggle developer" );
			game.m_log.clear( );

			// clearing one action of a shared key keeps the other on it.
			const bool cleared = model.clear_key( model.find( "+forward" ) ) && game.m_log == "bind \"w\" \"+remote_view\";" && value_is( model, "Move forward", "Not bound" ) &&
			                     value_is( model, "Remote view", "W" ) && !row_of( model, "Remote view" )->m_conflict;

			// the page reads the file again when it opens, and keeps what it set.
			model.refresh( );
			const bool kept = value_is( model, "Jump", "E" ) && value_is( model, "Use", "1" ) && value_is( model, "Move forward", "Not bound" );

			return shown && escape && bound && other && cleared && kept;
		}

		// the pages in Settings: three entries with their summaries, and the
		// console's p2sr_options doing what the page does.
		bool test_screen( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen settings( config, ui );
			fake_game_t              game = sample_game( );
			GameOptionsScreen        screen;
			if( !settings.install( ) || !screen.install( game.sources( nullptr ), ui, settings ) )
				return false;

			const bool pages = settings.page_count( ) == 3 && std::strcmp( settings.pages( )[ 0 ].m_id, "video" ) == 0 && std::strcmp( settings.pages( )[ 2 ].m_label, "Controls" ) == 0;

			std::string printed;
			const auto  print = []( void* context, const char* line ) {
                *static_cast< std::string* >( context ) += std::string( line ) + "\n";
			};
			const char* refresh[]{ "p2sr_options", "refresh" };
			screen.command( 2, refresh, print, &printed );
			const bool subtitles = std::strcmp( settings.pages( )[ 1 ].m_subtitle, "Volume 35%" ) == 0 && std::strcmp( settings.pages( )[ 2 ].m_subtitle, "Sensitivity 0.42" ) == 0;

			const char* set[]{ "p2sr_options", "set", "volume", "50" };
			const char* check[]{ "p2sr_options", "check" };
			const char* bind[]{ "p2sr_options", "bind", "+jump", "SPACE" };
			const char* keys[]{ "p2sr_options", "keys", "+jump" };
			printed.clear( );
			screen.command( 4, set, print, &printed );
			screen.command( 2, check, print, &printed );
			screen.command( 4, bind, print, &printed );
			screen.command( 3, keys, print, &printed );
			const bool console = printed == "[p2sr] game options: set volume to 50\n[p2sr] game options: 0 values differ from the game's\n"
			                                "[p2sr] game options: bound SPACE to +jump\n[p2sr] game options: +jump is on: SPACE\n" &&
			                     game.m_variables[ "volume" ] == 0.5f && std::strcmp( settings.pages( )[ 1 ].m_subtitle, "Volume 50%" ) == 0;

			screen.remove( );
			const bool removed = !screen.showing( );
			return pages && subtitles && console && removed;
		}

		constexpr test_t tests[]{
		    { "game options binds file", test_parse_binds },
		    { "game options bind parts", test_bind_parts },
		    { "game options values", test_values },
		    { "game options video mode", test_video_mode },
		    { "game options bindings", test_bindings },
		    { "game options screen", test_screen },
		};
	}

	test_table_t game_options_tests( ) noexcept {
		return make_table( tests );
	}
}
