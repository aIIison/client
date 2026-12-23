#include "config.h"
#include "config_file.h"
#include "demos/demo_stamps.h"
#include "display.h"
#include "elements/dropdown.h"
#include "game_options/cvar_rows.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "game_options/held_keys.h"
#include "game_options/old_keys.h"
#include "game_options/remembered_cvar.h"
#include "run/run_mode.h"
#include "files.h"
#include "settings/feature_settings.h"
#include "settings/row_conditions.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "screen_input.h"
#include "settings/settings_screen.h"
#include "test_support.h"
#include "text.h"
#include "tests.h"
#include "ui.h"
#include "ui_backend.h"
#include "window.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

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
			std::string                           m_changed;  // "<variable> <value>;" per row the page set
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

			// the fake game as the model's sources.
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

				sources.m_changed = []( void* context, const char* variable, float value ) {
					char line[ 64 ];
					std::snprintf( line, sizeof( line ), "%s %g;", variable, value );
					static_cast< fake_game_t* >( context )->m_changed += line;
				};

				sources.m_context = this;
				return sources;
			}
		};

		fake_game_t sample_game( ) {
			fake_game_t game;
			game.m_variables = {
			    { "mat_monitorgamma", 2.2f },
			    { "mat_viewportscale", 1.0f },
			    { "r_intensity", 1.0f },
			    { "fps_max", 300.0f },
			    { "mat_vsync", 0.0f },
			    { "mat_antialias", 4.0f },
			    { "mat_forceaniso", 3.0f },
			    { "gpu_level", 3.0f },
			    { "cpu_level", 2.0f },
			    { "mat_motion_blur_enabled", 1.0f },
			    { "cl_fov", 90.0f },
			    { "r_portal_use_pvs_optimization", 1.0f },
			    { "save_screenshot", 1.0f },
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

		// a page's client section joins one of its own (no heading of its own).
		bool slot_joined( const GameOptionsModel& model, page_t page, std::size_t section ) {
			std::size_t count{ };
			const auto* slots = model.client_slots( page, count );

			return section < count && slots[ section ].m_place < 0;
		}

		const option_row_t* row_of( const GameOptionsModel& model, const char* label ) {
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( !model.rows( )[ index ].m_heading && std::strcmp( model.rows( )[ index ].m_label, label ) == 0 )
					return &model.rows( )[ index ];
			}

			return nullptr;
		}

		// the row of an option id; null for none.
		const option_row_t* row_with( const GameOptionsModel& model, std::int32_t id ) {
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( model.rows( )[ index ].m_id == id )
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

		// a key option's keys as their names for people show them ("" for none).
		bool keys_are( const GameOptionsModel& model, const char* command, const char* keys ) {
			const std::string shown = model.key_labels_of( command );
			if( shown != keys ) {
				std::printf( "\n  %s has '%s', expected '%s'\n", command, shown.c_str( ), keys );
				return false;
			}

			return true;
		}

		bool test_bind_parts( ) {
			return settings::bind_has( "+forward; +remote_view", "+remote_view" ) &&
			       settings::bind_has( " +jump ", "+jump" ) && !settings::bind_has( "+jumpscript", "+jump" ) &&
			       !settings::bind_has( "", "+jump" ) &&
			       settings::bind_without( "+forward; +remote_view", "+forward" ) == "+remote_view" &&
			       settings::bind_without( "+jump", "+jump" ).empty( ) &&
			       settings::bind_without( "a;+jump; b", "+jump" ) == "a; b";
		}

		// every value shows what the game holds; an edit sends the stock
		// menu's command and the row follows it.
		bool test_values( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// the values shown.
			const bool shown = value_is( model, "Brightness", "2.2" ) && value_is( model, "FPS cap", "300" ) &&
			                   value_is( model, "Anti-aliasing", "4x MSAA" ) &&
			                   value_is( model, "Anisotropic filtering", "Custom (3)" ) &&
			                   value_is( model, "Shader detail", "Very high" ) &&
			                   value_is( model, "Master volume", "35%" ) &&
			                   value_is( model, "Mouse sensitivity", "0.42" ) && row_of( model, "Raw input" )->m_on &&
			                   !row_of( model, "Invert mouse" )->m_on && !row_of( model, "Vertical sync" )->m_on &&
			                   model.mismatches( ) == 0;

			// a variable the game doesn't have is left out.
			const bool missing = !row_of( model, "Model and texture detail" );

			// changing rows sends commands.
			game.m_log.clear( );
			const std::size_t vsync = model.find( "mat_vsync" );
			const bool        video = model.toggle( vsync ) && game.m_log == "mat_vsync 1;mat_savechanges;" &&
			                   row_of( model, "Vertical sync" )->m_on;
			game.m_log.clear( );
			const bool audio = model.step( model.find( "volume" ), 1 ) && game.m_log == "volume 0.4;" &&
			                   value_is( model, "Master volume", "40%" ) &&
			                   model.set_value( model.find( "volume" ), "75%" ) &&
			                   value_is( model, "Master volume", "75%" ) &&
			                   !model.set_value( model.find( "volume" ), "loud" ) &&
			                   value_is( model, "Master volume", "75%" );
			game.m_log.clear( );
			const bool fps = model.set_value( model.find( "fps_max" ), "144" ) && game.m_log == "fps_max 144;" &&
			                 model.step( model.find( "fps_max" ), -1 ) && value_is( model, "FPS cap", "120" ) &&
			                 model.step( model.find( "fps_max" ), 1 ) && model.step( model.find( "fps_max" ), 1 ) &&
			                 value_is( model, "FPS cap", "165" );
			const bool invert = model.toggle( model.find( "m_pitch" ) ) && row_of( model, "Invert mouse" )->m_on &&
			                    game.m_variables[ "m_pitch" ] < 0.0f;

			// a choice off the list goes to the first one; then it steps on.
			const bool choice = model.step( model.find( "mat_forceaniso" ), 1 ) &&
			                    value_is( model, "Anisotropic filtering", "Off" ) &&
			                    model.step( model.find( "mat_forceaniso" ), -1 ) &&
			                    value_is( model, "Anisotropic filtering", "16x" ) &&
			                    model.step( model.find( "gpu_level" ), 1 ) && value_is( model, "Shader detail", "Low" );

			// the field of view is a plain cvar: no mat_savechanges.
			game.m_log.clear( );
			const std::size_t fov_index = model.find( "cl_fov" );
			const bool        fov       = value_is( model, "Field of view", "90" ) && model.step( fov_index, 1 ) &&
			                 game.m_log == "cl_fov 91;" && value_is( model, "Field of view", "91" ) &&
			                 model.set_value( fov_index, "120" ) && game.m_variables[ "cl_fov" ] == 120.0f;
			const bool matches = model.mismatches( ) == 0;

			// a change made elsewhere shows as a difference until the page reads again.
			game.m_variables[ "sensitivity" ] = 1.5f;
			const bool differs                = model.mismatches( ) == 1;
			model.refresh( );
			const bool again = model.mismatches( ) == 0 && value_is( model, "Mouse sensitivity", "1.50" );

			return shown && missing && video && audio && fps && invert && choice && fov && matches && differs && again;
		}

		// a typed number past an end of its range is moved to that end
		// when the field commits, as the client's own settings do, instead
		// of being refused; text that isn't a number still changes nothing.
		bool test_typed_clamped( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// the options with ranges.
			const std::size_t volume      = model.find( "volume" );
			const std::size_t fov         = model.find( "cl_fov" );
			const std::size_t sensitivity = model.find( "sensitivity" );
			game.m_log.clear( );
			const bool high = model.set_value( volume, "120" ) && game.m_log == "volume 1;" &&
			                  value_is( model, "Master volume", "100%" ) && game.m_variables[ "volume" ] == 1.0f;
			const bool low  = model.set_value( volume, "-5%" ) && value_is( model, "Master volume", "0%" );
			const bool view = model.set_value( fov, "150" ) && value_is( model, "Field of view", "140" ) &&
			                  model.set_value( fov, "40" ) && value_is( model, "Field of view", "45" );
			const bool mouse  = model.set_value( sensitivity, "25" ) && value_is( model, "Mouse sensitivity", "20.00" );
			const bool inside = model.set_value( fov, "100" ) && value_is( model, "Field of view", "100" );
			game.m_log.clear( );
			const bool words = !model.set_value( fov, "wide" ) && game.m_log.empty( ) &&
			                   value_is( model, "Field of view", "100" );

			// the FPS cap is 30 to 999, never uncapped: a typed 0 is 30.
			const std::size_t   fps_max = model.find( "fps_max" );
			const option_row_t* cap_row = row_of( model, "FPS cap" );
			game.m_log.clear( );
			game.m_changed.clear( );
			const bool cap = cap_row && cap_row->m_minimum == 30.0f && cap_row->m_maximum == 999.0f &&
			                 model.set_value( fps_max, "0" ) && game.m_log == "fps_max 30;" &&
			                 game.m_changed == "fps_max 30;" && model.set_value( fps_max, "5000" ) &&
			                 value_is( model, "FPS cap", "999" ) && !model.step( fps_max, 1 ) &&
			                 value_is( model, "FPS cap", "999" ) && model.set_value( fps_max, "35" ) &&
			                 model.step( fps_max, -1 ) && value_is( model, "FPS cap", "30" ) &&
			                 !model.step( fps_max, -1 );

			// say which part failed.
			if( !( high && low && view && mouse && inside && words && cap ) )
				std::printf( "\n  high=%d low=%d view=%d mouse=%d inside=%d words=%d cap=%d\n", high, low, view, mouse,
				             inside, words, cap );

			return high && low && view && mouse && inside && words && cap && model.mismatches( ) == 0;
		}

		// every Video, Audio and Controls row belongs to a sub-section
		// of its page, under that sub-section's heading, and the navigation
		// lists each page's sub-sections in order.
		bool test_sections( ) {
			fake_game_t game = sample_game( );

			// every option the table has, so none is left out.
			game.m_variables[ "gpu_mem_level" ]   = 1.0f;
			game.m_variables[ "cl_viewmodelfov" ] = 60.0f;

			// the client's own menu sound rows.
			game.m_variables[ "p2sr_menu_sounds" ]        = 1.0f;
			game.m_variables[ "p2sr_menu_sounds_volume" ] = 0.8f;
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// the sections.
			const option_section_t* sections = model.sections( );
			const std::size_t       count    = *model.section_count( );
			const auto              listed   = [ & ]( page_t page, std::int32_t index ) -> const char* {
                for( std::size_t entry = 0; entry < count; ++entry ) {
                    if( sections[ entry ].m_page == static_cast< std::int32_t >( page ) &&
                        sections[ entry ].m_index == index )
                        return sections[ entry ].m_label;
                }

                return nullptr;
			};

			// a page's section names.
			const auto names = [ & ]( page_t page ) {
				std::string text;

				for( std::int32_t index = 0; listed( page, index ); ++index )
					text += std::string( index > 0 ? ", " : "" ) + listed( page, index );

				return text;
			};

			// as the navigation lists them.
			const bool navigation = names( page_t::video ) == "Display, Quality, Portal gun" &&
			                        names( page_t::audio ) == "Volume, Voice, Menus" &&
			                        names( page_t::controls ) ==
			                            "Mouse, Movement, Portal gun, Interaction, Run, Practice, Viewsnaps, Demos, "
			                            "Triggers, Coop, Game, Your keys" &&
			                        count == 18;

			// each option's row once, in a listed sub-section, after its heading.
			bool        every   = true;
			std::size_t options = 0;
			const char* heading = nullptr;

			// every row is under a section.
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const option_row_t& row   = model.rows( )[ index ];
				const char*         label = listed( static_cast< page_t >( row.m_page ), row.m_section );

				if( row.m_heading ) {
					heading = label && std::strcmp( label, row.m_label ) == 0 ? label : nullptr;
					continue;
				}

				++options;

				if( !label || label != heading ) {
					std::printf( "\n  %s isn't under its sub-section's heading\n", row.m_label );
					every = false;
				}
			}

			// and every option has a row.
			every = every && options == GameOptionsModel::option_count( );

			const bool found = model.find_section( page_t::controls, "Portal gun" ) == 2 &&
			                   model.find_section( page_t::video, "Voice" ) == -1;
			const bool row = row_of( model, "Fire orange portal" )->m_section == 2 &&
			                 row_of( model, "Zoom" )->m_section == 3 && row_of( model, "Voice volume" )->m_section == 1;

			// say which part failed.
			if( !( navigation && every && found && row ) )
				std::printf( "\n  navigation=%d every=%d found=%d row=%d (%s | %s | %s)\n", navigation, every, found,
				             row, names( page_t::video ).c_str( ), names( page_t::audio ).c_str( ),
				             names( page_t::controls ).c_str( ) );

			return navigation && every && found && row;
		}

		// the display mode isn't known until it is picked; then the size and
		// the mode go out together, as mat_setvideomode takes them.
		bool test_video_mode( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// the resolution shown.
			const bool unknown = value_is( model, "Resolution", "1920 \xC3\x97 1080 (16:9)" ) &&
			                     row_of( model, "Resolution" )->m_disabled &&
			                     value_is( model, "Display mode", "Unknown" ) && !model.step( model.find( "" ), 1 );
			std::size_t resolution = GameOptionsModel::option_count( );
			std::size_t display    = resolution;

			// check the rows.
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const option_row_t& row = model.rows( )[ index ];
				if( std::strcmp( row.m_label, "Resolution" ) == 0 )
					resolution = static_cast< std::size_t >( row.m_id );

				if( std::strcmp( row.m_label, "Display mode" ) == 0 )
					display = static_cast< std::size_t >( row.m_id );
			}

			// one size: nothing to step.
			const bool blocked = !model.step( resolution, 1 ) && game.m_log.empty( );

			// changing the display mode.
			const bool picked = model.step( display, 1 ) &&
			                    game.m_log == "mat_setvideomode 1920 1080 0 0;mat_savechanges;" &&
			                    value_is( model, "Display mode", "Exclusive fullscreen" ) &&
			                    !row_of( model, "Resolution" )->m_disabled;
			game.m_log.clear( );
			const bool larger = model.step( resolution, 1 ) &&
			                    game.m_log == "mat_setvideomode 1920 1200 0 0;mat_savechanges;" &&
			                    value_is( model, "Resolution", "1920 \xC3\x97 1200 (16:10)" );
			game.m_log.clear( );
			const bool borderless = model.step( display, -1 ) &&
			                        game.m_log == "mat_setvideomode 1920 1200 1 1;mat_savechanges;" &&
			                        value_is( model, "Display mode", "Borderless fullscreen" );

			// a size that isn't offered joins the list in its place: the next is the one past it.
			game.m_mode = { 1000, 700, display_mode_t::windowed };
			model.refresh( );
			game.m_log.clear( );
			const bool odd = value_is( model, "Display mode", "Windowed" ) && model.step( resolution, 1 ) &&
			                 game.m_log == "mat_setvideomode 1280 720 1 0;mat_savechanges;";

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

			// a key row and its keys.
			const option_row_t* forward = row_of( model, "Move forward" );
			const bool          shown   = value_is( model, "Jump", "Space, Wheel Down" ) &&
			                   value_is( model, "Move back", "Not bound" ) && forward && forward->m_other_count == 1 &&
			                   std::strcmp( forward->m_others[ 0 ], "W also does Remote view" ) == 0 &&
			                   row_of( model, "Remote view" )->m_other_count == 1 && model.mismatches( ) == 0;

			// capture, cancel, bind, clear.
			const std::size_t jump   = model.find( "+jump" );
			const bool        escape = model.begin_capture( jump ) && value_is( model, "Jump", "Press a key" ) &&
			                    !model.capture_key( settings::key_escape ) && !model.capturing( ) &&
			                    game.m_log.empty( ) && value_is( model, "Jump", "Space, Wheel Down" );

			// E did Use: it does both now, as one bind, and each row shows the other.
			const bool bound = model.begin_capture( jump ) && model.capture_key( settings::key_named( "e" ) ) &&
			                   game.m_log == "bind \"e\" \"+use; +jump\";" &&
			                   value_is( model, "Jump", "E, Space, Wheel Down" ) && value_is( model, "Use", "E" ) &&
			                   std::strcmp( row_of( model, "Jump" )->m_others[ 0 ], "E also does Use" ) == 0 &&
			                   model.keys_of( "+jump" ) == "e, SPACE, MWHEELDOWN" &&
			                   row_of( model, "Jump" )->m_key_count == 3 &&
			                   row_of( model, "Jump" )->m_key_codes[ 1 ] == settings::key_named( "SPACE" ) &&
			                   std::strcmp( row_of( model, "Jump" )->m_key_names[ 2 ], "Wheel Down" ) == 0;
			game.m_log.clear( );

			// a key the action has already sends nothing.
			const bool again = model.begin_capture( jump ) && model.capture_key( settings::key_named( "SPACE" ) ) &&
			                   game.m_log.empty( ) && !model.capturing( );

			// a key that runs something off the list keeps it, and the row shows it as text.
			const bool other =
			    model.begin_capture( model.find( "+use" ) ) && model.capture_key( settings::key_named( "1" ) ) &&
			    game.m_log == "bind \"1\" \"toggle developer; +use\";" &&
			    std::strcmp( row_of( model, "Use" )->m_others[ 0 ], "1 also does toggle developer" ) == 0 &&
			    row_of( model, "Use" )->m_other_count == 2;
			game.m_log.clear( );

			// clearing one action of a shared key keeps the other on it.
			const bool cleared = model.clear_key( model.find( "+forward" ) ) &&
			                     game.m_log == "bind \"w\" \"+remote_view\";" &&
			                     value_is( model, "Move forward", "Not bound" ) &&
			                     value_is( model, "Remote view", "W" ) &&
			                     row_of( model, "Remote view" )->m_other_count == 0;
			game.m_log.clear( );

			// removing one key takes the action off only it; the key keeps the rest.
			const bool removed = model.remove_key( jump, settings::key_named( "e" ) ) &&
			                     game.m_log == "bind \"e\" \"+use\";" &&
			                     value_is( model, "Jump", "Space, Wheel Down" ) &&
			                     !model.remove_key( jump, settings::key_named( "e" ) ) &&
			                     !model.remove_key( jump, settings::key_none );

			// the page reads the engine again when it opens: what it set, and a
			// bind made in the console since.
			game.m_binds[ settings::key_named( "q" ) ] = "+jump";
			model.refresh( );
			const bool kept = value_is( model, "Jump", "Q, Space, Wheel Down" ) && value_is( model, "Use", "1, E" ) &&
			                  value_is( model, "Move forward", "Not bound" ) && model.mismatches( ) == 0;

			// more keys than the row shows one by one are still counted.
			game.m_binds[ settings::key_named( "MOUSE4" ) ] = "+jump";
			game.m_binds[ settings::key_named( "MOUSE5" ) ] = "+jump";
			model.refresh( );
			const bool many = row_of( model, "Jump" )->m_key_count == 5 &&
			                  value_is( model, "Jump", "Q, Space, Mouse 4, Mouse 5, Wheel Down" );

			// say which part failed.
			if( !( shown && escape && bound && again && other && cleared && removed && kept && many ) )
				std::printf(
				    "\n  shown=%d escape=%d bound=%d again=%d other=%d cleared=%d removed=%d kept=%d many=%d log=%s\n",
				    shown, escape, bound, again, other, cleared, removed, kept, many, game.m_log.c_str( ) );

			return shown && escape && bound && again && other && cleared && removed && kept && many;
		}

		// a key's two values for a game option: there, back, and only
		// for a number; a percentage is written as its row shows it. a hold
		// takes its value while down and the other one when let go.
		bool test_switch_value( ) {
			using settings::bind_kind_t;
			fake_game_t           game = sample_game( );
			GameOptionsModel      model( game.sources( ) );
			settings::value_row_t row{ };
			const bool            first = model.press_value( bind_kind_t::values, { "cl_fov", 90.0, 110.0 }, true ) &&
			                   game.m_variables[ "cl_fov" ] == 110.0f;
			const bool second = model.press_value( bind_kind_t::values, { "cl_fov", 90.0, 110.0 }, true ) &&
			                    game.m_variables[ "cl_fov" ] == 90.0f &&
			                    model.press_value( bind_kind_t::values, { "cl_fov", 90.0, 110.0 }, false ) &&
			                    game.m_variables[ "cl_fov" ] == 90.0f;
			const bool volume = model.press_value( bind_kind_t::values, { "volume", 35.0, 70.0 }, true ) &&
			                    std::fabs( game.m_variables[ "volume" ] - 0.7f ) < 0.001f;
			const bool held = model.press_value( bind_kind_t::hold_second, { "cl_fov", 90.0, 110.0 }, true ) &&
			                  game.m_variables[ "cl_fov" ] == 110.0f &&
			                  model.press_value( bind_kind_t::hold_second, { "cl_fov", 90.0, 110.0 }, false ) &&
			                  game.m_variables[ "cl_fov" ] == 90.0f &&
			                  model.press_value( bind_kind_t::hold_first, { "cl_fov", 90.0, 110.0 }, true ) &&
			                  game.m_variables[ "cl_fov" ] == 90.0f &&
			                  model.press_value( bind_kind_t::hold_first, { "cl_fov", 90.0, 110.0 }, false ) &&
			                  game.m_variables[ "cl_fov" ] == 110.0f;

			// a value bind that can't apply.
			const bool none = !model.press_value( bind_kind_t::values, { "mat_vsync", 0.0, 1.0 }, true ) &&
			                  !model.press_value( bind_kind_t::hold_second, { "sv_cheats", 0.0, 1.0 }, true ) &&
			                  !model.value_row( model.find( "mat_vsync" ), row );
			if( !( first && second && volume && held && none ) )
				std::printf( "\n  first=%d second=%d volume=%d held=%d none=%d\n", first, second, volume, held, none );

			return first && second && volume && held && none;
		}

		// the option a row with this label shows; option_count( ) for none.
		std::size_t option_of( const GameOptionsModel& model, const char* label ) {
			const option_row_t* row = row_of( model, label );
			return row ? static_cast< std::size_t >( row->m_id ) : GameOptionsModel::option_count( );
		}

		// sizes as the Resolution list names them, with the usual aspect ratio.
		bool test_resolution_labels( ) {
			char       label[ 48 ];
			const auto named = [ &label ]( std::int32_t width, std::int32_t height, const char* expected ) {
				resolution_label( label, sizeof( label ), width, height );

				if( std::strcmp( label, expected ) == 0 )
					return true;

				std::printf( "\n  %d x %d is '%s', expected '%s'\n", width, height, label, expected );
				return false;
			};

			return named( 1920, 1080, "1920 \xC3\x97 1080 (16:9)" ) && named( 1366, 768, "1366 \xC3\x97 768 (16:9)" ) &&
			       named( 1680, 1050, "1680 \xC3\x97 1050 (16:10)" ) && named( 1024, 768, "1024 \xC3\x97 768 (4:3)" ) &&
			       named( 1280, 1024, "1280 \xC3\x97 1024 (5:4)" ) &&
			       named( 2560, 1080, "2560 \xC3\x97 1080 (21:9)" ) &&
			       named( 3440, 1440, "3440 \xC3\x97 1440 (21:9)" ) &&
			       named( 5120, 1440, "5120 \xC3\x97 1440 (32:9)" ) && named( 1280, 768, "1280 \xC3\x97 768 (5:3)" ) &&
			       named( 1000, 701, "1000 \xC3\x97 701" ) && !aspect_name( 0, 1080 ) && !aspect_name( 1280, 768 );
		}

		// Resolution lists the display's sizes, deduplicated and sorted, with
		// the current one always in; the fixed list when the display can't say.
		bool test_resolution_list( ) {
			fake_game_t game = sample_game( );
			game.m_mode      = { 1600, 1024, display_mode_t::fullscreen };
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// the fixed list, with the current size sorted in.
			const std::size_t resolution = option_of( model, "Resolution" );
			const bool        fallback = model.resolution_count( ) == 14 && model.resolutions( )[ 0 ].m_width == 1280 &&
			                      model.resolutions( )[ 13 ].m_width == 3840 &&
			                      model.choice_count( resolution ) == 14 && model.current_choice( resolution ) == 5;

			// the display's sizes, in any order and with repeats (each refresh
			// rate is its own mode), as os::display_sizes would hand them over.
			os::display_size_t sizes[ os::max_display_sizes ];
			std::size_t        count{ };
			const std::int32_t modes[][ 2 ]{ { 1920, 1080 }, { 800, 600 },  { 1920, 1080 }, { 2560, 1440 },
			                                 { 1280, 720 },  { 1024, 768 }, { 1280, 720 } };

			// collect the display's sizes.
			for( const auto& mode : modes )
				os::add_display_size( sizes, os::max_display_sizes, count, mode[ 0 ], mode[ 1 ] );

			// and give them to the model.
			model.set_display_sizes( sizes, count );
			model.refresh( );

			// the labels.
			char       label[ 48 ];
			const bool display = model.resolution_count( ) == 6 && model.resolutions( )[ 0 ].m_width == 800 &&
			                     model.resolutions( )[ 3 ].m_width == 1600 &&
			                     model.resolutions( )[ 5 ].m_width == 2560 && model.current_choice( resolution ) == 3 &&
			                     model.choice_label( resolution, 4, label, sizeof( label ) ) &&
			                     std::strcmp( label, "1920 \xC3\x97 1080 (16:9)" ) == 0 &&
			                     !model.choice_label( resolution, 6, label, sizeof( label ) );

			// none read: back to the fixed list.
			model.set_display_sizes( nullptr, 0 );
			model.refresh( );
			const bool again = model.resolution_count( ) == 14;

			return fallback && display && again;
		}

		// a dropdown's pick runs exactly what stepping to the same entry runs.
		bool test_choose( ) {
			fake_game_t      stepped_game = sample_game( );
			fake_game_t      chosen_game  = sample_game( );
			GameOptionsModel stepped( stepped_game.sources( ) );
			GameOptionsModel chosen( chosen_game.sources( ) );
			stepped.refresh( );
			chosen.refresh( );

			// Anti-aliasing holds 4x MSAA (2): the next is 8x MSAA (3).
			const std::size_t antialias = stepped.find( "mat_antialias" );
			const bool        list = chosen.choice_count( antialias ) == 4 && chosen.current_choice( antialias ) == 2;
			const bool        same = stepped.step( antialias, 1 ) && chosen.choose( antialias, 3 ) &&
			                  stepped_game.m_log == chosen_game.m_log &&
			                  chosen_game.m_log == "mat_antialias 8;mat_savechanges;" &&
			                  value_is( chosen, "Anti-aliasing", "8x MSAA" ) && !chosen.choose( antialias, 4 );

			// the display mode and the size go out together, as the arrows sent them.
			stepped_game.m_log.clear( );
			chosen_game.m_log.clear( );
			const std::size_t display = option_of( chosen, "Display mode" );
			const bool        unknown = chosen.current_choice( display ) == 3 &&
			                     chosen.choice_count( option_of( chosen, "Resolution" ) ) == 0;
			const bool video = stepped.step( display, 1 ) && chosen.choose( display, 0 ) &&
			                   stepped_game.m_log == chosen_game.m_log &&
			                   chosen_game.m_log == "mat_setvideomode 1920 1080 0 0;mat_savechanges;";
			stepped_game.m_log.clear( );
			chosen_game.m_log.clear( );
			const std::size_t resolution = option_of( chosen, "Resolution" );
			const std::size_t current    = chosen.current_choice( resolution );
			const bool        sized      = stepped.step( resolution, 1 ) && chosen.choose( resolution, current + 1 ) &&
			                   stepped_game.m_log == chosen_game.m_log &&
			                   chosen_game.m_log == "mat_setvideomode 1920 1200 0 0;mat_savechanges;";

			// rows that aren't choices have no list.
			const bool others = chosen.choice_count( chosen.find( "volume" ) ) == 0 &&
			                    chosen.choice_count( chosen.find( "+jump" ) ) == 0 &&
			                    !chosen.choose( chosen.find( "volume" ), 0 );

			// say which part failed.
			if( !( list && same && unknown && video && sized && others ) )
				std::printf( "\n  list=%d same=%d unknown=%d video=%d sized=%d others=%d log=%s\n", list, same, unknown,
				             video, sized, others, chosen_game.m_log.c_str( ) );

			return list && same && unknown && video && sized && others;
		}

		// installing reads nothing of the game; fill makes the rows
		// before any page opened, as the client does once the main menu shows.
		bool test_screen_fill( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen settings( config, ui );
			fake_game_t              game = sample_game( );
			GameOptionsScreen        screen;
			screen.fill( );

			// install the screen.
			if( !settings.install( ) || !screen.install( game.sources( ), ui, settings ) )
				return false;

			// rows come with fill.
			const bool empty = *screen.model( ).row_count( ) == 0;
			screen.fill( );
			const bool filled = *screen.model( ).row_count( ) > 0 &&
			                    value_is( screen.model( ), "Anti-aliasing", "4x MSAA" );
			screen.remove( );

			return empty && filled;
		}

		// the pages' choice rows open the dropdown over the model: the keys
		// pick what the arrows stepped to, Left and Right still step.
		bool test_screen_dropdown( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen settings( config, ui );
			fake_game_t              game = sample_game( );
			GameOptionsScreen        screen;

			// install the screen.
			if( !settings.install( ) || !screen.install( game.sources( ), ui, settings ) )
				return false;

			// refresh through the console command.
			std::string printed;
			const auto  print = []( void* context, const char* line ) {
                *static_cast< std::string* >( context ) += line;
			};

			const char* refresh[]{ "p2sr_options", "refresh" };
			screen.command( 2, refresh, print, &printed );

			// the dropdown of a choice row.
			const GameOptionsModel& model     = screen.model( );
			Dropdown&               dropdown  = screen.dropdown( );
			const auto              antialias = static_cast< std::int32_t >( model.find( "mat_antialias" ) );
			const bool listed = dropdown.open( antialias ) && dropdown.count( ) == 4 && dropdown.highlighted( ) == 2 &&
			                    std::strcmp( dropdown.label( 3 ), "8x MSAA" ) == 0;
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::enter, -1, 0 );
			const bool picked = game.m_log == "mat_antialias 8;mat_savechanges;" &&
			                    value_is( model, "Anti-aliasing", "8x MSAA" ) && !dropdown.showing( );
			game.m_log.clear( );

			// arrows step it.
			dropdown.key( antialias, ui_key::left );
			const bool stepped = game.m_log == "mat_antialias 4;mat_savechanges;";

			// Resolution waits for a display mode; key and number rows have no list.
			const bool closed = !dropdown.open( static_cast< std::int32_t >( option_of( model, "Resolution" ) ) ) &&
			                    !dropdown.open( static_cast< std::int32_t >( model.find( "volume" ) ) ) &&
			                    !dropdown.open( static_cast< std::int32_t >( model.find( "+jump" ) ) );

			// leaving the page closes an open list.
			dropdown.open( antialias );
			screen.close( );
			const bool left = !dropdown.showing( );
			screen.remove( );

			return listed && picked && stepped && closed && left;
		}

		// a capture takes the events the game window delivers, the way the UI
		// hands them over: Space, Enter, Tab, the arrows, Backspace, both wheel
		// directions and the five mouse buttons each bind, and Jump ends up with
		// all of them. Escape cancels.
		bool test_capture_events( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );
			const std::size_t jump = model.find( "+jump" );

			// a key event.
			const auto key = []( os::key_t key ) {
				os::input_event_t event{ };
				event.m_kind = os::input_kind_t::key_down;
				event.m_key  = key;

				return event;
			};

			// a mouse button event.
			const auto button = []( std::int32_t button ) {
				os::input_event_t event{ };
				event.m_kind   = os::input_kind_t::mouse_down;
				event.m_button = button;

				return event;
			};

			// a wheel event.
			const auto wheel = []( float notches ) {
				os::input_event_t event{ };
				event.m_kind  = os::input_kind_t::mouse_wheel;
				event.m_wheel = notches;

				return event;
			};

			// an input and the key it should bind.
			struct case_t {
				os::input_event_t m_event;
				const char*       m_name;
			};

			// every kind of input.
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

			// capture each.
			bool every = true;

			// and check the bind.
			for( const case_t& entry : cases ) {
				game.m_log.clear( );
				const std::string expected = std::string( "bind \"" ) + entry.m_name + "\" \"+jump\";";
				if( !model.begin_capture( jump ) || !deliver( entry.m_event ) || game.m_log != expected ||
				    model.capturing( ) ) {
					std::printf( "\n  %s didn't bind: %s\n", entry.m_name, game.m_log.c_str( ) );
					every = false;
				}
			}

			// all of them stay bound.
			const bool all = model.keys_of( "+jump" ) ==
			                 "ENTER, SPACE, BACKSPACE, TAB, UPARROW, LEFTARROW, DOWNARROW, RIGHTARROW, MOUSE1, MOUSE2, "
			                 "MOUSE3, MOUSE4, MOUSE5, MWHEELUP, MWHEELDOWN";

			// a release or a move isn't a press: the capture keeps waiting.
			os::input_event_t release = key( os::key_t::space );
			release.m_kind            = os::input_kind_t::key_up;
			os::input_event_t move{ };
			move.m_kind = os::input_kind_t::mouse_move;
			game.m_log.clear( );
			const bool waits = model.begin_capture( jump ) && !deliver( release ) && !deliver( move ) &&
			                   model.capturing( ) && game.m_log.empty( );

			// escape only cancels.
			const bool cancels = !deliver( key( os::key_t::escape ) ) && !model.capturing( ) && game.m_log.empty( );

			// say which part failed.
			if( !( every && all && waits && cancels ) )
				std::printf( "\n  every=%d all=%d waits=%d cancels=%d keys=%s\n", every, all, waits, cancels,
				             model.keys_of( "+jump" ).c_str( ) );

			return every && all && waits && cancels;
		}

		// the pages in Settings: three entries with their summaries, and the
		// console's p2sr_options doing what the page does.
		bool test_screen( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen settings( config, ui );
			fake_game_t              game = sample_game( );
			GameOptionsScreen        screen;

			// install the screen.
			if( !settings.install( ) || !screen.install( game.sources( ), ui, settings ) )
				return false;

			// its three pages.
			const bool pages = settings.page_count( ) == 3 &&
			                   std::strcmp( settings.pages( )[ 0 ].m_id, "video" ) == 0 &&
			                   std::strcmp( settings.pages( )[ 2 ].m_label, "Controls" ) == 0;

			// refresh through the console command.
			std::string printed;
			const auto  print = []( void* context, const char* line ) {
                *static_cast< std::string* >( context ) += std::string( line ) + "\n";
			};

			const char* refresh[]{ "p2sr_options", "refresh" };
			screen.command( 2, refresh, print, &printed );

			// set and check through it.
			const char* set[]{ "p2sr_options", "set", "volume", "50" };
			const char* check[]{ "p2sr_options", "check" };
			const char* bind[]{ "p2sr_options", "bind", "+jump", "SPACE" };
			const char* keys[]{ "p2sr_options", "keys", "+jump" };
			printed.clear( );
			screen.command( 4, set, print, &printed );
			screen.command( 2, check, print, &printed );
			screen.command( 4, bind, print, &printed );
			screen.command( 3, keys, print, &printed );
			const bool console =
			    printed ==
			        "[p2sr] game options: set volume to 50\n[p2sr] game options: 0 values differ from the game's\n"
			        "[p2sr] game options: bound SPACE to +jump\n[p2sr] game options: +jump is on: SPACE\n" &&
			    game.m_variables[ "volume" ] == 0.5f;

			// remove closes.
			screen.remove( );
			const bool removed = !screen.showing( );

			return pages && console && removed;
		}

		// Settings' search finds every page's rows, before any page
		// was opened: a match opens its page at its sub-section with the row
		// highlighted, and picking a sub-section ends the highlight.
		bool test_settings_search( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen settings( config, ui );
			fake_game_t              game = sample_game( );
			GameOptionsScreen        screen;
			config.add( { "sample_scale", "client", "Sample", "Sample scale", "A row of the list.",
			              setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );

			// install and open.
			if( !settings.install( ) || !screen.install( game.sources( ), ui, settings ) || !settings.open( ) )
				return false;

			// search finds a game option.
			settings.set_query( "anti-aliasing" );
			const settings::SettingsSearch&  search = settings.search( );
			const settings::search_result_t* match  = search.first_match( );
			const bool found = match && match->m_page == 0 && std::strcmp( match->m_label, "Anti-aliasing" ) == 0 &&
			                   std::strcmp( search.results( )[ 0 ].m_label, "Video" ) == 0 &&
			                   std::strcmp( search.results( )[ 1 ].m_label, "Quality" ) == 0;

			// opening the result highlights it.
			const std::size_t  antialias = screen.model( ).find( "mat_antialias" );
			const std::int32_t quality   = screen.model( ).find_section( page_t::video, "Quality" );
			const bool         opened = match && settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                    ui.showing( GameOptionsScreen::screen_ids[ 0 ] ) &&
			                    !ui.showing( settings::SettingsScreen::screen_id ) &&
			                    screen.highlight( ) == static_cast< std::int32_t >( antialias ) && quality > 0;

			// another page's rows, by their help text; the keys on Controls too.
			settings.show( -1 );
			settings.set_query( "music" );
			const settings::search_result_t* music = settings.search( ).first_match( );
			const bool                       audio = music && music->m_page == 1 &&
			                   screen.highlight( ) == static_cast< std::int32_t >( antialias );
			settings.set_query( "jump" );
			const settings::search_result_t* jump  = settings.search( ).first_match( );
			const bool                       binds = jump && jump->m_page == 2 &&
			                   jump->m_item == static_cast< std::int32_t >( screen.model( ).find( "+jump" ) );

			// picking a section ends that.
			screen.select_section( 0 );
			const bool ended = screen.highlight( ) == -1;

			// a search from one of these pages is the same one: another
			// page's row, by its variable, then a row of the list.
			screen.open( page_t::audio );
			settings.set_query( "fps_max" );
			const settings::search_result_t* cap   = settings.search( ).first_match( );
			const bool                       other = cap && std::strcmp( cap->m_label, "FPS cap" ) == 0 &&
			                   settings.open_result( static_cast< std::size_t >( cap->m_index ) ) &&
			                   ui.showing( GameOptionsScreen::screen_ids[ 0 ] ) &&
			                   !ui.showing( GameOptionsScreen::screen_ids[ 1 ] );
			settings.set_query( "sample scale" );
			const settings::search_result_t* scale = settings.search( ).first_match( );
			const bool                       list  = scale && scale->m_page == -1 &&
			                  settings.open_result( static_cast< std::size_t >( scale->m_index ) ) &&
			                  ui.showing( settings::SettingsScreen::screen_id ) &&
			                  !ui.showing( GameOptionsScreen::screen_ids[ 0 ] ) &&
			                  settings.highlight( ) == static_cast< std::int32_t >( config.find( "sample_scale" ) );

			// picking a sub-section, or leaving the page, ends a search.
			screen.open( page_t::controls );
			settings.set_query( "jump" );
			screen.select_section( 1 );
			const bool picked = !settings.search( ).searching( );
			settings.set_query( "jump" );
			screen.close( );
			const bool left = !settings.search( ).searching( );
			screen.remove( );

			return found && opened && audio && binds && ended && other && list && picked && left;
		}

		// the FOVs kept in the client's own config, off the Settings
		// screen: nothing to restore at first, the range is the Video row's,
		// an unchanged value isn't written again, and it is there after the
		// config loads again. the portal gun's is kept beside it.
		bool test_remembered_options( ) {
			TempFolder folder{ "remembered_options" };
			char       line[ 32 ]{ };
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				RememberedCvar fov;

				if( fov.restore_command( line, sizeof( line ) ) || fov.remember( 105.0f ) || fov.cvar( ) ||
				    !fov.install( config, remembered_fov ) )
					return false;

				const bool empty = !fov.restore_command( line, sizeof( line ) ) && fov.remembered( ) == 0.0f &&
				                   std::strcmp( fov.cvar( ), "cl_fov" ) == 0;
				const bool ranged = !fov.remember( 30.0f ) && !fov.remember( 200.0f ) && fov.remembered( ) == 0.0f;
				const bool kept   = fov.remember( 105.0f ) && !fov.remember( 105.0f ) &&
				                  fov.restore_command( line, sizeof( line ) ) && std::strcmp( line, "cl_fov 105" ) == 0;
				const bool cramped = !fov.restore_command( line, 4 );
				const bool hidden  = std::strchr( remembered_fov.m_setting, '.' ) != nullptr &&
				                    config.find( remembered_fov.m_setting ) != invalid_setting;
				const bool twice = fov.install( config, remembered_fov ) && fov.remembered( ) == 105.0f;

				// the portal gun's: its own hidden setting, cvar and range (40 to 90).
				RememberedCvar viewmodel;
				const bool     gun = viewmodel.install( config, remembered_viewmodel_fov ) &&
				                 viewmodel.remembered( ) == 0.0f && !viewmodel.remember( 105.0f ) &&
				                 !viewmodel.remember( 35.0f ) && viewmodel.remember( 70.0f ) &&
				                 viewmodel.restore_command( line, sizeof( line ) ) &&
				                 std::strcmp( line, "cl_viewmodelfov 70" ) == 0 &&
				                 std::strchr( remembered_viewmodel_fov.m_setting, '.' ) != nullptr &&
				                 fov.remembered( ) == 105.0f;

				// the FPS cap the same way, from 30 to 999: load_uncap's 0
				// during a load is never kept. it needs no hold row.
				RememberedCvar fps;
				const bool     cap = fps.install( config, remembered_fps_max ) && !fps.remember( 0.0f ) &&
				                 !fps.remember( 29.0f ) && !fps.remember( 1000.0f ) && fps.remember( 144.0f ) &&
				                 fps.restore_command( line, sizeof( line ) ) &&
				                 std::strcmp( line, "fps_max 144" ) == 0 &&
				                 std::strchr( remembered_fps_max.m_setting, '.' ) != nullptr;
				bool unheld = false;

				for( const kept_option_t& option : kept_options )
					unheld = unheld || ( option.m_option == &remembered_fps_max && option.m_hold == feature_t::count );

				if( !( empty && ranged && kept && cramped && hidden && twice && gun && cap && unheld ) ) {
					std::printf( "  empty=%d ranged=%d kept=%d cramped=%d hidden=%d twice=%d gun=%d cap=%d unheld=%d\n",
					             empty, ranged, kept, cramped, hidden, twice, gun, cap, unheld );

					return false;
				}

				// the Client's save, at its next save point.
				config.save( );
			}

			// a kept value is remembered.
			Config         config;
			RememberedCvar fov;
			RememberedCvar viewmodel;
			RememberedCvar fps;

			return config.load( folder.path( ) ) && fov.install( config, remembered_fov ) &&
			       fov.remembered( ) == 105.0f && fov.restore_command( line, sizeof( line ) ) &&
			       std::strcmp( line, "cl_fov 105" ) == 0 && viewmodel.install( config, remembered_viewmodel_fov ) &&
			       viewmodel.remembered( ) == 70.0f && fps.install( config, remembered_fps_max ) &&
			       fps.remembered( ) == 144.0f;
		}

		// the portal visibility and save screenshot rows are Video toggles
		// the client owns: off with nothing saved (the game's own 1 is not kept),
		// the "set it off" command is always there, and only a row changes them.
		bool test_owned_options( ) {
			TempFolder folder{ "owned_options" };
			char       line[ 64 ]{ };
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				RememberedCvar pvs;
				RememberedCvar shot;
				const bool     fresh = pvs.install( config, remembered_portal_pvs ) &&
				                   shot.install( config, remembered_save_screenshot ) && pvs.owned( ) &&
				                   shot.owned( ) && pvs.remembered( ) == 0.0f && shot.remembered( ) == 0.0f &&
				                   pvs.restore_command( line, sizeof( line ) ) &&
				                   std::strcmp( line, "r_portal_use_pvs_optimization 0" ) == 0 &&
				                   shot.restore_command( line, sizeof( line ) ) &&
				                   std::strcmp( line, "save_screenshot 0" ) == 0;

				const bool kept = !pvs.remember( 2.0f ) && pvs.remember( 1.0f ) &&
				                  pvs.restore_command( line, sizeof( line ) ) &&
				                  std::strcmp( line, "r_portal_use_pvs_optimization 1" ) == 0 &&
				                  shot.remember( 1.0f ) && shot.remember( 0.0f ) &&
				                  shot.restore_command( line, sizeof( line ) ) &&
				                  std::strcmp( line, "save_screenshot 0" ) == 0;
				if( !fresh || !kept )
					return false;

				config.save( );
			}

			// and another.
			Config         config;
			RememberedCvar pvs;
			RememberedCvar shot;
			const bool     restart = config.load( folder.path( ) ) && pvs.install( config, remembered_portal_pvs ) &&
			                     shot.install( config, remembered_save_screenshot ) && pvs.remembered( ) == 1.0f &&
			                     shot.remembered( ) == 0.0f;

			// both rows are Video toggles that send the cvar, whatever the game held.
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );
			const bool rows = row_of( model, "Portal visibility optimization" ) &&
			                  row_of( model, "Screenshots with saves" ) &&
			                  row_of( model, "Portal visibility optimization" )->m_on &&
			                  model.toggle( model.find( "r_portal_use_pvs_optimization" ) ) &&
			                  game.m_variables[ "r_portal_use_pvs_optimization" ] == 0.0f &&
			                  model.toggle( model.find( "save_screenshot" ) ) &&
			                  game.m_variables[ "save_screenshot" ] == 0.0f;

			// restart rows of the kept options.
			int held = 0;

			// each one.
			for( const kept_option_t& option : kept_options ) {
				if( ( option.m_option == &remembered_portal_pvs || option.m_option == &remembered_save_screenshot ) &&
				    option.m_hold == feature_t::count )
					++held;
			}

			// say which part failed.
			if( !( restart && rows && held == 2 ) )
				std::printf( "  restart=%d rows=%d held=%d\n", restart, rows, held );

			return restart && rows && held == 2;
		}

		// every key a player binds is a game bind on the Controls page,
		// the client's actions too, after the mouse, and no other page
		// has one.
		bool test_keys_on_controls( ) {
			fake_game_t game                           = sample_game( );
			game.m_binds[ settings::key_named( "r" ) ] = "p2sr_restart";
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// the Controls page holds only binds.
			bool        only_binds = true;
			std::size_t keys{ };

			// check its rows.
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const option_row_t& row = model.rows( )[ index ];
				if( row.m_heading )
					continue;

				const bool key = row.m_kind == static_cast< std::int32_t >( option_kind_t::key );
				only_binds = only_binds && ( !key || row.m_page == static_cast< std::int32_t >( page_t::controls ) );
				keys += key ? 1 : 0;
			}

			// the client's commands among them.
			const char* const client[]{ "p2sr_restart",
			                            "p2sr_practice save_bookmark",
			                            "p2sr_practice load_bookmark",
			                            "p2sr_practice save_savestate",
			                            "p2sr_practice load_savestate",
			                            "p2sr_practice noclip",
			                            "p2sr_practice timescale",
			                            "p2sr_practice restart_segment",
			                            "p2sr_practice loop_bookmarks",
			                            "p2sr_practice loop_splits",
			                            "p2sr_practice slot_serial",
			                            "p2sr_trigger edit",
			                            "p2sr_trigger zone",
			                            "toggleconsole" };
			bool              all = true;

			// all present.
			for( const char* command : client )
				all = all && model.find( command ) != GameOptionsModel::option_count( );

			// every old key setting's command has its row there.
			for( const old_key_t& old : old_keys )
				all = all && model.find( old.m_command ) != GameOptionsModel::option_count( );

			// with their keys.
			const bool restart = model.keys_of( "p2sr_restart" ) == "r" && row_of( model, "Restart" ) &&
			                     !row_of( model, "Restart" )->m_conflict;

			return only_binds && keys > 13 && all && restart;
		}

		// Your keys is a sub-section of Controls, listed even while no
		// key is bound, its heading's note saying so; the Setting binds and
		// Custom actions sub-sections are gone into it.
		bool test_keys_section( ) {
			fake_game_t game = sample_game( );
			game.m_binds.clear( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );
			const std::int32_t  section = model.find_section( page_t::controls, GameOptionsModel::keys_section );
			const option_row_t* heading{ };

			// find the section's heading.
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const option_row_t& row = model.rows( )[ index ];
				if( row.m_heading && row.m_section == section &&
				    row.m_page == static_cast< std::int32_t >( page_t::controls ) )
					heading = &row;
			}

			// an empty section says so.
			const bool empty = section > 0 && heading &&
			                   std::strcmp( heading->m_note, GameOptionsModel::no_keys ) == 0 &&
			                   model.find_section( page_t::controls, "Setting binds" ) < 0 &&
			                   model.find_section( page_t::controls, "Custom actions" ) < 0;

			// a bind picked from a row's menu waits there for its key.
			const std::size_t   added   = model.add_setting_bind( "+p2sr_setting_on feature_hud" );
			const option_row_t* waiting = row_with( model, static_cast< std::int32_t >( added ) );

			// a waiting option is listed.
			const bool listed =
			    added != GameOptionsModel::no_option && waiting && waiting->m_section == section &&
			    std::strcmp( waiting->m_label, "Not bound" ) == 0 &&
			    waiting->m_kind == static_cast< std::int32_t >( option_kind_t::bound ) &&
			    model.begin_capture( added ) && row_with( model, static_cast< std::int32_t >( added ) )->m_capturing &&
			    model.capture_key( settings::key_named( "k" ) ) &&
			    !row_with( model, static_cast< std::int32_t >( added ) ) && row_of( model, "K" ) &&
			    std::strcmp( row_of( model, "K" )->m_description, "feature_hud: on while held \xC2\xB7 Settings" ) == 0;
			if( !( empty && listed ) )
				std::printf( "\n  empty=%d listed=%d\n", empty, listed );

			return empty && listed;
		}

		// Your keys lists each bound key once, its jobs in plain words
		// and where each was set up, in the order a player scans the keys; a
		// key doing several things on one press is a conflict, a custom
		// action's remap of it isn't.
		bool test_key_jobs( ) {
			bind_table_t binds;
			const auto   bind = [ &binds ]( const char* key, const char* command ) {
                copy_text( binds.m_commands[ static_cast< std::size_t >( settings::key_named( key ) ) ].data( ),
				             max_bind_length, command );
			};

			// binds of every sort.
			bind( "SPACE", "+jump" );
			bind( "w", "+forward; +remote_view" );
			bind( "g", "p2sr_setting_toggle fullbright" );
			bind( "h", "+p2sr_setting_second cl_fov 90 110" );
			bind( "c", "+p2sr_action 2" );
			bind( "MWHEELUP", "+jump" );
			bind( "F5", "jpeg" );
			bind( "ALT", "+p2sr_setting_on slow_walk" );
			bind( "1", "+jump; p2sr_setting_toggle fullbright; +p2sr_action 2" );
			bind( "`", "toggleconsole" );
			bind( "PAUSE", "pause" );
			const std::vector< key_remap_t > remaps{ { settings::key_named( "MWHEELUP" ), "+duck", 2, 0, "Scroll" },
			                                         { settings::key_named( "MWHEELDOWN" ), "+use", 3, 1, "Other" },
			                                         { settings::key_named( "MWHEELDOWN" ), "+duck", 4, 0, "Third" } };
			const auto                       text = []( void*, const std::string& command, key_text_t& named ) {
                // clang-format off: a table.
                const std::map< std::string, std::string > rows{
				                          { "+jump", "Jump" },
				                          { "+forward", "Move forward" },
				                          { "+duck", "Duck" },
				                          { "p2sr_setting_toggle fullbright", "Fullbright: toggle" },
				                          { "+p2sr_setting_second cl_fov 90 110", "Field of view: 110 while held, else 90" },
				                          { "+p2sr_action 2", "Crouch" },
				                          { "+p2sr_setting_on slow_walk", "Slow walk" },
				                          { "toggleconsole", "Console" } };
                // clang-format on
                const auto found = rows.find( command );
                if( found == rows.end( ) )
                    return false;
                named.m_label = found->second;
                named.m_own   = command == "+p2sr_setting_on slow_walk";
                named.m_where = command == "p2sr_setting_toggle fullbright" ? "Practice" : "";

                return true;
			};

			// the keys as listed.
			const std::vector< bound_key_t > keys = bound_keys( binds, remaps, text, nullptr );
			const auto                       key  = [ &keys ]( const char* name ) -> const bound_key_t* {
                for( const bound_key_t& found : keys ) {
                    if( found.m_code == settings::key_named( name ) )
                        return &found;
                }

                std::printf( "\n  no key %s\n", name );
                return nullptr;
			};

			// one entry's name, text and note.
			const auto is = [ &key ]( const char* name, const char* what, const char* note ) {
				const bound_key_t* found = key( name );
				if( found && found->m_what == what && found->m_note == note )
					return true;

				std::printf( "\n  %s: '%s' / '%s'\n", name, found ? found->m_what.c_str( ) : "",
				             found ? found->m_note.c_str( ) : "" );

				return false;
			};

			// one entry per key, its jobs together, the remaps as plain text.
			const bool entries =
			    keys.size( ) == 12 && is( "SPACE", "Jump \xC2\xB7 Controls", "" ) &&
			    is( "w", "Move forward \xC2\xB7 Controls, +remote_view \xC2\xB7 Console or cfg",
			        "Both run on each press" ) &&
			    is( "g", "Fullbright: toggle \xC2\xB7 Practice", "" ) &&
			    is( "h", "Field of view: 110 while held, else 90 \xC2\xB7 Settings", "" ) &&
			    is( "c", "Crouch \xC2\xB7 Custom action", "" ) && is( "F5", "jpeg \xC2\xB7 Console or cfg", "" ) &&
			    is( "ALT", "Slow walk \xC2\xB7 Controls", "" ) &&
			    is( "1", "Jump \xC2\xB7 Controls, Fullbright: toggle \xC2\xB7 Practice, Crouch \xC2\xB7 Custom action",
			        "All 3 run on each press" ) &&
			    is( "MWHEELUP", "Jump \xC2\xB7 Controls; Scroll makes it Duck while on", "" ) &&
			    is( "MWHEELDOWN", "Other makes it +use while on; Third makes it Duck while on",
			        "2 custom actions remap it: the one turned on last wins" );

			// what Go to opens, job by job.
			const bound_key_t* fov    = key( "h" );
			const bound_key_t* crouch = key( "c" );
			const bound_key_t* slow   = key( "ALT" );
			const bound_key_t* jpeg   = key( "F5" );
			const bound_key_t* wheel  = key( "MWHEELUP" );
			const bool         jobs   = fov && fov->m_jobs[ 0 ].m_source == key_source_t::setting &&
			                  fov->m_jobs[ 0 ].m_target == "cl_fov" && crouch && crouch->m_jobs[ 0 ].m_action == 2 &&
			                  slow && slow->m_jobs[ 0 ].m_source == key_source_t::game &&
			                  slow->m_jobs[ 0 ].m_target == "+p2sr_setting_on slow_walk" && jpeg &&
			                  !owned( jpeg->m_jobs[ 0 ] ) && wheel && wheel->m_jobs.size( ) == 2 &&
			                  wheel->m_jobs[ 1 ].m_source == key_source_t::remap && wheel->m_jobs[ 1 ].m_action == 2 &&
			                  owned( wheel->m_jobs[ 1 ] );

			// letters, digits, named keys (` and Pause among them), the mouse last.
			std::string order;

			// the order of the keys.
			for( const bound_key_t& found : keys )
				order += std::string{ settings::engine_key_name( found.m_code ) } + " ";

			const bool ordered = order == "c g h w 1 ` SPACE PAUSE ALT F5 MWHEELUP MWHEELDOWN " ||
			                     ( std::printf( "\n  order %s\n", order.c_str( ) ), false );

			return entries && jobs && ordered;
		}

		// a Your keys entry's Change key moves all its jobs to the key
		// pressed (one undoable edit for the binds), Clear takes them all off,
		// and a remap goes to its action's step.
		struct remap_game_t : fake_game_t {
			std::vector< key_remap_t > m_remaps;
			std::string                m_moves;  // "<action> <step> <code>;" per remap change

			// the sources with remaps.
			sources_t remap_sources( ) {
				sources_t made   = sources( );
				made.m_key_remap = []( void* context, std::size_t index, key_remap_t& remap ) {
					const auto& game = *static_cast< remap_game_t* >( static_cast< fake_game_t* >( context ) );
					if( index >= game.m_remaps.size( ) )
						return false;

					remap = game.m_remaps[ index ];
					return true;
				};

				made.m_remap_key = []( void* context, std::uint32_t action, std::size_t step, std::int32_t code ) {
					auto& game = *static_cast< remap_game_t* >( static_cast< fake_game_t* >( context ) );
					game.m_moves += std::to_string( action ) + " " + std::to_string( step ) + " " +
					                std::to_string( code ) + ";";

					return true;
				};

				return made;
			}
		};

		bool test_key_job_actions( ) {
			remap_game_t game;
			game.m_binds = { { settings::key_named( "SPACE" ), "+jump" },
			                 { settings::key_named( "w" ), "+forward; +use" },
			                 { settings::key_named( "e" ), "+attack" },
			                 { settings::key_named( "MWHEELUP" ), "+jump" } };
			game.m_remaps.push_back( { settings::key_named( "MWHEELUP" ), "+duck", 4, 1, "Scroll" } );
			GameOptionsModel model( game.remap_sources( ) );
			model.refresh( );

			// an entry's option by its key.
			const auto option_of = [ &model ]( const char* key ) {
				for( std::size_t option = GameOptionsModel::key_base; model.bound_key( option ); ++option ) {
					if( model.bound_key( option )->m_code == settings::key_named( key ) )
						return option;
				}

				return GameOptionsModel::no_option;
			};

			// the rows: the key, its jobs, the conflict flagged, a remap not.
			const option_row_t* both  = row_of( model, "W" );
			const option_row_t* space = row_of( model, "Space" );
			const option_row_t* wheel = row_of( model, "Wheel Up" );
			const bool          rows =
			    both && both->m_conflict &&
			    std::strcmp( both->m_description, "Move forward, Use \xC2\xB7 Controls" ) == 0 && both->m_owned &&
			    space && std::strcmp( space->m_description, "Jump \xC2\xB7 Controls" ) == 0 && !space->m_conflict &&
			    space->m_kind == static_cast< std::int32_t >( option_kind_t::bound ) &&
			    std::strcmp( model.name_of( static_cast< std::size_t >( space->m_id ) ), "SPACE" ) == 0 && wheel &&
			    !wheel->m_conflict &&
			    std::strcmp( wheel->m_description, "Jump \xC2\xB7 Controls; Scroll makes it Duck while on" ) == 0;

			// Change key moves the key's jobs, keeping what the new key did; Undo moves them back.
			game.m_log.clear( );
			const bool moved =
			    model.begin_capture( option_of( "w" ) ) && model.capture_key( settings::key_named( "e" ) ) &&
			    game.m_log == "bind \"e\" \"+attack; +forward\";bind \"e\" \"+attack; +forward; +use\";unbind \"w\";" &&
			    game.m_binds[ settings::key_named( "w" ) ].empty( ) && model.can_undo( ) && model.undo( ) &&
			    game.m_binds[ settings::key_named( "w" ) ] == "+forward; +use" &&
			    game.m_binds[ settings::key_named( "e" ) ] == "+attack";

			// Clear takes all of a key's jobs off it: the bind, and the remap's step.
			const std::string expected = "4 1 " + std::to_string( settings::key_named( "MWHEELDOWN" ) ) + ";4 1 0;";

			// clearing a key takes its row.
			const bool cleared =
			    model.clear_key( option_of( "SPACE" ) ) && game.m_binds[ settings::key_named( "SPACE" ) ].empty( ) &&
			    keys_are( model, "+jump", "Wheel Up" ) && model.begin_capture( option_of( "MWHEELUP" ) ) &&
			    model.capture_key( settings::key_named( "MWHEELDOWN" ) ) &&
			    game.m_binds[ settings::key_named( "MWHEELDOWN" ) ] == "+jump" && game.m_remaps.size( ) == 1 &&
			    ( game.m_remaps[ 0 ].m_code = settings::key_named( "MWHEELDOWN" ), model.refresh( ), true ) &&
			    model.clear_key( option_of( "MWHEELDOWN" ) ) &&
			    game.m_binds[ settings::key_named( "MWHEELDOWN" ) ].empty( ) && game.m_moves == expected;
			if( !( rows && moved && cleared ) )
				std::printf( "\n  rows=%d moved=%d cleared=%d (%s | %s)\n", rows, moved, cleared, game.m_moves.c_str( ),
				             game.m_log.c_str( ) );

			return rows && moved && cleared;
		}

		// Settings rows' binds are listed in Your keys, named
		// after their row, and bound and cleared as any other key row; one
		// picked from a row's menu waits there without a key.
		bool test_setting_binds( ) {
			fake_game_t game                           = sample_game( );
			game.m_binds[ settings::key_named( "k" ) ] = "+p2sr_setting_on feature_hud";
			game.m_binds[ settings::key_named( "j" ) ] = "+jump; p2sr_setting_toggle mystery_row";
			sources_t sources                          = game.sources( );
			sources.m_setting_text = []( void*, const char* setting, const char*& label, const char*& description ) {
				if( std::strcmp( setting, "feature_hud" ) != 0 )
					return false;

				label       = "HUD";
				description = "Draw the in-run HUD.";

				return true;
			};

			// the model over them.
			GameOptionsModel model( sources );
			model.refresh( );

			// the rows of the setting binds.
			const std::size_t held  = model.find( "+p2sr_setting_on feature_hud" );
			const bool        shown = model.setting_bind_count( ) == 2 && held >= GameOptionsModel::setting_bind_base &&
			                   keys_are( model, "+p2sr_setting_on feature_hud", "K" ) &&
			                   keys_are( model, "p2sr_setting_toggle mystery_row", "J" ) && row_of( model, "K" ) &&
			                   std::strcmp( row_of( model, "K" )->m_description,
			                                "HUD: on while held \xC2\xB7 Settings" ) == 0 &&
			                   row_of( model, "K" )->m_page == static_cast< std::int32_t >( page_t::controls ) &&
			                   value_is( model, "Jump", "J" );

			// one from a row's menu: listed without a key, then bound.
			const std::size_t off   = model.add_setting_bind( "+p2sr_setting_off feature_hud" );
			const bool        added = off != GameOptionsModel::no_option && model.setting_bind_count( ) == 3 &&
			                   keys_are( model, "+p2sr_setting_off feature_hud", "" ) && model.begin_capture( off ) &&
			                   model.capture_key( settings::key_named( "l" ) ) &&
			                   game.m_log == "bind \"l\" \"+p2sr_setting_off feature_hud\";" &&
			                   keys_are( model, "+p2sr_setting_off feature_hud", "L" ) &&
			                   model.add_setting_bind( "+p2sr_setting_off feature_hud" ) ==
			                       model.find( "+p2sr_setting_off feature_hud" ) &&
			                   model.add_setting_bind( "+jump" ) == GameOptionsModel::no_option;
			game.m_log.clear( );

			// clearing a row's last key takes the row away at once, and only
			// that kind's; binding it again brings it back.
			const bool cleared = model.clear_key( model.find( "+p2sr_setting_on feature_hud" ) ) &&
			                     game.m_log == "unbind \"k\";" && model.setting_bind_count( ) == 2 &&
			                     !row_of( model, "K" ) &&
			                     model.find( "+p2sr_setting_on feature_hud" ) == GameOptionsModel::option_count( ) &&
			                     keys_are( model, "+p2sr_setting_off feature_hud", "L" );
			const bool by_key = model.remove_key( model.find( "+p2sr_setting_off feature_hud" ),
			                                      settings::key_named( "l" ) ) &&
			                    model.setting_bind_count( ) == 1;
			const auto bind_l = [ & ] {
				return model.begin_capture( model.add_setting_bind( "+p2sr_setting_off feature_hud" ) ) &&
				       model.capture_key( settings::key_named( "l" ) ) &&
				       keys_are( model, "+p2sr_setting_off feature_hud", "L" );
			};

			// so does the Settings row menu's Remove.
			const bool by_menu = bind_l( ) && model.clear_command( "+p2sr_setting_off feature_hud" ) &&
			                     model.setting_bind_count( ) == 1 && !row_of( model, "L" );

			// a capture that waits keeps its row when one above it goes.
			const std::size_t first   = model.add_setting_bind( "+p2sr_setting_on feature_hud" );
			const std::size_t waiting = model.add_setting_bind( "p2sr_setting_toggle other_row" );
			const bool        kept    = first < waiting && model.begin_capture( waiting ) && model.clear_key( first ) &&
			                  model.capturing( ) && model.capture_key( settings::key_named( "k" ) ) &&
			                  keys_are( model, "p2sr_setting_toggle other_row", "K" ) &&
			                  model.clear_key( model.find( "p2sr_setting_toggle other_row" ) );
			const bool gone = by_key && by_menu && kept && bind_l( );

			return shown && added && cleared && gone;
		}

		// an old key setting becomes a game bind once, over what the
		// game bound to the key (the old listener took it first), unless it
		// runs the command already; every old setting goes back to its
		// default and the mark is set, so the next start does nothing.
		bool test_old_keys( ) {
			fake_game_t game                            = sample_game( );
			game.m_binds[ settings::key_named( "g" ) ]  = "+mouse_menu";
			game.m_binds[ settings::key_named( "F8" ) ] = "say hi; p2sr_trigger zone";
			Config config;
			config.add( { "noclip_key", "client", "Practice", "Noclip", "An old key.", setting_type_t::key, 0.0, 0.0,
			              0.0, nullptr } );
			config.add( { "timescale_key", "client", "Practice", "Timescale", "An old key.", setting_type_t::key, 0.0,
			              0.0, 0.0, nullptr } );
			config.set_key( config.find( "noclip_key" ), settings::key_named( "v" ) );
			config.set_key( config.find( "timescale_key" ), settings::key_named( "g" ) );

			// move the old keys.
			const sources_t   sources = game.sources( );
			const std::size_t made    = move_old_keys( config, sources );

			// noclip on V, the timescale over G's +mouse_menu, restart on its
			// old default R, the editor on F7; F8 runs its command already.
			const bool bound = made == 4 && game.m_binds[ settings::key_named( "v" ) ] == "p2sr_practice noclip" &&
			                   game.m_binds[ settings::key_named( "r" ) ] == "p2sr_restart" &&
			                   game.m_binds[ settings::key_named( "F7" ) ] == "p2sr_trigger edit" &&
			                   game.m_binds[ settings::key_named( "F8" ) ] == "say hi; p2sr_trigger zone" &&
			                   game.m_binds[ settings::key_named( "g" ) ] == "p2sr_practice timescale";
			bool cleared = true;

			// each old setting is cleared.
			for( const old_key_t& old : old_keys )
				cleared = cleared && config.find( old.m_setting ) != invalid_setting &&
				          config.key( config.find( old.m_setting ) ) ==
				              config.info( config.find( old.m_setting ) )->m_default;

			// and it is marked done.
			cleared = cleared && config.toggle( config.find( old_keys_moved_setting ) );

			// the player moved R to something else since: nothing comes back.
			game.m_binds[ settings::key_named( "r" ) ] = "";
			const bool once                            = move_old_keys( config, sources ) == 0 &&
			                  game.m_binds[ settings::key_named( "r" ) ].empty( );

			// never listed in Settings.
			bool hidden = true;

			// the old rows are hidden.
			for( const old_key_t& old : old_keys )
				hidden = hidden && !settings::SettingsModel::listed( *config.info( config.find( old.m_setting ) ) );

			return bound && cleared && once && hidden;
		}

		// an older file's key settings move once; then they leave the
		// files, only the mark stays, and the next start doesn't add them.
		bool test_old_keys_retired( ) {
			TempFolder folder{ "old_keys_retired" };
			write_file( folder.file( config_file_name ),
			            "version = 2\nrestart_key = 0\nnoclip_key = " + std::to_string( settings::key_named( "v" ) ) +
			                "\ntrigger_editor_key = 98\ntrigger_zone_key = 0\n" );
			fake_game_t game                           = sample_game( );
			game.m_binds[ settings::key_named( "r" ) ] = "";
			const sources_t sources                    = game.sources( );
			std::size_t     made{ };
			{
				Config config;
				made = config.load( folder.path( ) ) ? move_old_keys( config, sources ) : 99;
				config.save( );
			}

			// what was written.
			const std::string written = read_text( folder.file( "settings.ini" ) ) +
			                            read_text( folder.file( "state.ini" ) );
			const bool moved = made == 2 && game.m_binds[ settings::key_named( "v" ) ] == "p2sr_practice noclip" &&
			                   game.m_binds[ settings::key_named( "r" ) ].empty( ) &&
			                   written.find( "_key =" ) == std::string::npos &&
			                   written.find( "old_keys_moved = on" ) != std::string::npos;

			// a second start: nothing moves, nothing old is added, nothing to save.
			Config     config;
			const bool again = config.load( folder.path( ) ) && move_old_keys( config, sources ) == 0 &&
			                   game.m_binds[ settings::key_named( "r" ) ].empty( ) && !config.save( );
			bool gone = true;

			// the old settings are gone.
			for( const old_key_t& old : old_keys )
				gone = gone && config.find( old.m_setting ) == invalid_setting;

			return moved && again && gone;
		}

		// the Controls page's old quick save and load become the game's own
		// commands; whatever else a key runs stays.
		bool test_old_commands( ) {
			fake_game_t game                            = sample_game( );
			game.m_binds[ settings::key_named( "F6" ) ] = "save_quick";
			game.m_binds[ settings::key_named( "F9" ) ] = "say hi; load_quick; +jump";
			const sources_t sources                     = game.sources( );
			const bool      moved                       = move_old_commands( sources ) == 2 &&
			                   game.m_binds[ settings::key_named( "F6" ) ] == "save quick" &&
			                   game.m_binds[ settings::key_named( "F9" ) ] == "say hi; load quick; +jump" &&
			                   move_old_commands( sources ) == 0;

			// the model refreshed.
			GameOptionsModel model( sources );
			model.refresh( );

			return moved && value_is( model, "Quick save", "F6" ) && value_is( model, "Quick load", "F9" ) &&
			       model.find( "save_quick" ) == GameOptionsModel::option_count( ) &&
			       model.find( "load_quick" ) == GameOptionsModel::option_count( );
		}

		// a key runs a game action, a setting bind and a command the page
		// doesn't know; each can go without the others.
		bool test_several_commands( ) {
			fake_game_t game                           = sample_game( );
			game.m_binds[ settings::key_named( "k" ) ] = "+jump; say hi";
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// a command that isn't held goes before one that is: the game runs a
			// bind that starts with "+" again when the key goes up.
			const bool mixed = model.begin_capture( model.add_setting_bind( "p2sr_setting_toggle feature_hud" ) ) &&
			                   model.capture_key( settings::key_named( "k" ) ) &&
			                   game.m_binds[ settings::key_named( "k" ) ] ==
			                       "p2sr_setting_toggle feature_hud; +jump; say hi" &&
			                   model.setting_bind_count( ) == 1 && value_is( model, "Jump", "K" ) &&
			                   row_of( model, "Jump" )->m_other_count == 2;

			// the row's own remove buttons: the setting bind, then the text.
			const std::size_t jump = model.find( "+jump" );
			const bool        one  = model.remove_other( jump, 0 ) &&
			                 game.m_binds[ settings::key_named( "k" ) ] == "+jump; say hi" &&
			                 model.setting_bind_count( ) == 0 && !model.remove_other( jump, 1 );
			const bool all = model.remove_other( jump, 0 ) && game.m_binds[ settings::key_named( "k" ) ] == "+jump" &&
			                 !model.remove_other( jump, 0 );

			// more than the game's console takes on one line: nothing is lost.
			const std::string full( 490, 'x' );
			game.m_binds[ settings::key_named( "k" ) ] = full;
			model.refresh( );
			const bool kept = model.begin_capture( jump ) && !model.capture_key( settings::key_named( "k" ) ) &&
			                  game.m_binds[ settings::key_named( "k" ) ] == full && row_of( model, "Jump" )->m_conflict;

			return mixed && one && all && kept;
		}

		// the releases the game leaves out when a key runs several
		// commands.
		bool test_held_keys( ) {
			char       line[ 128 ];
			const auto missing = [ &line ]( const char* bind ) {
				return missing_releases( bind, 65, line, sizeof( line ) ) ? line : "";
			};

			// which releases are missing.
			const bool lines = std::strcmp( missing( "+jump; +use" ), "-use 65" ) == 0 &&
			                   std::strcmp( missing( "say hi; +jump" ), "-jump" ) == 0 &&
			                   std::strcmp( missing( "+jump; +use; +duck" ), "-use;-duck 65" ) == 0 &&
			                   !missing( "+jump" )[ 0 ] && !missing( "say hi; say +1" )[ 0 ] && !missing( "" )[ 0 ] &&
			                   !missing( nullptr )[ 0 ];

			// record the releases.
			std::string    log;
			held_sources_t sources{ };
			sources.m_binding = []( void*, std::int32_t code ) {
				return code == 20 ? "+jump; +use" : code == 21 ? "+duck" : "";
			};

			// commands go to the log.
			sources.m_command = []( void* context, const char* command ) {
				*static_cast< std::string* >( context ) += command;
				return true;
			};

			sources.m_context = &log;

			// release the keys.
			for( std::int32_t code = 19; code < 23; ++code )
				release_key( sources, code );

			// what a press and a release run, the client's releases
			// last; the game's release of "+jump; +use" presses use again.
			const auto commands = []( const char* bind, bool pressed ) {
				std::string ran;
				key_commands(
				    bind, pressed,
				    []( void* context, std::string_view command ) {
					    auto& text = *static_cast< std::string* >( context );
					    text += ( text.empty( ) ? "" : "|" ) + std::string{ command };
				    },
				    &ran );

				return ran;
			};

			// what press and release run.
			const bool ran = commands( "+jump; +use", true ) == "+jump|+use" &&
			                 commands( "+jump; +use", false ) == "-jump|+use|-use" &&
			                 commands( "+forward; +remote_view", false ) == "-forward|+remote_view|-remote_view" &&
			                 commands( "say hi; +jump", true ) == "say hi|+jump" &&
			                 commands( "say hi; +jump", false ) == "-jump" && commands( "+duck", false ) == "-duck" &&
			                 commands( nullptr, true ).empty( ) && commands( "", false ).empty( );

			return lines && log == "-use 20" && ran;
		}

		// Reset and Restore defaults set the game's values; rows the
		// game picks for the hardware have none.
		bool test_defaults( ) {
			fake_game_t game              = sample_game( );
			game.m_variables[ "m_pitch" ] = -0.03f;
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// reset and restore.
			const std::size_t volume = model.find( "volume" );
			const bool        rows   = row_of( model, "Master volume" )->m_resettable &&
			                  !row_of( model, "Master volume" )->m_at_default &&
			                  row_of( model, "Voice volume" )->m_at_default &&
			                  !row_of( model, "Anti-aliasing" )->m_resettable &&
			                  !row_of( model, "Resolution" )->m_resettable &&
			                  std::strcmp( row_of( model, "Master volume" )->m_range, "0% to 100%" ) == 0 &&
			                  std::strcmp( row_of( model, "Brightness" )->m_range, "1.6 to 2.6" ) == 0;
			const bool reset = model.reset( volume ) && game.m_variables[ "volume" ] == 1.0f &&
			                   row_of( model, "Master volume" )->m_at_default && !model.can_undo( ) &&
			                   !model.reset( model.find( "mat_antialias" ) );

			// Invert mouse goes back to not inverted at the same sensitivity.
			const bool invert = model.reset( model.find( "m_pitch" ) ) &&
			                    std::fabs( game.m_variables[ "m_pitch" ] - 0.03f ) < 1e-6f;

			// a page at once, and back with one undo.
			game.m_log.clear( );
			const bool restored = model.restore_defaults( page_t::video ) &&
			                      game.m_variables[ "r_portal_use_pvs_optimization" ] == 0.0f &&
			                      game.m_variables[ "save_screenshot" ] == 0.0f &&
			                      game.m_variables[ "mat_antialias" ] == 4.0f &&
			                      game.m_log.find( "mat_setvideomode" ) == std::string::npos && model.can_undo( ) &&
			                      std::strcmp( model.undo_text( ), "Restored the defaults" ) == 0;
			const bool undone = model.undo( ) && game.m_variables[ "r_portal_use_pvs_optimization" ] == 1.0f &&
			                    game.m_variables[ "save_screenshot" ] == 1.0f && !model.can_undo( );

			// say which part failed.
			if( !( rows && reset && invert && restored && undone ) )
				std::printf( "\n  rows=%d reset=%d invert=%d restored=%d undone=%d\n", rows, reset, invert, restored,
				             undone );

			return rows && reset && invert && restored && undone;
		}

		// Clear and Reset on key rows can be taken back, but never over
		// a key that changed since; Restore default binds keeps the client's.
		bool test_bind_undo( ) {
			fake_game_t game                                    = sample_game( );
			game.m_binds[ settings::key_named( "w" ) ]          = "+forward; +remote_view";
			game.m_binds[ settings::key_named( "SPACE" ) ]      = "+jump";
			game.m_binds[ settings::key_named( "MWHEELDOWN" ) ] = "+jump";
			game.m_binds[ settings::key_named( "r" ) ]          = "p2sr_restart";
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// clear and reset key rows.
			const std::size_t jump = model.find( "+jump" );
			const bool cleared = model.clear_key( jump ) && game.m_binds[ settings::key_named( "SPACE" ) ].empty( ) &&
			                     model.can_undo( ) &&
			                     std::strcmp( model.undo_text( ), "Cleared the keys of Jump" ) == 0;
			const std::uint32_t serial = model.undo_serial( );
			const bool          undone = model.undo( ) && game.m_binds[ settings::key_named( "SPACE" ) ] == "+jump" &&
			                    game.m_binds[ settings::key_named( "MWHEELDOWN" ) ] == "+jump" && !model.can_undo( ) &&
			                    value_is( model, "Jump", "Space, Wheel Down" );

			// a key bound again after the clear keeps its new bind.
			model.clear_key( jump );
			model.begin_capture( model.find( "+use" ) );
			model.capture_key( settings::key_named( "SPACE" ) );
			const bool kept = model.undo_serial( ) == serial + 1 && model.undo( ) &&
			                  game.m_binds[ settings::key_named( "SPACE" ) ] == "+use" &&
			                  game.m_binds[ settings::key_named( "MWHEELDOWN" ) ] == "+jump";

			// Reset: the game's keys only, after what they do already.
			game.m_binds[ settings::key_named( "SPACE" ) ] = "";
			model.refresh( );
			const bool reset = !row_of( model, "Jump" )->m_at_default && model.reset( jump ) &&
			                   game.m_binds[ settings::key_named( "SPACE" ) ] == "+jump" &&
			                   game.m_binds[ settings::key_named( "MWHEELDOWN" ) ].empty( ) &&
			                   row_of( model, "Jump" )->m_at_default && !row_of( model, "Restart" )->m_resettable;

			// every action the game binds, and the client's Restart stays.
			const bool restored = model.restore_defaults( page_t::controls ) &&
			                      game.m_binds[ settings::key_named( "w" ) ] == "+forward" &&
			                      game.m_binds[ settings::key_named( "TAB" ) ] == "+remote_view" &&
			                      game.m_binds[ settings::key_named( "CTRL" ) ] == "+duck" &&
			                      game.m_binds[ settings::key_named( "r" ) ] == "p2sr_restart" &&
			                      std::strcmp( model.undo_text( ), "Restored the defaults" ) == 0;
			const bool back = model.undo( ) && game.m_binds[ settings::key_named( "w" ) ] == "+forward; +remote_view" &&
			                  game.m_binds[ settings::key_named( "TAB" ) ].empty( );

			// say which part failed.
			if( !( cleared && undone && kept && reset && restored && back ) )
				std::printf( "\n  cleared=%d undone=%d kept=%d reset=%d restored=%d back=%d\n", cleared, undone, kept,
				             reset, restored, back );

			return cleared && undone && kept && reset && restored && back;
		}

		// a new resolution or display mode is on trial until kept;
		// reverting goes back to the mode before the trial's first change.
		bool test_video_trial( ) {
			fake_game_t game = sample_game( );
			game.m_mode      = { 1920, 1080, display_mode_t::fullscreen };
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// the resolution on trial.
			const std::size_t resolution = option_of( model, "Resolution" );
			const std::size_t display    = option_of( model, "Display mode" );
			const bool        none       = !model.video_trial( ) && !model.revert_video( ) && !model.keep_video( );
			const bool        trial = model.step( resolution, 1 ) && model.step( display, 1 ) && model.video_trial( ) &&
			                   model.trial_serial( ) == 2;

			// kept this time.
			game.m_log.clear( );
			const bool reverted = model.revert_video( ) &&
			                      game.m_log == "mat_setvideomode 1920 1080 0 0;mat_savechanges;" &&
			                      !model.video_trial( ) &&
			                      value_is( model, "Resolution", "1920 \xC3\x97 1080 (16:9)" ) &&
			                      value_is( model, "Display mode", "Exclusive fullscreen" );

			game.m_log.clear( );
			const bool kept = model.step( resolution, 1 ) && model.keep_video( ) && !model.video_trial( ) &&
			                  !model.revert_video( ) && game.m_log == "mat_setvideomode 1920 1200 0 0;mat_savechanges;";

			// back to the mode before by hand ends the trial; other rows start none.
			const bool by_hand = model.step( resolution, 1 ) && model.step( resolution, -1 ) && !model.video_trial( ) &&
			                     model.step( model.find( "mat_antialias" ), 1 ) && !model.video_trial( );

			// say which part failed.
			if( !( none && trial && reverted && kept && by_hand ) )
				std::printf( "\n  none=%d trial=%d reverted=%d kept=%d by_hand=%d log=%s\n", none, trial, reverted,
				             kept, by_hand, game.m_log.c_str( ) );

			return none && trial && reverted && kept && by_hand;
		}

		// the keyboard moves between a page's rows and changes them.
		bool test_keyboard( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen settings( config, ui );
			fake_game_t              game = sample_game( );
			GameOptionsScreen        screen;

			// install the screen.
			if( !settings.install( ) || !screen.install( game.sources( ), ui, settings ) )
				return false;

			// refresh through the console command.
			std::string printed;
			const auto  print = []( void* context, const char* line ) {
                *static_cast< std::string* >( context ) += line;
			};

			const char* refresh[]{ "p2sr_options", "refresh" };
			screen.command( 2, refresh, print, &printed );
			const GameOptionsModel& model = screen.model( );

			// Video's Display: Resolution first, then Display mode and Render scale.
			screen.key( ui_key::down, false, false );
			const bool first = screen.focus( ) == static_cast< std::int32_t >( option_of( model, "Resolution" ) );
			screen.key( ui_key::down, false, false );
			screen.key( ui_key::down, false, false );
			screen.key( ui_key::left, false, false );
			const bool stepped = screen.focus( ) == static_cast< std::int32_t >( model.find( "mat_viewportscale" ) ) &&
			                     std::fabs( game.m_variables[ "mat_viewportscale" ] - 0.95f ) < 1e-6f;
			screen.key( ui_key::del, false, false );
			const bool reset = game.m_variables[ "mat_viewportscale" ] == 1.0f;

			// a switch row.
			const auto vsync = static_cast< std::int32_t >( model.find( "mat_vsync" ) );
			for( int step = 0; step < 10 && screen.focus( ) != vsync; ++step )
				screen.key( ui_key::down, false, false );

			// space toggles it.
			screen.key( ui_key::space, false, false );
			const bool toggled = screen.focus( ) == vsync && game.m_variables[ "mat_vsync" ] == 1.0f;
			screen.key( ui_key::right, false, false );
			const bool stays = game.m_variables[ "mat_vsync" ] == 1.0f && screen.focus( ) == vsync;

			// the page is one list, so Down goes on past Display's last
			// row (Field of view) into Quality, and Home and End reach the
			// page's ends.
			const auto antialias = static_cast< std::int32_t >( model.find( "mat_antialias" ) );
			screen.key( ui_key::down, false, false );
			const bool fov = screen.focus( ) == static_cast< std::int32_t >( model.find( "cl_fov" ) );
			screen.key( ui_key::down, false, false );
			const bool onward = fov && screen.focus( ) == antialias;
			screen.key( ui_key::end, false, false );
			const bool end = screen.focus( ) != antialias && screen.focus( ) >= 0;
			screen.key( ui_key::home, false, false );
			const bool home = screen.focus( ) == static_cast< std::int32_t >( option_of( model, "Resolution" ) );

			// Page Down scrolls smoothly to the next sub-section, the focus on
			// its first row; Page Up back. Picking one in the navigation
			// scrolls there too, and the keyboard goes on from it.
			const ui_model_t handle = screen.handle( );
			screen.select_section( 0 );
			screen.key( ui_key::page_down, false, false );
			const settings::page_jump_t down = settings.page_jump( handle );
			const bool paged = settings.subsection( handle ) == 1 && down.m_section == 1 && !down.m_instant &&
			                   screen.focus( ) == antialias;
			screen.key( ui_key::page_up, false, false );
			const bool up = settings.subsection( handle ) == 0 &&
			                settings.page_jump( handle ).m_serial == down.m_serial + 1;
			screen.select_section( 1 );
			screen.key( ui_key::down, false, false );
			const bool picked = settings.subsection( handle ) == 1 && screen.focus( ) == antialias;

			// remove the screen.
			screen.remove( );

			// say which part failed.
			if( !( first && stepped && reset && toggled && stays && onward && end && home && paged && up && picked ) )
				std::printf( "\n  first=%d stepped=%d reset=%d toggled=%d stays=%d onward=%d end=%d home=%d paged=%d "
				             "up=%d picked=%d\n",
				             first, stepped, reset, toggled, stays, onward, end, home, paged, up, picked );

			return first && stepped && reset && toggled && stays && onward && end && home && paged && up && picked;
		}

		// Key & conditions has no button: a right press on a number
		// row opens its value-bind bar and moves the focus there; a left
		// press, or a right one on a switch, doesn't.
		bool test_row_right_click( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen settings( config, ui );
			fake_game_t              game = sample_game( );
			GameOptionsScreen        screen;

			// install the screen.
			if( !settings.install( ) || !screen.install( game.sources( ), ui, settings ) )
				return false;

			// refresh through the console command.
			std::string printed;
			const auto  print = []( void* context, const char* line ) {
                *static_cast< std::string* >( context ) += line;
			};

			const char* refresh[]{ "p2sr_options", "refresh" };
			screen.command( 2, refresh, print, &printed );
			const auto scale = static_cast< std::int32_t >( screen.model( ).find( "mat_viewportscale" ) );
			const auto vsync = static_cast< std::int32_t >( screen.model( ).find( "mat_vsync" ) );

			// press rows of each kind.
			screen.press_row( scale, 0 );
			const bool left = screen.focus( ) == scale && !screen.values( ).showing( );
			screen.press_row( vsync, 1 );
			const bool switch_row = screen.focus( ) == vsync && !screen.values( ).showing( );
			screen.press_row( scale, 1 );
			const bool number = screen.focus( ) == scale && screen.values( ).showing( );

			// remove the screen.
			screen.remove( );

			// say which part failed.
			if( !( left && switch_row && number ) )
				std::printf( "\n  left=%d switch_row=%d number=%d\n", left, switch_row, number );

			return left && switch_row && number;
		}

		// a row menu's entry by its label; max_items for none.
		std::size_t menu_item( const settings::RowMenu& menu, const char* label ) {
			for( std::size_t index = 0; index < menu.count( ); ++index ) {
				if( !menu.items( )[ index ].m_heading && std::strcmp( menu.items( )[ index ].m_label, label ) == 0 )
					return index;
			}

			return settings::RowMenu::max_items;
		}

		// a game page's client row as Settings shows it; null for none.
		const settings::row_t* page_row( const settings::SettingsScreen& settings, setting_id_t setting ) {
			const settings::SettingsModel& model = settings.page_model( );
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( model.rows( )[ index ].m_kind == static_cast< std::int32_t >( settings::row_kind_t::setting ) &&
				    model.rows( )[ index ].m_id == static_cast< std::int32_t >( setting ) )
					return &model.rows( )[ index ];
			}

			return nullptr;
		}

		// the portal gun's rows are on Video as Settings' own rows. A
		// file from before (a value, a condition, a key bound to a row) still
		// loads; each row has its place in Video's sub-sections, the
		// keyboard's order and the search; and its menu, conditions, binds
		// and value binds work as on a client page.
		bool test_client_rows( ) {
			TempFolder folder{ "client_rows" };
			write_file( folder.file( config_file_name ),
			            "version = 2\nfeature_no_weapon_sway = 1\nsettings.only_in = "
			            "\"feature_no_viewmodel_shadow=coop\"\nfeature_no_viewmodel_shadow = 1\n" );

			// a config, rows and settings together.
			Ui                                   ui;
			Config                               config;
			settings::FeatureSettings            rows;
			settings::FeatureSettings::sources_t sources{ };
			sources.m_apply     = []( void*, feature_t, int, bool ) {};
			sources.m_available = []( void*, feature_t ) { return true; };
			sources.m_mode      = []( void* ) { return run_mode_t::practice; };

			// load and install.
			if( !config.load( folder.path( ) ) || !rows.install( config, sources ) )
				return false;

			// a number on the page too, for its value binds.
			const setting_id_t amount =
			    config.add( { "test_sway_amount", "client", "Portal gun", "Sway amount", "How far it sways.",
			                  setting_type_t::integer, 5.0, 0.0, 10.0, nullptr } );
			rows.rows_added( );
			const setting_id_t sway   = config.find( "feature_no_weapon_sway" );
			const setting_id_t shadow = config.find( "feature_no_viewmodel_shadow" );

			// the client's wiring, as core/client.cpp does it: a number's bind
			// opens the value bar, a switch's waits for its key on Controls.
			settings::SettingsScreen settings( config, ui );
			GameOptionsScreen        screen;
			struct wiring_t {
				settings::FeatureSettings* m_rows;
				settings::SettingsScreen*  m_settings;
				Config*                    m_config;
				setting_id_t               m_bound{ invalid_setting };
				settings::bind_kind_t      m_kind{ };
			} wiring{ &rows, &settings, &config };
			settings::RowMenu::source_t menu{ };
			menu.m_context = &wiring;
			menu.m_offers  = []( void* context, setting_id_t setting ) {
                return static_cast< wiring_t* >( context )->m_rows->offers( setting );
			};

			// the row menu's places.
			menu.m_place = []( void* context, setting_id_t setting, std::size_t index, char* label, std::size_t size ) {
				const auto& wired = *static_cast< wiring_t* >( context );
				return settings::place_item( wired.m_rows->places( setting ), *wired.m_config->info( setting ), index,
				                             label, size );
			};

			// editing one.
			menu.m_edit_place = []( void* context, setting_id_t setting, std::int32_t index ) {
				static_cast< wiring_t* >( context )->m_settings->places( ).open( setting, index );
			};

			// the editor's source.
			settings::PlaceEditor::source_t places{ };
			places.m_context = &rows;
			places.m_places  = []( void* context, setting_id_t setting ) {
                return static_cast< settings::FeatureSettings* >( context )->places( setting );
			};

			// saving to the rows.
			places.m_set_places = []( void* context, setting_id_t setting,
			                          const std::vector< settings::exception_t >& exceptions ) {
				return static_cast< settings::FeatureSettings* >( context )->set_places( setting, exceptions );
			};

			// wire them up.
			settings.places( ).set_source( places );
			menu.m_bind = []( void* context, setting_id_t setting, settings::bind_kind_t kind ) {
				auto& wired   = *static_cast< wiring_t* >( context );
				wired.m_bound = setting;
				wired.m_kind  = kind;

				if( settings::number_bind( kind ) )
					wired.m_settings->edit_values( setting, kind );
			};

			// with the rows' state.
			settings.set_row_state( &settings::FeatureSettings::row_state, &rows );
			settings.set_row_menu( &settings::FeatureSettings::row_menu, &rows, menu );

			// a sample game.
			fake_game_t game                           = sample_game( );
			game.m_variables[ "cl_viewmodelfov" ]      = 50.0f;
			game.m_binds[ settings::key_named( "g" ) ] = settings::setting_bind( settings::bind_kind_t::toggle,
			                                                                     "feature_no_weapon_sway" );

			// install and open.
			if( !settings.install( ) || !screen.install( game.sources( ), ui, settings ) ||
			    !screen.open( page_t::video ) )
				return false;

			// refresh through the console command.
			std::string printed;
			const auto  print = []( void* context, const char* line ) {
                *static_cast< std::string* >( context ) += line;
			};

			const char* refresh[]{ "p2sr_options", "refresh" };
			screen.command( 2, refresh, print, &printed );
			const GameOptionsModel& model = screen.model( );

			// the file's value, condition and bind are the rows' still.
			const settings::row_t* sway_row   = page_row( settings, sway );
			const settings::row_t* shadow_row = page_row( settings, shadow );
			const bool             loaded =
			    sway_row && sway_row->m_on && shadow_row && !shadow_row->m_on &&
			    std::strcmp( shadow_row->m_tag, "Coop: On" ) == 0 && rows.places( shadow ).size( ) == 1 &&
			    model.find(
			        settings::setting_bind( settings::bind_kind_t::toggle, "feature_no_weapon_sway" ).c_str( ) ) >=
			        GameOptionsModel::setting_bind_base;

			// Video's own Portal gun section, after the game's portal gun
			// field of view; off the list.
			const std::int32_t  section = model.find_section( page_t::video, "Portal gun" );
			const option_row_t* fov     = row_of( model, "Portal gun field of view" );
			const bool          placed  = section >= 1 && section == model.own_sections( page_t::video ) - 1 &&
			                    slot_joined( model, page_t::video, 0 ) && fov && fov->m_section == section &&
			                    fov < row_with( model, model.client_option( static_cast< std::int32_t >( sway ) ) ) &&
			                    model.client_option( static_cast< std::int32_t >( sway ) ) >= 0 &&
			                    model.client_setting( model.client_option( static_cast< std::int32_t >( amount ) ) ) ==
			                        static_cast< std::int32_t >( amount ) &&
			                    *settings.page_model( ).section_count( ) == 1 &&
			                    std::strcmp( settings.page_model( ).sections( )[ 0 ].m_label, "Portal gun" ) == 0 &&
			                    !settings.model( ).reveal( sway );

			// the keyboard reaches them after the page's own rows and changes
			// them as on the list: Left, Right, Enter, Delete.
			screen.key( ui_key::end, false, false );
			const bool last = screen.focus( ) == model.client_option( static_cast< std::int32_t >( amount ) ) &&
			                  settings.page_model( ).focused( ) == amount && settings.page_model( ).showing_focus( );
			while( screen.focus( ) != model.client_option( static_cast< std::int32_t >( sway ) ) &&
			       screen.focus( ) >= 0 && settings.page_model( ).focused( ) != invalid_setting )
				screen.key( ui_key::up, false, false );

			// the focus reaches the row.
			const bool focused = settings.page_model( ).focused( ) == sway;
			screen.key( ui_key::left, false, false );
			const bool left = !config.toggle( sway );
			screen.key( ui_key::right, false, false );
			const bool right = config.toggle( sway );
			screen.key( ui_key::enter, false, false );
			const bool enter = !config.toggle( sway );
			screen.key( ui_key::enter, false, false );
			screen.key( ui_key::del, false, false );
			const bool reset = !config.toggle( sway ) && page_row( settings, sway ) &&
			                   !page_row( settings, sway )->m_on;

			// Shift+Enter opens its menu: Add a place opens the place editor
			// with a new place, which shows on the row's tag once it names
			// somewhere; Escape closes it;
			// Bind hands over to the page that takes the key.
			screen.key( ui_key::enter, true, false );
			settings::RowMenu& row_menu = settings.menu( );
			const bool         opened = row_menu.showing( ) && row_menu.owner( ) == static_cast< std::int32_t >( sway );
			row_menu.pick( menu_item( row_menu, "Add a place\xE2\x80\xA6" ) );
			settings.places( ).flip( 1 );
			const bool limited = settings.places( ).showing( ) && rows.places( sway ).size( ) == 1 &&
			                     page_row( settings, sway ) &&
			                     std::strcmp( page_row( settings, sway )->m_tag, "Coop: On" ) == 0;
			screen.key( ui_key::escape, false, false );
			screen.key( ui_key::enter, true, false );
			const bool reopened = !settings.places( ).showing( ) && screen.showing( ) && row_menu.showing( );
			row_menu.pick( menu_item( row_menu, settings::bind_kind_label( settings::bind_kind_t::toggle ) ) );
			const bool bound = wiring.m_bound == sway && wiring.m_kind == settings::bind_kind_t::toggle &&
			                   !row_menu.showing( );

			// a right press on the number: the focus goes there and its menu
			// opens; a value bind opens Settings' value bar, Escape closes it.
			settings.press_row( amount, 1 );
			const bool pressed = screen.focus( ) == model.client_option( static_cast< std::int32_t >( amount ) ) &&
			                     row_menu.owner( ) == static_cast< std::int32_t >( amount );
			row_menu.pick( menu_item( row_menu, settings::bind_kind_label( settings::bind_kind_t::values ) ) );
			const bool values = wiring.m_bound == amount && settings.values( ).showing( );
			screen.key( ui_key::escape, false, false );
			const bool closed = !settings.values( ).showing( ) && screen.showing( );

			// the search finds them under Video's Portal gun and opens the
			// row highlighted.
			settings.set_query( "weapon sway" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool found = match && match->m_page == 0 && std::strcmp( match->m_label, "No weapon sway" ) == 0 &&
			                   match->m_section_index == section &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   screen.highlight( ) == model.client_option( static_cast< std::int32_t >( sway ) ) &&
			                   settings.highlight( ) == static_cast< std::int32_t >( sway );

			// remove everything.
			screen.remove( );
			rows.remove( );

			// say which part failed.
			if( !( loaded && placed && last && focused && left && right && enter && reset && opened && limited &&
			       reopened && bound && pressed && values && closed && found ) )
				std::printf( "\n  loaded=%d placed=%d last=%d focused=%d left=%d right=%d enter=%d reset=%d opened=%d "
				             "limited=%d reopened=%d bound=%d pressed=%d values=%d closed=%d found=%d\n",
				             loaded, placed, last, focused, left, right, enter, reset, opened, limited, reopened, bound,
				             pressed, values, closed, found );

			return loaded && placed && last && focused && left && right && enter && reset && opened && limited &&
			       reopened && bound && pressed && values && closed && found;
		}

		// slow walk, fullbright and the funnel: the rows set the game's cvars
		// only while they differ from the default, and the player's own values come
		// back when a row goes off and when the game quits.
		struct cvar_game_t {
			fake_game_t m_game{ };
			cvar_game_t( ) {
				m_game.m_variables = { { "cl_forwardspeed", 150.0f },
				                       { "cl_backspeed", 160.0f },
				                       { "cl_sidespeed", 170.0f },
				                       { "mat_ambient_light_r", 0.02f },
				                       { "mat_ambient_light_g", 0.03f },
				                       { "mat_ambient_light_b", 0.04f },
				                       { "sv_player_funnel_into_portals", 1.0f } };
			}

			// the fake game's variables as sources.
			cvar_sources_t sources( ) {
				const sources_t game = m_game.sources( );
				return { &m_game, game.m_variable, game.m_command };
			}

			// one variable.
			float value( const char* name ) {
				return m_game.m_variables[ name ];
			}
		};

		bool test_cvar_rows( ) {
			TempFolder  folder{ "cvar_rows" };
			Config      config;
			cvar_game_t game;
			CvarRows    cvars;

			// install the cvar rows.
			if( !config.load( folder.path( ) ) || !cvars.install( config, game.sources( ) ) )
				return false;

			// the slow walk row.
			const setting_id_t slow   = config.find( CvarRows::slow_walk_setting );
			const setting_id_t speed  = config.find( CvarRows::slow_speed_setting );
			const setting_id_t bright = config.find( CvarRows::fullbright_setting );
			const setting_id_t level  = config.find( CvarRows::brightness_setting );

			// the rows: the rules' range, the defaults, and the sections of the
			// game's pages they show under.
			const setting_info_t* speed_info = config.info( speed );
			const setting_info_t* level_info = config.info( level );
			const bool            rows = speed_info && speed_info->m_maximum == 175.0 && speed_info->m_minimum == 0.0 &&
			                  config.integer( speed ) == 84 && level_info && level_info->m_maximum == 1.0 &&
			                  std::fabs( config.decimal( level ) - 0.05f ) < 1e-6f &&
			                  std::strcmp( config.info( slow )->m_section, "Movement" ) == 0 &&
			                  std::strcmp( level_info->m_section, "Quality" ) == 0 &&
			                  settings::section_page( "Movement" ) == settings::controls_page &&
			                  settings::section_page( "Quality" ) == settings::video_page;

			// before the game ran its config nothing is sent.
			const bool quiet = config.set_toggle( slow, true ) && game.m_game.m_log.empty( );

			// ready: the rows set what they hold; the game's values were the player's.
			cvars.set_ready( );
			const bool slowed = game.value( "cl_forwardspeed" ) == 84.0f && game.value( "cl_backspeed" ) == 84.0f &&
			                    game.value( "cl_sidespeed" ) == 84.0f && game.value( "mat_ambient_light_r" ) == 0.02f;

			// the speed follows its row; at the game's own speed nothing differs.
			const bool moved  = config.set_integer( speed, 60 ) && game.value( "cl_sidespeed" ) == 60.0f;
			const bool normal = config.set_integer( speed, 175 ) && game.value( "cl_forwardspeed" ) == 150.0f &&
			                    game.value( "cl_backspeed" ) == 160.0f && game.value( "cl_sidespeed" ) == 170.0f &&
			                    !cvars.applied( "cl_forwardspeed" );
			const bool slowed2 = config.set_integer( speed, 84 ) && game.value( "cl_forwardspeed" ) == 84.0f &&
			                     cvars.applied( "cl_sidespeed" );

			// off: the player's own values, not the game's stock ones.
			const bool off = config.set_toggle( slow, false ) && game.value( "cl_forwardspeed" ) == 150.0f &&
			                 game.value( "cl_backspeed" ) == 160.0f && game.value( "cl_sidespeed" ) == 170.0f;

			// fullbright sets the three ambient lights together, and puts each back.
			const bool lit = config.set_toggle( bright, true ) && game.value( "mat_ambient_light_r" ) == 0.05f &&
			                 game.value( "mat_ambient_light_g" ) == 0.05f &&
			                 game.value( "mat_ambient_light_b" ) == 0.05f;
			const bool dim  = config.set_decimal( level, 0.5f ) && game.value( "mat_ambient_light_b" ) == 0.5f;
			const bool dark = config.set_toggle( bright, false ) && game.value( "mat_ambient_light_r" ) == 0.02f &&
			                  game.value( "mat_ambient_light_g" ) == 0.03f &&
			                  game.value( "mat_ambient_light_b" ) == 0.04f;

			// the game's config may set them again; a level start sets the rows' own.
			config.set_toggle( slow, true );
			game.m_game.m_variables[ "cl_forwardspeed" ] = 175.0f;
			cvars.level_started( );
			const bool again = game.value( "cl_forwardspeed" ) == 84.0f;

			// the funnel is off in Practice mode and a challenge mode run only, and back on at once.
			const bool funnel_rule = funnel_off( 0, run_mode_t::practice, false ) &&
			                         !funnel_off( 0, run_mode_t::run, false ) &&
			                         funnel_off( 0, run_mode_t::run, true ) &&
			                         !funnel_off( 1, run_mode_t::practice, false ) &&
			                         !funnel_off( 1, run_mode_t::run, true );
			cvars.set_funnel_off( funnel_off( 0, run_mode_t::practice, false ) );
			const bool funnel_off_now = game.value( "sv_player_funnel_into_portals" ) == 0.0f;
			cvars.set_funnel_off( funnel_off( 0, run_mode_t::run, false ) );
			const bool funnel_on_again = game.value( "sv_player_funnel_into_portals" ) == 1.0f;

			// quitting gives every player's value back, so config.cfg keeps none.
			config.set_toggle( bright, true );
			cvars.set_funnel_off( true );
			cvars.restore( );
			const bool quit = game.value( "cl_forwardspeed" ) == 150.0f && game.value( "cl_sidespeed" ) == 170.0f &&
			                  game.value( "mat_ambient_light_g" ) == 0.03f &&
			                  game.value( "sv_player_funnel_into_portals" ) == 1.0f;
			cvars.remove( );

			// every step held.
			const bool ok = rows && quiet && slowed && moved && normal && slowed2 && off && lit && dim && dark &&
			                again && funnel_rule && funnel_off_now && funnel_on_again && quit;
			if( !ok )
				std::printf( "  rows=%d quiet=%d slowed=%d moved=%d normal=%d slowed2=%d off=%d lit=%d dim=%d dark=%d "
				             "again=%d funnel=%d/%d/%d quit=%d\n",
				             rows, quiet, slowed, moved, normal, slowed2, off, lit, dim, dark, again, funnel_rule,
				             funnel_off_now, funnel_on_again, quit );

			return ok;
		}

		// Slow walk is a key held on Controls' Movement, its bind the
		// row's hold. A key the old switch had, or a hold of it, is on that
		// row, the Setting binds don't list it again, and a switch left on
		// goes off rather than walking slowly for good.
		bool test_slow_walk_key( ) {
			fake_game_t game                           = sample_game( );
			game.m_binds[ settings::key_named( "k" ) ] = "p2sr_setting_toggle slow_walk; +duck";
			game.m_binds[ settings::key_named( "z" ) ] = "+p2sr_setting_on slow_walk";
			const sources_t sources                    = game.sources( );
			const bool      moved                      = move_old_commands( sources ) == 1 &&
			                   game.m_binds[ settings::key_named( "k" ) ] == "+p2sr_setting_on slow_walk; +duck";

			// the Controls model.
			GameOptionsModel model( sources );
			model.refresh( );
			const std::size_t   walk  = model.find( "+p2sr_setting_on slow_walk" );
			const option_row_t* row   = row_of( model, "Slow walk" );
			const bool          shown = walk < GameOptionsModel::option_count( ) && row &&
			                   row->m_kind == static_cast< std::int32_t >( option_kind_t::key ) &&
			                   row->m_key_count == 2 && model.setting_bind_count( ) == 0 &&
			                   model.add_setting_bind( "+p2sr_setting_on slow_walk" ) == walk &&
			                   model.setting_bind_count( ) == 0;
			const bool captured = model.remove_key( walk, settings::key_named( "z" ) ) && model.begin_capture( walk ) &&
			                      model.capture_key( settings::key_named( "x" ) ) &&
			                      game.m_binds[ settings::key_named( "x" ) ] == "+p2sr_setting_on slow_walk";

			// a config for the key.
			TempFolder  folder{ "slow_walk_key" };
			Config      config;
			cvar_game_t cvar_game;
			CvarRows    cvars;
			const bool  loaded = config.load( folder.path( ) ) &&
			                    config.add( { CvarRows::slow_walk_setting, "client", "Movement", "Slow walk", "Old.",
			                                  setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } ) != invalid_setting &&
			                    config.set_toggle( config.find( CvarRows::slow_walk_setting ), true );
			const bool switched_off = loaded && cvars.install( config, cvar_game.sources( ) ) &&
			                          !config.toggle( config.find( CvarRows::slow_walk_setting ) );
			cvars.remove( );

			// every step held.
			const bool ok = moved && shown && captured && switched_off;
			if( !ok )
				std::printf( "  moved=%d shown=%d captured=%d switched_off=%d\n", moved, shown, captured,
				             switched_off );

			return ok;
		}

		// in a run a row's place doesn't change slow walk on its own
		// at a map load, except in challenge mode before the attempt; a key press
		// always works. The funnel stays on in a run, whatever a place says.
		bool test_cvar_rows_conditions_in_runs( ) {
			TempFolder  folder{ "cvar_rows_conditions" };
			Config      config;
			cvar_game_t game;
			CvarRows    cvars;
			run_mode_t  mode = run_mode_t::run;
			int         funnel{ 1 };

			// rows in a given mode.
			settings::FeatureSettings::sources_t sources{ };
			sources.m_context   = &mode;
			sources.m_apply     = []( void*, feature_t, int, bool ) {};
			sources.m_available = []( void*, feature_t ) { return true; };
			sources.m_mode      = []( void* context ) { return *static_cast< run_mode_t* >( context ); };
			settings::FeatureSettings rows;

			// install both.
			if( !config.load( folder.path( ) ) || !cvars.install( config, game.sources( ) ) ||
			    !rows.install( config, sources ) )
				return false;

			// the row again.
			const setting_id_t slow = config.find( CvarRows::slow_walk_setting );
			const setting_id_t sp   = config.find( CvarRows::slow_speed_setting );

			// where the player is: gameplay_conditions_free decides what follows.
			const auto go = [ & ]( bool coop, bool challenge_mode, bool practice ) {
				const settings::play_t play{ true, coop, true, false, challenge_mode, practice };
				rows.set_context( settings::possible_conditions( play ), coop ? "mp_coop_doors" : "sp_a1_intro3",
				                  settings::gameplay_conditions_free( play ) );
			};

			// whether slow walk is applied.
			const auto walking = [ & ] { return game.value( "cl_forwardspeed" ) == 84.0f; };

			// on, then by place.
			config.set_toggle( slow, true );
			rows.rows_added( );

			// on only in coop, as "Only in" had it.
			const bool limited = rows.add_only_in( slow, settings::only_in::coop ) &&
			                     rows.add_only_in( sp, settings::only_in::coop ) && rows.places( slow ).size( ) == 1;
			cvars.set_ready( );

			// at the menu no place holds; a coop map in Practice turns it on.
			const bool at_menu = !walking( );
			go( true, false, true );
			const bool start = at_menu && walking( );

			// a fullgame load in a run, single player: the row stays as it was.
			go( false, false, false );
			const bool fullgame_kept = walking( ) && config.toggle( slow );

			// a challenge mode load, before the attempt: the place acts.
			go( false, true, false );
			const bool cm_acts = !walking( ) && !config.toggle( slow );

			// fullgame again in a run: the coop map doesn't turn it back on, nor does leaving.
			go( true, false, false );
			const bool fullgame_coop = !walking( );
			go( false, false, false );
			const bool fullgame_sp = !walking( );

			// a key press is fine: a hold turns it on, its release back.
			const bool pressed  = rows.hold( slow, settings::hold_t::on ) && walking( );
			const bool released = rows.hold( slow, settings::hold_t::none ) && !walking( );

			// Practice mode follows its places freely.
			go( true, false, true );
			const bool practice_on = walking( );
			go( false, false, true );
			const bool practice_off = !walking( );

			// the funnel is never off in a fullgame run: a place that turns the row off
			// still leaves the game's own, and Practice mode switches it off.
			funnel = 0;
			cvars.set_funnel_off( game_options::funnel_off( funnel, mode, false ) );
			const bool funnel_kept = game.value( "sv_player_funnel_into_portals" ) == 1.0f;
			mode                   = run_mode_t::practice;
			cvars.set_funnel_off( game_options::funnel_off( funnel, mode, false ) );
			const bool funnel_practice = game.value( "sv_player_funnel_into_portals" ) == 0.0f;
			mode                       = run_mode_t::run;
			cvars.set_funnel_off( game_options::funnel_off( funnel, mode, false ) );
			const bool funnel_run = game.value( "sv_player_funnel_into_portals" ) == 1.0f;

			// the funnel row is practice only in the feature table: locked in a run
			// without a run exception, and it says why.
			char       note[ 160 ]{ };
			const bool locked =
			    feature_info( feature_t::funnel_into_portals ).m_run_status == run_status_t::practice_only &&
			    feature_info( feature_t::funnel_into_portals ).m_default == 1 &&
			    settings::FeatureSettings::row_state( &rows, config.find( "feature_funnel_into_portals" ), note,
			                                          sizeof( note ) );

			// slow walk is a held key on Controls: no row of its own,
			// and its speed is set with nothing else on.
			rows.set_places( slow, { } );
			rows.set_places( sp, { } );
			config.set_toggle( slow, false );
			const bool dependent = !settings::SettingsModel::listed( *config.info( slow ) ) &&
			                       settings::SettingsModel::listed( *config.info( sp ) ) &&
			                       !settings::FeatureSettings::row_state( &rows, sp, note, sizeof( note ) );

			// remove.
			cvars.remove( );
			rows.remove( );

			// every step held.
			const bool ok = limited && start && fullgame_kept && cm_acts && fullgame_coop && fullgame_sp && pressed &&
			                released && practice_on && practice_off && funnel_kept && funnel_practice && funnel_run &&
			                locked && dependent;
			if( !ok )
				std::printf( "  limited=%d start=%d fullgame_kept=%d cm_acts=%d coop=%d sp=%d pressed=%d released=%d "
				             "practice=%d/%d funnel=%d/%d/%d locked=%d dependent=%d\n",
				             limited, start, fullgame_kept, cm_acts, fullgame_coop, fullgame_sp, pressed, released,
				             practice_on, practice_off, funnel_kept, funnel_practice, funnel_run, locked, dependent );

			return ok;
		}

		// a challenge mode run may switch the funnel off, a fullgame run
		// keeps it on. The row unlocks only where Run mode allows it, the badge
		// stays legal, and the demo records the row as allowed there.
		bool test_funnel_in_challenge_mode_runs( ) {
			TempFolder folder{ "funnel_cm_runs" };
			Config     config;
			struct place_t {
				run_mode_t m_mode;
				bool       m_challenge_mode;
			} place{ run_mode_t::run, true };

			// rows by place.
			settings::FeatureSettings::sources_t sources{ };
			sources.m_context     = &place;
			sources.m_apply       = []( void*, feature_t, int, bool ) {};
			sources.m_available   = []( void*, feature_t ) { return true; };
			sources.m_mode        = []( void* context ) { return static_cast< place_t* >( context )->m_mode; };
			sources.m_run_allowed = []( void* context, feature_t which ) {
				return which == feature_t::funnel_into_portals &&
				       game_options::funnel_run_allowed( static_cast< place_t* >( context )->m_challenge_mode );
			};

			// the rows.
			settings::FeatureSettings rows;

			// load and install.
			if( !config.load( folder.path( ) ) || !rows.install( config, sources ) )
				return false;

			// the funnel row.
			const setting_id_t funnel = config.find( "feature_funnel_into_portals" );

			// the gate: Practice anywhere, a run only in challenge mode.
			const bool gate = game_options::funnel_off( 0, run_mode_t::run, true ) &&
			                  !game_options::funnel_off( 0, run_mode_t::run, false ) &&
			                  game_options::funnel_off( 0, run_mode_t::practice, false ) &&
			                  !game_options::funnel_off( 1, run_mode_t::run, true );

			// the row: free in a challenge mode run, locked with a note in a fullgame one.
			char       note[ 160 ]{ };
			const bool cm_free         = !settings::FeatureSettings::row_state( &rows, funnel, note, sizeof( note ) );
			place.m_challenge_mode     = false;
			const bool fullgame_locked = settings::FeatureSettings::row_state( &rows, funnel, note, sizeof( note ) ) &&
			                             std::strstr( note, "fullgame run keeps the funnel on" );

			// no other practice_only row gets the exception.
			place.m_challenge_mode   = true;
			const bool others_locked = settings::FeatureSettings::row_state(
			    &rows, config.find( "feature_trigger_view" ), note, sizeof( note ) );

			// the badge: the funnel off in a run is legal, as before.
			feature_values_t values{ };
			feature_flags_t  available{ };

			// the values applied.
			for( std::size_t index = 0; index < feature_count; ++index ) {
				values[ index ]    = feature_table[ index ].m_default;
				available[ index ] = true;
			}

			// with funnel off.
			values[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ] = 0;
			const run_mode::badge_t badge = run_mode::make_badge( run_mode_t::run, values, available, false, false,
			                                                      run_mode::game_setup_t{ } );
			const bool              legal = badge.m_level == run_mode::badge_level_t::legal;

			// the demo: allowed in a challenge mode run, practice only elsewhere.
			char text[ 64 ]{ };
			demos::feature_text( text, sizeof( text ), feature_t::funnel_into_portals, { 0, true, false, true } );
			const bool stamp_cm = std::strcmp( text, "0 off allowed" ) == 0;
			demos::feature_text( text, sizeof( text ), feature_t::funnel_into_portals, { 0, true, false, false } );
			const bool stamp_fullgame = std::strcmp( text, "0 off practice_only" ) == 0;

			// remove.
			rows.remove( );
			const bool ok = gate && cm_free && fullgame_locked && others_locked && legal && stamp_cm && stamp_fullgame;
			if( !ok )
				std::printf( "  gate=%d cm_free=%d fullgame_locked=%d others=%d legal=%d stamp=%d/%d\n", gate, cm_free,
				             fullgame_locked, others_locked, legal, stamp_cm, stamp_fullgame );

			return ok;
		}

		constexpr test_t tests[]{
		    { "game options defaults", test_defaults },
		    { "game options funnel in challenge mode runs", test_funnel_in_challenge_mode_runs },
		    { "game options bind undo", test_bind_undo },
		    { "game options video trial", test_video_trial },
		    { "game options keyboard", test_keyboard },
		    { "game options row right click", test_row_right_click },
		    { "game options client rows on video", test_client_rows },
		    { "game options several commands", test_several_commands },
		    { "game options held keys", test_held_keys },
		    { "game options old commands", test_old_commands },
		    { "game options keys on controls", test_keys_on_controls },
		    { "game options setting binds", test_setting_binds },
		    { "game options your keys", test_key_jobs },
		    { "game options your keys actions", test_key_job_actions },
		    { "game options your keys section", test_keys_section },
		    { "game options old keys to game binds", test_old_keys },
		    { "game options old keys leave the files", test_old_keys_retired },
		    { "game options bind parts", test_bind_parts },
		    { "game options values", test_values },
		    { "game options typed numbers clamped", test_typed_clamped },
		    { "game options sections", test_sections },
		    { "game options video mode", test_video_mode },
		    { "game options bindings", test_bindings },
		    { "game options switch value", test_switch_value },
		    { "game options capture events", test_capture_events },
		    { "game options resolution labels", test_resolution_labels },
		    { "game options resolution list", test_resolution_list },
		    { "game options choose", test_choose },
		    { "game options fill", test_screen_fill },
		    { "game options dropdown", test_screen_dropdown },
		    { "game options screen", test_screen },
		    { "game options in settings search", test_settings_search },
		    { "game options remembered fov and fps cap", test_remembered_options },
		    { "game options owned portal visibility and save screenshot", test_owned_options },
		    { "game options slow walk, fullbright and funnel cvars", test_cvar_rows },
		    { "game options slow walk is a held key on Controls", test_slow_walk_key },
		    { "game options places can't change gameplay rows in a run", test_cvar_rows_conditions_in_runs },
		};
	}

	test_table_t game_options_tests( ) noexcept {
		return make_table( tests );
	}
}
