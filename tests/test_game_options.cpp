#include "config.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "settings/settings_keys.h"
#include "settings/settings_screen.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"
#include "ui_backend.h"
#include "window.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

namespace p2sr::tests {
	namespace {
		using namespace game_options;

		// a made-up game: its cvars, its binds, the commands it was sent, and
		// a video mode. "<cvar> <value>", bind and unbind lines change them,
		// as the console would.
		struct fake_game_t {
			std::map< std::string, float >        m_variables;
			std::map< std::int32_t, std::string > m_binds;
			std::string                           m_log;
			video_mode_t                          m_mode{ 1920, 1080, display_mode_t::unknown };

			// bind "<key>" "<command>" and unbind "<key>", as the pages send them.
			void apply_bind( const char* command ) {
				const bool bind = std::strncmp( command, "bind \"", 6 ) == 0;
				if( !bind && std::strncmp( command, "unbind \"", 8 ) != 0 )
					return;

				const char*       key_start = std::strchr( command, '"' ) + 1;
				const char*       key_end   = std::strchr( key_start, '"' );
				const std::string key( key_start, key_end );
				std::string       bound;
				if( bind ) {
					const char* bind_start = std::strchr( key_end + 1, '"' ) + 1;
					bound.assign( bind_start, std::strchr( bind_start, '"' ) );
				}
				m_binds[ settings::key_named( key.c_str( ) ) ] = bound;
			}

			sources_t sources( ) {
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
					game.apply_bind( command );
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
				sources.m_binding = []( void* context, std::int32_t code ) -> const char* {
					const auto& binds = static_cast< fake_game_t* >( context )->m_binds;
					const auto  found = binds.find( code );
					return found == binds.end( ) ? nullptr : found->second.c_str( );
				};
				sources.m_context = this;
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

		bool test_bind_parts( ) {
			return bind_has( "+forward; +remote_view", "+remote_view" ) && bind_has( " +jump ", "+jump" ) && !bind_has( "+jumpscript", "+jump" ) && !bind_has( "", "+jump" ) &&
			       bind_without( "+forward; +remote_view", "+forward" ) == "+remote_view" && bind_without( "+jump", "+jump" ).empty( ) &&
			       bind_without( "a;+jump; b", "+jump" ) == "a; b";
		}

		// every value shows what the game holds; an edit sends the stock
		// menu's command and the row follows it.
		bool test_values( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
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
			GameOptionsModel model( game.sources( ) );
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

		// the engine's key bindings: pressing a key binds it, Escape cancels,
		// and a key two actions share is shown.
		bool test_bindings( ) {
			fake_game_t game                                    = sample_game( );
			game.m_binds[ settings::key_named( "w" ) ]          = "+forward; +remote_view";
			game.m_binds[ settings::key_named( "SPACE" ) ]      = "+jump";
			game.m_binds[ settings::key_named( "MWHEELDOWN" ) ] = "+jump";
			game.m_binds[ settings::key_named( "e" ) ]          = "+use";
			game.m_binds[ settings::key_named( "1" ) ]          = "toggle developer";
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			const option_row_t* forward = row_of( model, "Move forward" );
			const bool          shown   = value_is( model, "Jump", "Space, Wheel Down" ) && value_is( model, "Move back", "Not bound" ) && forward && forward->m_conflict &&
			                   std::strstr( forward->m_note, "Remote view" ) && row_of( model, "Remote view" )->m_conflict;

			const std::size_t jump   = model.find( "+jump" );
			const bool        escape = model.begin_capture( jump ) && value_is( model, "Jump", "Press a key" ) && !model.capture_key( settings::key_escape ) && !model.capturing( ) &&
			                    game.m_log.empty( ) && value_is( model, "Jump", "Space, Wheel Down" );

			// E did Use: Jump takes it, keeps its other keys, and says what it took.
			const bool bound = model.begin_capture( jump ) && model.capture_key( settings::key_named( "e" ) ) && game.m_log == "bind \"e\" \"+jump\";" &&
			                   value_is( model, "Jump", "E, Space, Wheel Down" ) && value_is( model, "Use", "Not bound" ) && std::strstr( row_of( model, "Jump" )->m_note, "Use" ) &&
			                   model.keys_of( "+jump" ) == "e, SPACE, MWHEELDOWN" && row_of( model, "Jump" )->m_key_count == 3 &&
			                   row_of( model, "Jump" )->m_key_codes[ 1 ] == settings::key_named( "SPACE" ) && std::strcmp( row_of( model, "Jump" )->m_key_names[ 2 ], "Wheel Down" ) == 0;
			game.m_log.clear( );

			// a key the action has already sends nothing.
			const bool again = model.begin_capture( jump ) && model.capture_key( settings::key_named( "SPACE" ) ) && game.m_log.empty( ) && !model.capturing( );

			// a key bound to something off the list: the row says what it ran.
			const bool other = model.begin_capture( model.find( "+use" ) ) && model.capture_key( settings::key_named( "1" ) ) && game.m_log == "bind \"1\" \"+use\";" &&
			                   std::strstr( row_of( model, "Use" )->m_note, "toggle developer" );
			game.m_log.clear( );

			// clearing one action of a shared key keeps the other on it.
			const bool cleared = model.clear_key( model.find( "+forward" ) ) && game.m_log == "bind \"w\" \"+remote_view\";" && value_is( model, "Move forward", "Not bound" ) &&
			                     value_is( model, "Remote view", "W" ) && !row_of( model, "Remote view" )->m_conflict;
			game.m_log.clear( );

			// removing one key unbinds only it; the action keeps the rest.
			const bool removed = model.remove_key( jump, settings::key_named( "e" ) ) && game.m_log == "unbind \"e\";" && value_is( model, "Jump", "Space, Wheel Down" ) &&
			                     !model.remove_key( jump, settings::key_named( "e" ) ) && !model.remove_key( jump, settings::key_none );

			// the page reads the engine again when it opens: what it set, and a
			// bind made in the console since.
			game.m_binds[ settings::key_named( "q" ) ] = "+jump";
			model.refresh( );
			const bool kept = value_is( model, "Jump", "Q, Space, Wheel Down" ) && value_is( model, "Use", "1" ) && value_is( model, "Move forward", "Not bound" ) && model.mismatches( ) == 0;

			// more keys than the row shows one by one are still counted.
			game.m_binds[ settings::key_named( "MOUSE4" ) ] = "+jump";
			game.m_binds[ settings::key_named( "MOUSE5" ) ] = "+jump";
			model.refresh( );
			const bool many = row_of( model, "Jump" )->m_key_count == 5 && value_is( model, "Jump", "Q, Space, Mouse 4, Mouse 5, Wheel Down" );

			if( !( shown && escape && bound && again && other && cleared && removed && kept && many ) )
				std::printf( "\n  shown=%d escape=%d bound=%d again=%d other=%d cleared=%d removed=%d kept=%d many=%d log=%s\n", shown, escape, bound, again, other, cleared, removed, kept, many,
				             game.m_log.c_str( ) );
			return shown && escape && bound && again && other && cleared && removed && kept && many;
		}

		// a capture takes the events the game window delivers, the way the UI
		// hands them over: Space, Enter, Tab, the arrows, Backspace, both wheel
		// directions and the five mouse buttons each bind, and Jump ends up with
		// all of them. Escape cancels; Bind Esc binds it.
		bool test_capture_events( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );
			const std::size_t jump = model.find( "+jump" );

			const auto key = []( os::key_t key ) {
				os::input_event_t event{ };
				event.m_kind = os::input_kind_t::key_down;
				event.m_key  = key;
				return event;
			};
			const auto button = []( std::int32_t button ) {
				os::input_event_t event{ };
				event.m_kind   = os::input_kind_t::mouse_down;
				event.m_button = button;
				return event;
			};
			const auto wheel = []( float notches ) {
				os::input_event_t event{ };
				event.m_kind  = os::input_kind_t::mouse_wheel;
				event.m_wheel = notches;
				return event;
			};
			struct case_t {
				os::input_event_t m_event;
				const char*       m_name;
			};
			const case_t cases[]{
			    { key( os::key_t::space ), "SPACE" },
			    { key( os::key_t::enter ), "ENTER" },
			    { key( os::key_t::tab ), "TAB" },
			    { key( os::key_t::up ), "UPARROW" },
			    { key( os::key_t::down ), "DOWNARROW" },
			    { key( os::key_t::left ), "LEFTARROW" },
			    { key( os::key_t::right ), "RIGHTARROW" },
			    { key( os::key_t::backspace ), "BACKSPACE" },
			    { wheel( 1.0f ), "MWHEELUP" },
			    { wheel( -1.0f ), "MWHEELDOWN" },
			    { button( 0 ), "MOUSE1" },
			    { button( 1 ), "MOUSE2" },
			    { button( 2 ), "MOUSE3" },
			    { button( 3 ), "MOUSE4" },
			    { button( 4 ), "MOUSE5" },
			};

			// the arguments of captured(ev.key_identifier, ev.button, ev.wheel), as text.
			const auto deliver = [ &model ]( const os::input_event_t& event ) {
				ui_capture_t capture{ };
				if( !capture_input( event, capture ) )
					return false;

				const std::string key_text    = std::to_string( capture.m_key_identifier );
				const std::string button_text = std::to_string( capture.m_button );
				const std::string wheel_text  = std::to_string( capture.m_wheel );
				const char*       arguments[]{ key_text.c_str( ), button_text.c_str( ), wheel_text.c_str( ) };
				return model.capture_key( settings::key_from_capture( arguments, 3 ) );
			};

			bool every = true;
			for( const case_t& entry : cases ) {
				game.m_log.clear( );
				const std::string expected = std::string( "bind \"" ) + entry.m_name + "\" \"+jump\";";
				if( !model.begin_capture( jump ) || !deliver( entry.m_event ) || game.m_log != expected || model.capturing( ) ) {
					std::printf( "\n  %s didn't bind: %s\n", entry.m_name, game.m_log.c_str( ) );
					every = false;
				}
			}
			const bool all = model.keys_of( "+jump" ) == "ENTER, SPACE, BACKSPACE, TAB, UPARROW, LEFTARROW, DOWNARROW, RIGHTARROW, MOUSE1, MOUSE2, MOUSE3, MOUSE4, MOUSE5, MWHEELUP, MWHEELDOWN";

			// a release or a move isn't a press: the capture keeps waiting.
			os::input_event_t release = key( os::key_t::space );
			release.m_kind            = os::input_kind_t::key_up;
			os::input_event_t move{ };
			move.m_kind = os::input_kind_t::mouse_move;
			game.m_log.clear( );
			const bool waits = model.begin_capture( jump ) && !deliver( release ) && !deliver( move ) && model.capturing( ) && game.m_log.empty( );

			// Escape cancels; Bind Esc binds it.
			const bool cancels = !deliver( key( os::key_t::escape ) ) && !model.capturing( ) && game.m_log.empty( );
			const bool escape  = !model.bind_escape( ) && model.begin_capture( jump ) && model.bind_escape( ) && game.m_log == "bind \"ESCAPE\" \"+jump\";";

			if( !( every && all && waits && cancels && escape ) )
				std::printf( "\n  every=%d all=%d waits=%d cancels=%d escape=%d keys=%s\n", every, all, waits, cancels, escape, model.keys_of( "+jump" ).c_str( ) );
			return every && all && waits && cancels && escape;
		}

		// the pages in Settings: three entries with their summaries, and the
		// console's p2sr_options doing what the page does.
		bool test_screen( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen settings( config, ui );
			fake_game_t              game = sample_game( );
			GameOptionsScreen        screen;
			if( !settings.install( ) || !screen.install( game.sources( ), ui, settings ) )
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
		    { "game options bind parts", test_bind_parts },
		    { "game options values", test_values },
		    { "game options video mode", test_video_mode },
		    { "game options bindings", test_bindings },
		    { "game options capture events", test_capture_events },
		    { "game options screen", test_screen },
		};
	}

	test_table_t game_options_tests( ) noexcept {
		return make_table( tests );
	}
}
