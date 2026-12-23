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
		using game_options::aspect_name;
		using game_options::bind_table_t;
		using game_options::bound_key_t;
		using game_options::cvar_sources_t;
		using game_options::CvarRows;
		using game_options::display_mode_t;
		using game_options::funnel_off;
		using game_options::GameOptionsModel;
		using game_options::GameOptionsScreen;
		using game_options::held_sources_t;
		using game_options::kept_option_t;
		using game_options::kept_options;
		using game_options::key_commands;
		using game_options::key_remap_t;
		using game_options::key_source_t;
		using game_options::key_text_t;
		using game_options::max_bind_length;
		using game_options::missing_releases;
		using game_options::move_old_commands;
		using game_options::move_old_keys;
		using game_options::old_key_t;
		using game_options::old_keys;
		using game_options::old_keys_moved_setting;
		using game_options::option_kind_t;
		using game_options::option_row_t;
		using game_options::option_section_t;
		using game_options::owned;
		using game_options::page_t;
		using game_options::release_key;
		using game_options::remembered_fov;
		using game_options::remembered_fps_max;
		using game_options::remembered_portal_pvs;
		using game_options::remembered_save_screenshot;
		using game_options::remembered_viewmodel_fov;
		using game_options::RememberedCvar;
		using game_options::resolution_label;
		using game_options::sources_t;
		using game_options::video_mode_t;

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

			static bool read_variable( void* context, const char* name, float& value ) {
				auto&      game  = *static_cast< fake_game_t* >( context );
				const auto found = game.m_variables.find( name );
				if( found == game.m_variables.end( ) )
					return false;

				value = found->second;
				return true;
			}

			static bool run_command( void* context, const char* command ) {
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
			}

			static bool read_video_mode( void* context, video_mode_t& mode ) {
				mode = static_cast< fake_game_t* >( context )->m_mode;
				return true;
			}

			static const char* read_binding( void* context, std::int32_t code ) {
				const auto& binds = static_cast< fake_game_t* >( context )->m_binds;
				const auto  found = binds.find( code );

				return found == binds.end( ) ? nullptr : found->second.c_str( );
			}

			static void note_changed( void* context, const char* variable, float value ) {
				char line[ 64 ];
				std::snprintf( line, sizeof( line ), "%s %g;", variable, value );
				static_cast< fake_game_t* >( context )->m_changed += line;
			}

			// the fake game as the model's sources.
			sources_t sources( ) {
				sources_t sources{ };
				sources.m_variable   = read_variable;
				sources.m_command    = run_command;
				sources.m_video_mode = read_video_mode;
				sources.m_binding    = read_binding;
				sources.m_changed    = note_changed;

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

		// keeps what a console command prints, a line each.
		void append_line( void* context, const char* line ) {
			*static_cast< std::string* >( context ) += std::string( line ) + "\n";
		}

		// p2sr_options refresh: the pages read the game again.
		void refresh_pages( GameOptionsScreen& screen ) {
			std::string printed;
			const char* refresh[]{ "p2sr_options", "refresh" };
			screen.command( 2, refresh, append_line, &printed );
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

			// a switch sends its command and saves.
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

		// a section's label by its page and place; null for none.
		const char* section_label( const GameOptionsModel& model, page_t page, std::int32_t index ) {
			const option_section_t* sections = model.sections( );

			for( std::size_t entry = 0; entry < *model.section_count( ); ++entry ) {
				if( sections[ entry ].m_page == static_cast< std::int32_t >( page ) &&
				    sections[ entry ].m_index == index )
					return sections[ entry ].m_label;
			}

			return nullptr;
		}

		// a page's section names in order, comma separated.
		std::string section_names( const GameOptionsModel& model, page_t page ) {
			std::string text;

			for( std::int32_t index = 0; section_label( model, page, index ); ++index )
				text += std::string( index > 0 ? ", " : "" ) + section_label( model, page, index );

			return text;
		}

		// every option's row once, in a listed sub-section, after its heading.
		bool rows_under_headings( const GameOptionsModel& model ) {
			bool        every   = true;
			std::size_t options = 0;
			const char* heading = nullptr;

			// a heading row names the section of the rows after it.
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const option_row_t& row   = model.rows( )[ index ];
				const auto          page  = static_cast< page_t >( row.m_page );
				const char*         label = section_label( model, page, row.m_section );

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

			return every;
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

			// the sections the navigation lists.
			const std::size_t count = *model.section_count( );

			// as the navigation lists them.
			const bool navigation = section_names( model, page_t::video ) == "Display, Quality, Portal gun" &&
			                        section_names( model, page_t::audio ) == "Volume, Voice, Menus" &&
			                        section_names( model, page_t::controls ) ==
			                            "Mouse, Movement, Portal gun, Interaction, Run, Practice, Viewsnaps, Demos, "
			                            "Triggers, Coop, Game, Your keys" &&
			                        count == 18;

			const bool every = rows_under_headings( model );

			const bool found = model.find_section( page_t::controls, "Portal gun" ) == 2 &&
			                   model.find_section( page_t::video, "Voice" ) == -1;
			const bool row = row_of( model, "Fire orange portal" )->m_section == 2 &&
			                 row_of( model, "Zoom" )->m_section == 3 && row_of( model, "Voice volume" )->m_section == 1;

			// say which part failed.
			if( !( navigation && every && found && row ) )
				std::printf( "\n  navigation=%d every=%d found=%d row=%d (%s | %s | %s)\n", navigation, every, found,
				             row, section_names( model, page_t::video ).c_str( ),
				             section_names( model, page_t::audio ).c_str( ),
				             section_names( model, page_t::controls ).c_str( ) );

			return navigation && every && found && row;
		}

		// the display mode isn't known until it is picked; then the size and
		// the mode go out together, as mat_setvideomode takes them.
		bool test_video_mode( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// until a mode is picked Resolution is off and Display mode says Unknown.
			const bool unknown = value_is( model, "Resolution", "1920 \xC3\x97 1080 (16:9)" ) &&
			                     row_of( model, "Resolution" )->m_disabled &&
			                     value_is( model, "Display mode", "Unknown" ) && !model.step( model.find( "" ), 1 );
			std::size_t resolution = GameOptionsModel::option_count( );
			std::size_t display    = resolution;

			// the two rows' option ids.
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const option_row_t& row = model.rows( )[ index ];
				if( std::strcmp( row.m_label, "Resolution" ) == 0 )
					resolution = static_cast< std::size_t >( row.m_id );

				if( std::strcmp( row.m_label, "Display mode" ) == 0 )
					display = static_cast< std::size_t >( row.m_id );
			}

			// a disabled row doesn't step.
			const bool blocked = !model.step( resolution, 1 ) && game.m_log.empty( );

			// picking a mode sends size and mode, and opens up Resolution.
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

		// keys bound as a player might have them.
		void bind_sample_keys( fake_game_t& game ) {
			game.m_binds[ settings::key_named( "w" ) ]          = "+forward; +remote_view";
			game.m_binds[ settings::key_named( "SPACE" ) ]      = "+jump";
			game.m_binds[ settings::key_named( "MWHEELDOWN" ) ] = "+jump";
			game.m_binds[ settings::key_named( "e" ) ]          = "+use";
			game.m_binds[ settings::key_named( "1" ) ]          = "toggle developer";
		}

		// a key row shows its keys, and what else they do.
		bool key_row_shown( const GameOptionsModel& model ) {
			const option_row_t* forward = row_of( model, "Move forward" );
			const bool          shown   = value_is( model, "Jump", "Space, Wheel Down" ) &&
			                   value_is( model, "Move back", "Not bound" ) && forward && forward->m_other_count == 1 &&
			                   std::strcmp( forward->m_others[ 0 ], "W also does Remote view" ) == 0 &&
			                   row_of( model, "Remote view" )->m_other_count == 1 && model.mismatches( ) == 0;

			return shown;
		}

		// capturing: Escape cancels, a used key is shared, a key the action has changes nothing.
		bool captured_keys_bind( fake_game_t& game, GameOptionsModel& model ) {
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

			if( !( escape && bound && again && other ) )
				std::printf( "\n  escape=%d bound=%d again=%d other=%d\n", escape, bound, again, other );

			return escape && bound && again && other;
		}

		// clearing and removing take the action off a key, not the key's other actions.
		bool keys_come_off( fake_game_t& game, GameOptionsModel& model ) {
			const std::size_t jump = model.find( "+jump" );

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

			if( !( cleared && removed ) )
				std::printf( "\n  cleared=%d removed=%d\n", cleared, removed );

			return cleared && removed;
		}

		// reading again shows console binds, and counts keys past those shown.
		bool rereads_binds( fake_game_t& game, GameOptionsModel& model ) {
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

			if( !( kept && many ) )
				std::printf( "\n  kept=%d many=%d\n", kept, many );

			return kept && many;
		}

		// the engine's key bindings: pressing a key binds it, Escape cancels,
		// and a key two actions share is shown.
		bool test_bindings( ) {
			fake_game_t game = sample_game( );
			bind_sample_keys( game );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			// each subject in turn, on the same binds.
			const bool shown    = key_row_shown( model );
			const bool captured = captured_keys_bind( game, model );
			const bool removed  = keys_come_off( game, model );
			const bool reread   = rereads_binds( game, model );

			// say which part failed.
			if( !( shown && captured && removed && reread ) )
				std::printf( "\n  shown=%d captured=%d removed=%d reread=%d log=%s\n", shown, captured, removed, reread,
				             game.m_log.c_str( ) );

			return shown && captured && removed && reread;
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

		bool label_is( std::int32_t width, std::int32_t height, const char* expected ) {
			char label[ 48 ];
			resolution_label( label, sizeof( label ), width, height );

			if( std::strcmp( label, expected ) == 0 )
				return true;

			std::printf( "\n  %d x %d is '%s', expected '%s'\n", width, height, label, expected );
			return false;
		}

		// sizes as the Resolution list names them, with the usual aspect ratio.
		bool test_resolution_labels( ) {
			return label_is( 1920, 1080, "1920 \xC3\x97 1080 (16:9)" ) &&
			       label_is( 1366, 768, "1366 \xC3\x97 768 (16:9)" ) &&
			       label_is( 1680, 1050, "1680 \xC3\x97 1050 (16:10)" ) &&
			       label_is( 1024, 768, "1024 \xC3\x97 768 (4:3)" ) &&
			       label_is( 1280, 1024, "1280 \xC3\x97 1024 (5:4)" ) &&
			       label_is( 2560, 1080, "2560 \xC3\x97 1080 (21:9)" ) &&
			       label_is( 3440, 1440, "3440 \xC3\x97 1440 (21:9)" ) &&
			       label_is( 5120, 1440, "5120 \xC3\x97 1440 (32:9)" ) &&
			       label_is( 1280, 768, "1280 \xC3\x97 768 (5:3)" ) && label_is( 1000, 701, "1000 \xC3\x97 701" ) &&
			       !aspect_name( 0, 1080 ) && !aspect_name( 1280, 768 );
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

			// the list is now the display's, with the current size in it.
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

			refresh_pages( screen );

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

			// Left steps the row with the list closed.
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

		os::input_event_t key_event( os::key_t key ) {
			os::input_event_t event{ };
			event.m_kind = os::input_kind_t::key_down;
			event.m_key  = key;

			return event;
		}

		os::input_event_t button_event( std::int32_t button ) {
			os::input_event_t event{ };
			event.m_kind   = os::input_kind_t::mouse_down;
			event.m_button = button;

			return event;
		}

		os::input_event_t wheel_event( float notches ) {
			os::input_event_t event{ };
			event.m_kind  = os::input_kind_t::mouse_wheel;
			event.m_wheel = notches;

			return event;
		}

		// hands an event over as the UI does: captured(ev.key_identifier, ev.button, ev.wheel), as text.
		bool deliver_capture( GameOptionsModel& model, const os::input_event_t& event ) {
			ui_capture_t capture{ };
			if( !capture_input( event, capture ) )
				return false;

			const std::string key_text    = std::to_string( capture.m_key_identifier );
			const std::string button_text = std::to_string( capture.m_button );
			const std::string wheel_text  = std::to_string( capture.m_wheel );
			const char*       arguments[]{ key_text.c_str( ), button_text.c_str( ), wheel_text.c_str( ) };

			return model.capture_key( settings::key_from_capture( arguments, 3 ) );
		}

		// every kind of input binds its key to Jump.
		bool each_input_binds( fake_game_t& game, GameOptionsModel& model ) {
			const std::size_t jump = model.find( "+jump" );

			// an input and the key it should bind.
			struct case_t {
				os::input_event_t m_event;
				const char*       m_name;
			};

			// every kind of input.
			const case_t cases[]{
			    { key_event( os::key_t::space ), "SPACE" },
			    { key_event( os::key_t::enter ), "ENTER" },
			    { key_event( os::key_t::tab ), "TAB" },
			    { key_event( os::key_t::up ), "UPARROW" },
			    { key_event( os::key_t::down ), "DOWNARROW" },
			    { key_event( os::key_t::left ), "LEFTARROW" },
			    { key_event( os::key_t::right ), "RIGHTARROW" },
			    { key_event( os::key_t::backspace ), "BACKSPACE" },
			    { wheel_event( 1.0f ), "MWHEELUP" },
			    { wheel_event( -1.0f ), "MWHEELDOWN" },
			    { button_event( 0 ), "MOUSE1" },
			    { button_event( 1 ), "MOUSE2" },
			    { button_event( 2 ), "MOUSE3" },
			    { button_event( 3 ), "MOUSE4" },
			    { button_event( 4 ), "MOUSE5" },
			};

			// each input binds its key.
			bool every = true;

			for( const case_t& entry : cases ) {
				game.m_log.clear( );
				const std::string expected = std::string( "bind \"" ) + entry.m_name + "\" \"+jump\";";
				if( !model.begin_capture( jump ) || !deliver_capture( model, entry.m_event ) ||
				    game.m_log != expected || model.capturing( ) ) {
					std::printf( "\n  %s didn't bind: %s\n", entry.m_name, game.m_log.c_str( ) );
					every = false;
				}
			}

			return every;
		}

		// a release or a move keeps the capture waiting, and Escape cancels it.
		bool only_presses_capture( fake_game_t& game, GameOptionsModel& model ) {
			const std::size_t jump = model.find( "+jump" );

			// a release or a move isn't a press: the capture keeps waiting.
			os::input_event_t release = key_event( os::key_t::space );
			release.m_kind            = os::input_kind_t::key_up;
			os::input_event_t move{ };
			move.m_kind = os::input_kind_t::mouse_move;
			game.m_log.clear( );
			const bool waits = model.begin_capture( jump ) && !deliver_capture( model, release ) &&
			                   !deliver_capture( model, move ) && model.capturing( ) && game.m_log.empty( );

			// escape only cancels.
			const bool cancels = !deliver_capture( model, key_event( os::key_t::escape ) ) && !model.capturing( ) &&
			                     game.m_log.empty( );

			if( !( waits && cancels ) )
				std::printf( "\n  waits=%d cancels=%d\n", waits, cancels );

			return waits && cancels;
		}

		// a capture takes the game window's events as the UI hands them over: keys, both wheel
		// directions and five mouse buttons each bind to Jump. Escape cancels.
		bool test_capture_events( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );

			const bool every = each_input_binds( game, model );

			// all of them stay bound.
			const bool all = model.keys_of( "+jump" ) ==
			                 "ENTER, SPACE, BACKSPACE, TAB, UPARROW, LEFTARROW, DOWNARROW, RIGHTARROW, MOUSE1, MOUSE2, "
			                 "MOUSE3, MOUSE4, MOUSE5, MWHEELUP, MWHEELDOWN";

			const bool presses = only_presses_capture( game, model );

			// say which part failed.
			if( !( every && all && presses ) )
				std::printf( "\n  every=%d all=%d presses=%d keys=%s\n", every, all, presses,
				             model.keys_of( "+jump" ).c_str( ) );

			return every && all && presses;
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

			// read the game's values through the console command.
			refresh_pages( screen );
			std::string printed;

			// set, check, bind and keys print what they did.
			const char* set[]{ "p2sr_options", "set", "volume", "50" };
			const char* check[]{ "p2sr_options", "check" };
			const char* bind[]{ "p2sr_options", "bind", "+jump", "SPACE" };
			const char* keys[]{ "p2sr_options", "keys", "+jump" };
			screen.command( 4, set, append_line, &printed );
			screen.command( 2, check, append_line, &printed );
			screen.command( 4, bind, append_line, &printed );
			screen.command( 3, keys, append_line, &printed );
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

		// Settings and the game pages over a sample game, on one UI.
		struct game_pages_t {
			Ui                       m_ui;
			Config                   m_config;
			settings::SettingsScreen m_settings{ m_config, m_ui };
			fake_game_t              m_game = sample_game( );
			GameOptionsScreen        m_screen;

			bool install( ) {
				return m_settings.install( ) && m_screen.install( m_game.sources( ), m_ui, m_settings );
			}
		};

		// a game option is found before its page was opened, and opening it highlights it.
		bool search_opens_game_option( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;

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

			return found && opened;
		}

		// other pages' rows are found by help text and by key; picking a section ends the highlight.
		bool search_finds_other_pages( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const std::size_t antialias                  = screen.model( ).find( "mat_antialias" );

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

			return audio && binds && ended;
		}

		// a search from a game page opens other pages and the list.
		bool search_from_a_page( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;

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

			return other && list;
		}

		// picking a sub-section or leaving the page ends a search.
		bool leaving_ends_search( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;

			screen.open( page_t::controls );
			settings.set_query( "jump" );
			screen.select_section( 1 );
			const bool picked = !settings.search( ).searching( );
			settings.set_query( "jump" );
			screen.close( );
			const bool left = !settings.search( ).searching( );

			return picked && left;
		}

		// Settings' search finds every page's rows, before any page
		// was opened: a match opens its page at its sub-section with the row
		// highlighted, and picking a sub-section ends the highlight.
		bool test_settings_search( ) {
			game_pages_t pages;
			pages.m_config.add( { "sample_scale", "client", "Sample", "Sample scale", "A row of the list.",
			                      setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );

			// install and open.
			if( !pages.install( ) || !pages.m_settings.open( ) )
				return false;

			const bool opened = search_opens_game_option( pages );
			const bool others = search_finds_other_pages( pages );
			const bool from   = search_from_a_page( pages );
			const bool ended  = leaving_ends_search( pages );
			pages.m_screen.remove( );

			return opened && others && from && ended;
		}

		// the FOV: nothing to restore at first, only values in range are kept, under a hidden setting.
		bool fov_is_remembered( Config& config, RememberedCvar& fov ) {
			char line[ 32 ]{ };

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

			if( !( empty && ranged && kept && cramped && hidden && twice ) )
				std::printf( "  empty=%d ranged=%d kept=%d cramped=%d hidden=%d twice=%d\n", empty, ranged, kept,
				             cramped, hidden, twice );

			return empty && ranged && kept && cramped && hidden && twice;
		}

		// the portal gun's FOV has its own hidden setting, cvar and range.
		bool viewmodel_fov_is_remembered( Config& config, RememberedCvar& viewmodel, const RememberedCvar& fov ) {
			char line[ 32 ]{ };

			// the portal gun's: its own hidden setting, cvar and range (40 to 90).
			const bool gun = viewmodel.install( config, remembered_viewmodel_fov ) && viewmodel.remembered( ) == 0.0f &&
			                 !viewmodel.remember( 105.0f ) && !viewmodel.remember( 35.0f ) &&
			                 viewmodel.remember( 70.0f ) && viewmodel.restore_command( line, sizeof( line ) ) &&
			                 std::strcmp( line, "cl_viewmodelfov 70" ) == 0 &&
			                 std::strchr( remembered_viewmodel_fov.m_setting, '.' ) != nullptr &&
			                 fov.remembered( ) == 105.0f;

			return gun;
		}

		// the FPS cap the same way, never held back by a feature row.
		bool fps_cap_is_remembered( Config& config, RememberedCvar& fps ) {
			char line[ 32 ]{ };

			// the FPS cap the same way, from 30 to 999: load_uncap's 0
			// during a load is never kept. it needs no hold row.
			const bool cap = fps.install( config, remembered_fps_max ) && !fps.remember( 0.0f ) &&
			                 !fps.remember( 29.0f ) && !fps.remember( 1000.0f ) && fps.remember( 144.0f ) &&
			                 fps.restore_command( line, sizeof( line ) ) && std::strcmp( line, "fps_max 144" ) == 0 &&
			                 std::strchr( remembered_fps_max.m_setting, '.' ) != nullptr;
			bool unheld = false;

			for( const kept_option_t& option : kept_options )
				unheld = unheld || ( option.m_option == &remembered_fps_max && option.m_hold == feature_t::count );

			if( !( cap && unheld ) )
				std::printf( "  cap=%d unheld=%d\n", cap, unheld );

			return cap && unheld;
		}

		// the next start restores all three.
		bool remembered_after_reload( const char* path ) {
			char line[ 32 ]{ };

			Config         config;
			RememberedCvar fov;
			RememberedCvar viewmodel;
			RememberedCvar fps;

			return config.load( path ) && fov.install( config, remembered_fov ) && fov.remembered( ) == 105.0f &&
			       fov.restore_command( line, sizeof( line ) ) && std::strcmp( line, "cl_fov 105" ) == 0 &&
			       viewmodel.install( config, remembered_viewmodel_fov ) && viewmodel.remembered( ) == 70.0f &&
			       fps.install( config, remembered_fps_max ) && fps.remembered( ) == 144.0f;
		}

		// the FOVs and FPS cap kept in the client's own config: nothing to restore at first, only values
		// in the row's range are kept, and they are there after the config loads again.
		bool test_remembered_options( ) {
			TempFolder folder{ "remembered_options" };
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				RememberedCvar fov;
				RememberedCvar viewmodel;
				RememberedCvar fps;

				const bool view = fov_is_remembered( config, fov );
				const bool gun  = viewmodel_fov_is_remembered( config, viewmodel, fov );
				const bool cap  = fps_cap_is_remembered( config, fps );

				if( !( view && gun && cap ) ) {
					std::printf( "  fov=%d gun=%d cap=%d\n", view, gun, cap );

					return false;
				}

				// the Client's save, at its next save point.
				config.save( );
			}

			return remembered_after_reload( folder.path( ) );
		}

		// with nothing saved both are off and say so; only 0 and 1 are kept.
		bool owned_options_start_off( Config& config, RememberedCvar& pvs, RememberedCvar& shot ) {
			char line[ 64 ]{ };

			const bool fresh = pvs.install( config, remembered_portal_pvs ) &&
			                   shot.install( config, remembered_save_screenshot ) && pvs.owned( ) && shot.owned( ) &&
			                   pvs.remembered( ) == 0.0f && shot.remembered( ) == 0.0f &&
			                   pvs.restore_command( line, sizeof( line ) ) &&
			                   std::strcmp( line, "r_portal_use_pvs_optimization 0" ) == 0 &&
			                   shot.restore_command( line, sizeof( line ) ) &&
			                   std::strcmp( line, "save_screenshot 0" ) == 0;

			const bool kept = !pvs.remember( 2.0f ) && pvs.remember( 1.0f ) &&
			                  pvs.restore_command( line, sizeof( line ) ) &&
			                  std::strcmp( line, "r_portal_use_pvs_optimization 1" ) == 0 && shot.remember( 1.0f ) &&
			                  shot.remember( 0.0f ) && shot.restore_command( line, sizeof( line ) ) &&
			                  std::strcmp( line, "save_screenshot 0" ) == 0;

			return fresh && kept;
		}

		// both rows are Video toggles that send the cvar, whatever the game held.
		bool owned_rows_toggle( ) {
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

			return rows;
		}

		// how many of the two no feature row holds back.
		int unheld_owned_options( ) {
			int held = 0;

			for( const kept_option_t& option : kept_options ) {
				if( ( option.m_option == &remembered_portal_pvs || option.m_option == &remembered_save_screenshot ) &&
				    option.m_hold == feature_t::count )
					++held;
			}

			return held;
		}

		// the portal visibility and save screenshot rows are Video toggles
		// the client owns: off with nothing saved (the game's own 1 is not kept),
		// the "set it off" command is always there, and only a row changes them.
		bool test_owned_options( ) {
			TempFolder folder{ "owned_options" };
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				RememberedCvar pvs;
				RememberedCvar shot;

				if( !owned_options_start_off( config, pvs, shot ) )
					return false;

				config.save( );
			}

			// the next start has both values.
			Config         config;
			RememberedCvar pvs;
			RememberedCvar shot;
			const bool     restart = config.load( folder.path( ) ) && pvs.install( config, remembered_portal_pvs ) &&
			                     shot.install( config, remembered_save_screenshot ) && pvs.remembered( ) == 1.0f &&
			                     shot.remembered( ) == 0.0f;

			const bool rows = owned_rows_toggle( );
			const int  held = unheld_owned_options( );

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

			// each has its row.
			for( const char* command : client )
				all = all && model.find( command ) != GameOptionsModel::option_count( );

			// every old key setting's command has its row there.
			for( const old_key_t& old : old_keys )
				all = all && model.find( old.m_command ) != GameOptionsModel::option_count( );

			// a bound one shows its key, with no conflict.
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

			// it is listed as Not bound, and takes the key pressed.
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

		void bind_key( bind_table_t& binds, const char* key, const char* command ) {
			copy_text( binds.m_commands[ static_cast< std::size_t >( settings::key_named( key ) ) ].data( ),
			           max_bind_length, command );
		}

		// binds of every sort.
		void bind_every_sort( bind_table_t& binds ) {
			bind_key( binds, "SPACE", "+jump" );
			bind_key( binds, "w", "+forward; +remote_view" );
			bind_key( binds, "g", "p2sr_setting_toggle fullbright" );
			bind_key( binds, "h", "+p2sr_setting_second cl_fov 90 110" );
			bind_key( binds, "c", "+p2sr_action 2" );
			bind_key( binds, "MWHEELUP", "+jump" );
			bind_key( binds, "F5", "jpeg" );
			bind_key( binds, "ALT", "+p2sr_setting_on slow_walk" );
			bind_key( binds, "1", "+jump; p2sr_setting_toggle fullbright; +p2sr_action 2" );
			bind_key( binds, "`", "toggleconsole" );
			bind_key( binds, "PAUSE", "pause" );
		}

		// remaps on a bound wheel direction and on a free one.
		std::vector< key_remap_t > wheel_remaps( ) {
			return { { settings::key_named( "MWHEELUP" ), "+duck", 2, 0, "Scroll" },
			         { settings::key_named( "MWHEELDOWN" ), "+use", 3, 1, "Other" },
			         { settings::key_named( "MWHEELDOWN" ), "+duck", 4, 0, "Third" } };
		}

		// the plain words for the commands the client or the game names.
		bool job_text( void*, const std::string& command, key_text_t& named ) {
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
		}

		// a key's entry; null and a line when it isn't listed.
		const bound_key_t* bound_key( const std::vector< bound_key_t >& keys, const char* name ) {
			for( const bound_key_t& found : keys ) {
				if( found.m_code == settings::key_named( name ) )
					return &found;
			}

			std::printf( "\n  no key %s\n", name );
			return nullptr;
		}

		// one entry's name, text and note.
		bool entry_is( const std::vector< bound_key_t >& keys, const char* name, const char* what, const char* note ) {
			const bound_key_t* found = bound_key( keys, name );
			if( found && found->m_what == what && found->m_note == note )
				return true;

			std::printf( "\n  %s: '%s' / '%s'\n", name, found ? found->m_what.c_str( ) : "",
			             found ? found->m_note.c_str( ) : "" );

			return false;
		}

		// one entry per key, its jobs together, the remaps as plain text.
		bool entries_in_words( const std::vector< bound_key_t >& keys ) {
			const bool entries =
			    keys.size( ) == 12 && entry_is( keys, "SPACE", "Jump \xC2\xB7 Controls", "" ) &&
			    entry_is( keys, "w", "Move forward \xC2\xB7 Controls, +remote_view \xC2\xB7 Console or cfg",
			              "Both run on each press" ) &&
			    entry_is( keys, "g", "Fullbright: toggle \xC2\xB7 Practice", "" ) &&
			    entry_is( keys, "h", "Field of view: 110 while held, else 90 \xC2\xB7 Settings", "" ) &&
			    entry_is( keys, "c", "Crouch \xC2\xB7 Custom action", "" ) &&
			    entry_is( keys, "F5", "jpeg \xC2\xB7 Console or cfg", "" ) &&
			    entry_is( keys, "ALT", "Slow walk \xC2\xB7 Controls", "" ) &&
			    entry_is( keys, "1",
			              "Jump \xC2\xB7 Controls, Fullbright: toggle \xC2\xB7 Practice, Crouch \xC2\xB7 Custom action",
			              "All 3 run on each press" ) &&
			    entry_is( keys, "MWHEELUP", "Jump \xC2\xB7 Controls; Scroll makes it Duck while on", "" ) &&
			    entry_is( keys, "MWHEELDOWN", "Other makes it +use while on; Third makes it Duck while on",
			              "2 custom actions remap it: the one turned on last wins" );

			return entries;
		}

		// what Go to opens, job by job.
		bool jobs_have_targets( const std::vector< bound_key_t >& keys ) {
			const bound_key_t* fov    = bound_key( keys, "h" );
			const bound_key_t* crouch = bound_key( keys, "c" );
			const bound_key_t* slow   = bound_key( keys, "ALT" );
			const bound_key_t* jpeg   = bound_key( keys, "F5" );
			const bound_key_t* wheel  = bound_key( keys, "MWHEELUP" );
			const bool         jobs   = fov && fov->m_jobs[ 0 ].m_source == key_source_t::setting &&
			                  fov->m_jobs[ 0 ].m_target == "cl_fov" && crouch && crouch->m_jobs[ 0 ].m_action == 2 &&
			                  slow && slow->m_jobs[ 0 ].m_source == key_source_t::game &&
			                  slow->m_jobs[ 0 ].m_target == "+p2sr_setting_on slow_walk" && jpeg &&
			                  !owned( jpeg->m_jobs[ 0 ] ) && wheel && wheel->m_jobs.size( ) == 2 &&
			                  wheel->m_jobs[ 1 ].m_source == key_source_t::remap && wheel->m_jobs[ 1 ].m_action == 2 &&
			                  owned( wheel->m_jobs[ 1 ] );

			return jobs;
		}

		// letters, digits, named keys (` and Pause among them), the mouse last.
		bool keys_in_order( const std::vector< bound_key_t >& keys ) {
			std::string order;

			// their names in the order listed.
			for( const bound_key_t& found : keys )
				order += std::string{ settings::engine_key_name( found.m_code ) } + " ";

			const bool ordered = order == "c g h w 1 ` SPACE PAUSE ALT F5 MWHEELUP MWHEELDOWN " ||
			                     ( std::printf( "\n  order %s\n", order.c_str( ) ), false );

			return ordered;
		}

		// Your keys lists each bound key once, its jobs in plain words and where each was set up, in the
		// order a player scans the keys. several jobs on one press are a conflict, a remap of it isn't.
		bool test_key_jobs( ) {
			bind_table_t binds;
			bind_every_sort( binds );
			const std::vector< key_remap_t > remaps = wheel_remaps( );

			// the keys as listed.
			const std::vector< bound_key_t > keys = bound_keys( binds, remaps, job_text, nullptr );

			const bool entries = entries_in_words( keys );
			const bool jobs    = jobs_have_targets( keys );
			const bool ordered = keys_in_order( keys );

			return entries && jobs && ordered;
		}

		// a Your keys entry's Change key moves all its jobs to the key
		// pressed (one undoable edit for the binds), Clear takes them all off,
		// and a remap goes to its action's step.
		struct remap_game_t : fake_game_t {
			std::vector< key_remap_t > m_remaps;
			std::string                m_moves;  // "<action> <step> <code>;" per remap change

			static bool read_remap( void* context, std::size_t index, key_remap_t& remap ) {
				const auto& game = *static_cast< remap_game_t* >( static_cast< fake_game_t* >( context ) );
				if( index >= game.m_remaps.size( ) )
					return false;

				remap = game.m_remaps[ index ];
				return true;
			}

			static bool move_key( void* context, std::uint32_t action, std::size_t step, std::int32_t code ) {
				auto& game = *static_cast< remap_game_t* >( static_cast< fake_game_t* >( context ) );
				game.m_moves += std::to_string( action ) + " " + std::to_string( step ) + " " + std::to_string( code ) +
				                ";";

				return true;
			}

			// the sources with remaps.
			sources_t remap_sources( ) {
				sources_t made   = sources( );
				made.m_key_remap = read_remap;
				made.m_remap_key = move_key;

				return made;
			}
		};

		// a Your keys entry's option by its key.
		std::size_t key_option( const GameOptionsModel& model, const char* key ) {
			for( std::size_t option = GameOptionsModel::key_base; model.bound_key( option ); ++option ) {
				if( model.bound_key( option )->m_code == settings::key_named( key ) )
					return option;
			}

			return GameOptionsModel::no_option;
		}

		bool test_key_job_actions( ) {
			remap_game_t game;
			game.m_binds = { { settings::key_named( "SPACE" ), "+jump" },
			                 { settings::key_named( "w" ), "+forward; +use" },
			                 { settings::key_named( "e" ), "+attack" },
			                 { settings::key_named( "MWHEELUP" ), "+jump" } };
			game.m_remaps.push_back( { settings::key_named( "MWHEELUP" ), "+duck", 4, 1, "Scroll" } );
			GameOptionsModel model( game.remap_sources( ) );
			model.refresh( );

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
			    model.begin_capture( key_option( model, "w" ) ) && model.capture_key( settings::key_named( "e" ) ) &&
			    game.m_log == "bind \"e\" \"+attack; +forward\";bind \"e\" \"+attack; +forward; +use\";unbind \"w\";" &&
			    game.m_binds[ settings::key_named( "w" ) ].empty( ) && model.can_undo( ) && model.undo( ) &&
			    game.m_binds[ settings::key_named( "w" ) ] == "+forward; +use" &&
			    game.m_binds[ settings::key_named( "e" ) ] == "+attack";

			// Clear takes all of a key's jobs off it: the bind, and the remap's step.
			const std::string expected = "4 1 " + std::to_string( settings::key_named( "MWHEELDOWN" ) ) + ";4 1 0;";

			// clearing Space leaves Jump on Wheel Up; Change key and Clear move and clear the remap too.
			const bool cleared =
			    model.clear_key( key_option( model, "SPACE" ) ) &&
			    game.m_binds[ settings::key_named( "SPACE" ) ].empty( ) && keys_are( model, "+jump", "Wheel Up" ) &&
			    model.begin_capture( key_option( model, "MWHEELUP" ) ) &&
			    model.capture_key( settings::key_named( "MWHEELDOWN" ) ) &&
			    game.m_binds[ settings::key_named( "MWHEELDOWN" ) ] == "+jump" && game.m_remaps.size( ) == 1 &&
			    ( game.m_remaps[ 0 ].m_code = settings::key_named( "MWHEELDOWN" ), model.refresh( ), true ) &&
			    model.clear_key( key_option( model, "MWHEELDOWN" ) ) &&
			    game.m_binds[ settings::key_named( "MWHEELDOWN" ) ].empty( ) && game.m_moves == expected;
			if( !( rows && moved && cleared ) )
				std::printf( "\n  rows=%d moved=%d cleared=%d (%s | %s)\n", rows, moved, cleared, game.m_moves.c_str( ),
				             game.m_log.c_str( ) );

			return rows && moved && cleared;
		}

		// the text of the one setting these binds name.
		bool feature_hud_text( void*, const char* setting, const char*& label, const char*& description ) {
			if( std::strcmp( setting, "feature_hud" ) != 0 )
				return false;

			label       = "HUD";
			description = "Draw the in-run HUD.";

			return true;
		}

		// adds the HUD's "off while held" bind from its row, and binds it to L.
		bool bind_hud_off_to_l( GameOptionsModel& model ) {
			return model.begin_capture( model.add_setting_bind( "+p2sr_setting_off feature_hud" ) ) &&
			       model.capture_key( settings::key_named( "l" ) ) &&
			       keys_are( model, "+p2sr_setting_off feature_hud", "L" );
		}

		// both binds are listed; the one whose row has a name says it.
		bool setting_binds_listed( const GameOptionsModel& model ) {
			const std::size_t held  = model.find( "+p2sr_setting_on feature_hud" );
			const bool        shown = model.setting_bind_count( ) == 2 && held >= GameOptionsModel::setting_bind_base &&
			                   keys_are( model, "+p2sr_setting_on feature_hud", "K" ) &&
			                   keys_are( model, "p2sr_setting_toggle mystery_row", "J" ) && row_of( model, "K" ) &&
			                   std::strcmp( row_of( model, "K" )->m_description,
			                                "HUD: on while held \xC2\xB7 Settings" ) == 0 &&
			                   row_of( model, "K" )->m_page == static_cast< std::int32_t >( page_t::controls ) &&
			                   value_is( model, "Jump", "J" );

			return shown;
		}

		// one from a row's menu: listed without a key, then bound.
		bool setting_bind_added( fake_game_t& game, GameOptionsModel& model ) {
			const std::size_t off   = model.add_setting_bind( "+p2sr_setting_off feature_hud" );
			const bool        added = off != GameOptionsModel::no_option && model.setting_bind_count( ) == 3 &&
			                   keys_are( model, "+p2sr_setting_off feature_hud", "" ) && model.begin_capture( off ) &&
			                   model.capture_key( settings::key_named( "l" ) ) &&
			                   game.m_log == "bind \"l\" \"+p2sr_setting_off feature_hud\";" &&
			                   keys_are( model, "+p2sr_setting_off feature_hud", "L" ) &&
			                   model.add_setting_bind( "+p2sr_setting_off feature_hud" ) ==
			                       model.find( "+p2sr_setting_off feature_hud" ) &&
			                   model.add_setting_bind( "+jump" ) == GameOptionsModel::no_option;

			return added;
		}

		// clearing a row's last key, or the menu's Remove, takes the row away.
		bool cleared_rows_go( fake_game_t& game, GameOptionsModel& model ) {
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

			// so does the Settings row menu's Remove.
			const bool by_menu = bind_hud_off_to_l( model ) && model.clear_command( "+p2sr_setting_off feature_hud" ) &&
			                     model.setting_bind_count( ) == 1 && !row_of( model, "L" );

			return cleared && by_key && by_menu;
		}

		// a capture that waits keeps its row when one above it goes.
		bool waiting_capture_stays( GameOptionsModel& model ) {
			const std::size_t first   = model.add_setting_bind( "+p2sr_setting_on feature_hud" );
			const std::size_t waiting = model.add_setting_bind( "p2sr_setting_toggle other_row" );
			const bool        kept    = first < waiting && model.begin_capture( waiting ) && model.clear_key( first ) &&
			                  model.capturing( ) && model.capture_key( settings::key_named( "k" ) ) &&
			                  keys_are( model, "p2sr_setting_toggle other_row", "K" ) &&
			                  model.clear_key( model.find( "p2sr_setting_toggle other_row" ) );

			return kept;
		}

		// Settings rows' binds are listed in Your keys, named
		// after their row, and bound and cleared as any other key row; one
		// picked from a row's menu waits there without a key.
		bool test_setting_binds( ) {
			fake_game_t game                           = sample_game( );
			game.m_binds[ settings::key_named( "k" ) ] = "+p2sr_setting_on feature_hud";
			game.m_binds[ settings::key_named( "j" ) ] = "+jump; p2sr_setting_toggle mystery_row";
			sources_t sources                          = game.sources( );
			sources.m_setting_text                     = feature_hud_text;

			// the model over them.
			GameOptionsModel model( sources );
			model.refresh( );

			const bool shown   = setting_binds_listed( model );
			const bool added   = setting_bind_added( game, model );
			const bool cleared = cleared_rows_go( game, model );
			const bool kept    = waiting_capture_stays( model );
			const bool back    = bind_hud_off_to_l( model );

			return shown && added && cleared && kept && back;
		}

		// an old key setting becomes a game bind once, over what the game bound to the key, unless it
		// runs the command already; the old setting goes back to its default and a mark is set.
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

			// each old setting is back at its default.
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

			// the page shows them on Quick save and Quick load.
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

		// adds a command a key runs to the text, after a "|".
		void append_command( void* context, std::string_view command ) {
			auto& text = *static_cast< std::string* >( context );
			text += ( text.empty( ) ? "" : "|" ) + std::string{ command };
		}

		// what a press or release of a bind runs.
		std::string commands_of( const char* bind, bool pressed ) {
			std::string ran;
			key_commands( bind, pressed, append_command, &ran );

			return ran;
		}

		const char* test_key_binding( void*, std::int32_t code ) {
			if( code == 20 )
				return "+jump; +use";

			return code == 21 ? "+duck" : "";
		}

		bool log_command( void* context, const char* command ) {
			*static_cast< std::string* >( context ) += command;
			return true;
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

			// releasing keys sends what the game leaves out.
			std::string    log;
			held_sources_t sources{ };
			sources.m_binding = test_key_binding;
			sources.m_command = log_command;
			sources.m_context = &log;

			for( std::int32_t code = 19; code < 23; ++code )
				release_key( sources, code );

			// what a press and a release run, the client's releases
			// last; the game's release of "+jump; +use" presses use again.
			const bool ran = commands_of( "+jump; +use", true ) == "+jump|+use" &&
			                 commands_of( "+jump; +use", false ) == "-jump|+use|-use" &&
			                 commands_of( "+forward; +remote_view", false ) == "-forward|+remote_view|-remote_view" &&
			                 commands_of( "say hi; +jump", true ) == "say hi|+jump" &&
			                 commands_of( "say hi; +jump", false ) == "-jump" &&
			                 commands_of( "+duck", false ) == "-duck" && commands_of( nullptr, true ).empty( ) &&
			                 commands_of( "", false ).empty( );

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

			// two changes make one trial.
			const std::size_t resolution = option_of( model, "Resolution" );
			const std::size_t display    = option_of( model, "Display mode" );
			const bool        none       = !model.video_trial( ) && !model.revert_video( ) && !model.keep_video( );
			const bool        trial = model.step( resolution, 1 ) && model.step( display, 1 ) && model.video_trial( ) &&
			                   model.trial_serial( ) == 2;

			// reverting goes back to the first mode.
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

		// arrows step Video's Display rows, and Delete resets one.
		bool keys_step_display_rows( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const GameOptionsModel& model                = screen.model( );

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

			if( !( first && stepped && reset ) )
				std::printf( "\n  first=%d stepped=%d reset=%d\n", first, stepped, reset );

			return first && stepped && reset;
		}

		// space toggles a switch row, and Right leaves it on.
		bool keys_toggle_switch( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const GameOptionsModel& model                = screen.model( );

			const auto vsync = static_cast< std::int32_t >( model.find( "mat_vsync" ) );
			for( int step = 0; step < 10 && screen.focus( ) != vsync; ++step )
				screen.key( ui_key::down, false, false );

			// space toggles it.
			screen.key( ui_key::space, false, false );
			const bool toggled = screen.focus( ) == vsync && game.m_variables[ "mat_vsync" ] == 1.0f;
			screen.key( ui_key::right, false, false );
			const bool stays = game.m_variables[ "mat_vsync" ] == 1.0f && screen.focus( ) == vsync;

			if( !( toggled && stays ) )
				std::printf( "\n  toggled=%d stays=%d\n", toggled, stays );

			return toggled && stays;
		}

		// the page is one list, so Down goes on into the next sub-section; Home and End reach its ends.
		bool keys_walk_the_page( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const GameOptionsModel& model                = screen.model( );

			const auto antialias = static_cast< std::int32_t >( model.find( "mat_antialias" ) );
			screen.key( ui_key::down, false, false );
			const bool fov = screen.focus( ) == static_cast< std::int32_t >( model.find( "cl_fov" ) );
			screen.key( ui_key::down, false, false );
			const bool onward = fov && screen.focus( ) == antialias;
			screen.key( ui_key::end, false, false );
			const bool end = screen.focus( ) != antialias && screen.focus( ) >= 0;
			screen.key( ui_key::home, false, false );
			const bool home = screen.focus( ) == static_cast< std::int32_t >( option_of( model, "Resolution" ) );

			if( !( onward && end && home ) )
				std::printf( "\n  onward=%d end=%d home=%d\n", onward, end, home );

			return onward && end && home;
		}

		// Page Down and Up scroll between sub-sections, and picking one does too.
		bool keys_jump_subsections( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const auto antialias = static_cast< std::int32_t >( screen.model( ).find( "mat_antialias" ) );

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

			if( !( paged && up && picked ) )
				std::printf( "\n  paged=%d up=%d picked=%d\n", paged, up, picked );

			return paged && up && picked;
		}

		// the keyboard moves between a page's rows and changes them.
		bool test_keyboard( ) {
			game_pages_t pages;

			// install the screen.
			if( !pages.install( ) )
				return false;

			refresh_pages( pages.m_screen );

			// each subject in turn, the focus carrying on.
			const bool stepped = keys_step_display_rows( pages );
			const bool toggled = keys_toggle_switch( pages );
			const bool walked  = keys_walk_the_page( pages );
			const bool jumped  = keys_jump_subsections( pages );
			pages.m_screen.remove( );

			return stepped && toggled && walked && jumped;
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

			refresh_pages( screen );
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

		// feature row sources that do nothing, everything available.
		void apply_nothing( void*, feature_t, int, bool ) {
		}

		bool always_available( void*, feature_t ) {
			return true;
		}

		run_mode_t practice_mode( void* ) {
			return run_mode_t::practice;
		}

		// the client's rows beside Settings and the game pages, and what the row menu last bound.
		struct client_page_t {
			Ui                        m_ui;
			Config                    m_config;
			settings::FeatureSettings m_rows;
			settings::SettingsScreen  m_settings{ m_config, m_ui };
			GameOptionsScreen         m_screen;
			fake_game_t               m_game = sample_game( );
			setting_id_t              m_amount{ invalid_setting };
			setting_id_t              m_sway{ invalid_setting };
			setting_id_t              m_shadow{ invalid_setting };
			setting_id_t              m_bound{ invalid_setting };
			settings::bind_kind_t     m_kind{ };
		};

		std::uint32_t client_offers( void* context, setting_id_t setting ) {
			return static_cast< client_page_t* >( context )->m_rows.offers( setting );
		}

		// the row menu's places.
		bool client_place( void* context, setting_id_t setting, std::size_t index, char* label, std::size_t size ) {
			const auto& wired = *static_cast< client_page_t* >( context );
			return settings::place_item( wired.m_rows.places( setting ), *wired.m_config.info( setting ), index, label,
			                             size );
		}

		void client_edit_place( void* context, setting_id_t setting, std::int32_t index ) {
			static_cast< client_page_t* >( context )->m_settings.places( ).open( setting, index );
		}

		// the place editor's source.
		std::vector< settings::exception_t > client_places( void* context, setting_id_t setting ) {
			return static_cast< settings::FeatureSettings* >( context )->places( setting );
		}

		bool client_set_places( void* context, setting_id_t setting,
		                        const std::vector< settings::exception_t >& exceptions ) {
			return static_cast< settings::FeatureSettings* >( context )->set_places( setting, exceptions );
		}

		// the menu's Bind, as the client does it.
		void client_bind( void* context, setting_id_t setting, settings::bind_kind_t kind ) {
			auto& wired   = *static_cast< client_page_t* >( context );
			wired.m_bound = setting;
			wired.m_kind  = kind;

			if( settings::number_bind( kind ) )
				wired.m_settings.edit_values( setting, kind );
		}

		// an older file's rows, and a number on their page too for its value binds.
		bool load_client_rows( client_page_t& page, TempFolder& folder ) {
			auto& config = page.m_config;
			auto& rows   = page.m_rows;

			write_file( folder.file( config_file_name ),
			            "version = 2\nfeature_no_weapon_sway = 1\nsettings.only_in = "
			            "\"feature_no_viewmodel_shadow=coop\"\nfeature_no_viewmodel_shadow = 1\n" );

			settings::FeatureSettings::sources_t sources{ };
			sources.m_apply     = apply_nothing;
			sources.m_available = always_available;
			sources.m_mode      = practice_mode;

			// load and install.
			if( !config.load( folder.path( ) ) || !rows.install( config, sources ) )
				return false;

			page.m_amount = config.add( { "test_sway_amount", "client", "Portal gun", "Sway amount",
			                              "How far it sways.", setting_type_t::integer, 5.0, 0.0, 10.0, nullptr } );
			rows.rows_added( );
			page.m_sway   = config.find( "feature_no_weapon_sway" );
			page.m_shadow = config.find( "feature_no_viewmodel_shadow" );

			return true;
		}

		// the client's wiring, as core/client.cpp does it: a number's bind
		// opens the value bar, a switch's waits for its key on Controls.
		bool open_client_page( client_page_t& page ) {
			settings::RowMenu::source_t menu{ };
			menu.m_context    = &page;
			menu.m_offers     = client_offers;
			menu.m_place      = client_place;
			menu.m_edit_place = client_edit_place;
			menu.m_bind       = client_bind;

			// the editor saves to the rows.
			settings::PlaceEditor::source_t places{ };
			places.m_context    = &page.m_rows;
			places.m_places     = client_places;
			places.m_set_places = client_set_places;
			page.m_settings.places( ).set_source( places );

			// with the rows' state.
			page.m_settings.set_row_state( &settings::FeatureSettings::row_state, &page.m_rows );
			page.m_settings.set_row_menu( &settings::FeatureSettings::row_menu, &page.m_rows, menu );

			// a sample game.
			page.m_game.m_variables[ "cl_viewmodelfov" ]      = 50.0f;
			page.m_game.m_binds[ settings::key_named( "g" ) ] = settings::setting_bind( settings::bind_kind_t::toggle,
			                                                                            "feature_no_weapon_sway" );

			// install and open.
			return page.m_settings.install( ) &&
			       page.m_screen.install( page.m_game.sources( ), page.m_ui, page.m_settings ) &&
			       page.m_screen.open( page_t::video );
		}

		// the file's rows loaded, and they sit on Video's own Portal gun section.
		bool client_rows_on_video( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;
			const GameOptionsModel& model                                                             = screen.model( );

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

			if( !( loaded && placed ) )
				std::printf( "\n  loaded=%d placed=%d\n", loaded, placed );

			return loaded && placed;
		}

		// the keyboard reaches them after the page's own rows and changes them.
		bool keys_change_client_rows( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;
			const GameOptionsModel& model                                                             = screen.model( );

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

			if( !( last && focused && left && right && enter && reset ) )
				std::printf( "\n  last=%d focused=%d left=%d right=%d enter=%d reset=%d\n", last, focused, left, right,
				             enter, reset );

			return last && focused && left && right && enter && reset;
		}

		// Shift+Enter's menu adds a place, then hands the bind over.
		bool client_row_menu_works( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;

			// Shift+Enter opens its menu: Add a place opens the editor, and the place shows on the row's tag
			// once it names somewhere; Escape closes it. Bind hands over to the page that takes the key.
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
			const bool bound = bound_row == sway && kind == settings::bind_kind_t::toggle && !row_menu.showing( );

			if( !( opened && limited && reopened && bound ) )
				std::printf( "\n  opened=%d limited=%d reopened=%d bound=%d\n", opened, limited, reopened, bound );

			return opened && limited && reopened && bound;
		}

		// a right press on the number opens its menu, and a value bind the value bar.
		bool right_press_binds_values( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;
			const GameOptionsModel& model                                                             = screen.model( );
			settings::RowMenu&      row_menu = settings.menu( );

			// a right press on the number: the focus goes there and its menu
			// opens; a value bind opens Settings' value bar, Escape closes it.
			settings.press_row( amount, 1 );
			const bool pressed = screen.focus( ) == model.client_option( static_cast< std::int32_t >( amount ) ) &&
			                     row_menu.owner( ) == static_cast< std::int32_t >( amount );
			row_menu.pick( menu_item( row_menu, settings::bind_kind_label( settings::bind_kind_t::values ) ) );
			const bool values = bound_row == amount && settings.values( ).showing( );
			screen.key( ui_key::escape, false, false );
			const bool closed = !settings.values( ).showing( ) && screen.showing( );

			if( !( pressed && values && closed ) )
				std::printf( "\n  pressed=%d values=%d closed=%d\n", pressed, values, closed );

			return pressed && values && closed;
		}

		// the search finds them under Video's Portal gun and opens the row highlighted.
		bool search_finds_client_row( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;
			const GameOptionsModel& model                                                             = screen.model( );
			const std::int32_t      section = model.find_section( page_t::video, "Portal gun" );

			settings.set_query( "weapon sway" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool found = match && match->m_page == 0 && std::strcmp( match->m_label, "No weapon sway" ) == 0 &&
			                   match->m_section_index == section &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   screen.highlight( ) == model.client_option( static_cast< std::int32_t >( sway ) ) &&
			                   settings.highlight( ) == static_cast< std::int32_t >( sway );

			return found;
		}

		// the portal gun's rows are on Video as Settings' own rows. an older file's value, condition
		// and bind still load, and the rows work as on a client page: order, search, menu and binds.
		bool test_client_rows( ) {
			TempFolder    folder{ "client_rows" };
			client_page_t page;

			if( !load_client_rows( page, folder ) || !open_client_page( page ) )
				return false;

			refresh_pages( page.m_screen );

			// each subject in turn, on the one page.
			const bool shown  = client_rows_on_video( page );
			const bool keys   = keys_change_client_rows( page );
			const bool menu   = client_row_menu_works( page );
			const bool values = right_press_binds_values( page );
			const bool found  = search_finds_client_row( page );

			// remove everything.
			page.m_screen.remove( );
			page.m_rows.remove( );

			return shown && keys && menu && values && found;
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

		// the rows: the rules' range, the defaults, and the sections of the game's pages they show under.
		bool cvar_rows_declared( const Config& config ) {
			// the slow walk and fullbright rows.
			const setting_id_t slow  = config.find( CvarRows::slow_walk_setting );
			const setting_id_t speed = config.find( CvarRows::slow_speed_setting );
			const setting_id_t level = config.find( CvarRows::brightness_setting );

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

			return rows;
		}

		// slow walk sets the three speeds while on and off the game's own, then gives the player's back.
		bool slow_walk_sets_speeds( Config& config, CvarRows& cvars, cvar_game_t& game ) {
			const setting_id_t slow  = config.find( CvarRows::slow_walk_setting );
			const setting_id_t speed = config.find( CvarRows::slow_speed_setting );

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

			if( !( quiet && slowed && moved && normal && slowed2 && off ) )
				std::printf( "  quiet=%d slowed=%d moved=%d normal=%d slowed2=%d off=%d\n", quiet, slowed, moved,
				             normal, slowed2, off );

			return quiet && slowed && moved && normal && slowed2 && off;
		}

		// fullbright sets the three ambient lights and puts each back; a level start sets the rows' again.
		bool fullbright_and_level_start( Config& config, CvarRows& cvars, cvar_game_t& game ) {
			const setting_id_t slow   = config.find( CvarRows::slow_walk_setting );
			const setting_id_t bright = config.find( CvarRows::fullbright_setting );
			const setting_id_t level  = config.find( CvarRows::brightness_setting );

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

			if( !( lit && dim && dark && again ) )
				std::printf( "  lit=%d dim=%d dark=%d again=%d\n", lit, dim, dark, again );

			return lit && dim && dark && again;
		}

		// the funnel's rule, and the cvar following it.
		bool funnel_follows_rule( CvarRows& cvars, cvar_game_t& game ) {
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

			if( !( funnel_rule && funnel_off_now && funnel_on_again ) )
				std::printf( "  funnel=%d/%d/%d\n", funnel_rule, funnel_off_now, funnel_on_again );

			return funnel_rule && funnel_off_now && funnel_on_again;
		}

		// quitting gives every player's value back, so config.cfg keeps none.
		bool quit_restores_values( Config& config, CvarRows& cvars, cvar_game_t& game ) {
			config.set_toggle( config.find( CvarRows::fullbright_setting ), true );
			cvars.set_funnel_off( true );
			cvars.restore( );
			const bool quit = game.value( "cl_forwardspeed" ) == 150.0f && game.value( "cl_sidespeed" ) == 170.0f &&
			                  game.value( "mat_ambient_light_g" ) == 0.03f &&
			                  game.value( "sv_player_funnel_into_portals" ) == 1.0f;

			return quit;
		}

		bool test_cvar_rows( ) {
			TempFolder  folder{ "cvar_rows" };
			Config      config;
			cvar_game_t game;
			CvarRows    cvars;

			// install the cvar rows.
			if( !config.load( folder.path( ) ) || !cvars.install( config, game.sources( ) ) )
				return false;

			const bool rows   = cvar_rows_declared( config );
			const bool speeds = slow_walk_sets_speeds( config, cvars, game );
			const bool lights = fullbright_and_level_start( config, cvars, game );
			const bool funnel = funnel_follows_rule( cvars, game );
			const bool quit   = quit_restores_values( config, cvars, game );
			cvars.remove( );

			// say which part failed.
			if( !( rows && speeds && lights && funnel && quit ) )
				std::printf( "  rows=%d speeds=%d lights=%d funnel=%d quit=%d\n", rows, speeds, lights, funnel, quit );

			return rows && speeds && lights && funnel && quit;
		}

		// Slow walk is a key held on Controls' Movement, bound as the row's hold. the old switch's keys
		// move there, aren't listed again as setting binds, and a switch left on goes off.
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

		run_mode_t mode_of( void* context ) {
			return *static_cast< run_mode_t* >( context );
		}

		// where the player is: gameplay_conditions_free decides what follows.
		void move_player( settings::FeatureSettings& rows, bool coop, bool challenge_mode, bool practice ) {
			const settings::play_t play{ true, coop, true, false, challenge_mode, practice };
			rows.set_context( settings::possible_conditions( play ), coop ? "mp_coop_doors" : "sp_a1_intro3",
			                  settings::gameplay_conditions_free( play ) );
		}

		// whether slow walk is applied.
		bool walking( cvar_game_t& game ) {
			return game.value( "cl_forwardspeed" ) == 84.0f;
		}

		// a place acts on the map loads that leave gameplay conditions free, and no others.
		bool places_act_on_free_loads( Config& config, settings::FeatureSettings& rows, CvarRows& cvars,
		                               cvar_game_t& game ) {
			const setting_id_t slow = config.find( CvarRows::slow_walk_setting );
			const setting_id_t sp   = config.find( CvarRows::slow_speed_setting );

			// the row on, before it has a place.
			config.set_toggle( slow, true );
			rows.rows_added( );

			// on only in coop, as "Only in" had it.
			const bool limited = rows.add_only_in( slow, settings::only_in::coop ) &&
			                     rows.add_only_in( sp, settings::only_in::coop ) && rows.places( slow ).size( ) == 1;
			cvars.set_ready( );

			// at the menu no place holds; a coop map in Practice turns it on.
			const bool at_menu = !walking( game );
			move_player( rows, true, false, true );
			const bool start = at_menu && walking( game );

			// a fullgame load in a run, single player: the row stays as it was.
			move_player( rows, false, false, false );
			const bool fullgame_kept = walking( game ) && config.toggle( slow );

			// a challenge mode load, before the attempt: the place acts.
			move_player( rows, false, true, false );
			const bool cm_acts = !walking( game ) && !config.toggle( slow );

			// fullgame again in a run: the coop map doesn't turn it back on, nor does leaving.
			move_player( rows, true, false, false );
			const bool fullgame_coop = !walking( game );
			move_player( rows, false, false, false );
			const bool fullgame_sp = !walking( game );

			const bool ok = limited && start && fullgame_kept && cm_acts && fullgame_coop && fullgame_sp;
			if( !ok )
				std::printf( "  limited=%d start=%d fullgame_kept=%d cm_acts=%d coop=%d sp=%d\n", limited, start,
				             fullgame_kept, cm_acts, fullgame_coop, fullgame_sp );

			return ok;
		}

		// a key press always works, and Practice mode follows the places freely.
		bool holds_and_practice_act( settings::FeatureSettings& rows, cvar_game_t& game, setting_id_t slow ) {
			// a key press is fine: a hold turns it on, its release back.
			const bool pressed  = rows.hold( slow, settings::hold_t::on ) && walking( game );
			const bool released = rows.hold( slow, settings::hold_t::none ) && !walking( game );

			// Practice mode follows its places freely.
			move_player( rows, true, false, true );
			const bool practice_on = walking( game );
			move_player( rows, false, false, true );
			const bool practice_off = !walking( game );

			if( !( pressed && released && practice_on && practice_off ) )
				std::printf( "  pressed=%d released=%d practice=%d/%d\n", pressed, released, practice_on,
				             practice_off );

			return pressed && released && practice_on && practice_off;
		}

		// the funnel stays on in a fullgame run, and its row is locked there.
		bool funnel_stays_on_in_runs( Config& config, settings::FeatureSettings& rows, CvarRows& cvars,
		                              cvar_game_t& game, run_mode_t& mode ) {
			int funnel{ 1 };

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

			if( !( funnel_kept && funnel_practice && funnel_run && locked ) )
				std::printf( "  funnel=%d/%d/%d locked=%d\n", funnel_kept, funnel_practice, funnel_run, locked );

			return funnel_kept && funnel_practice && funnel_run && locked;
		}

		// slow walk is a held key with no row of its own, and its speed is set with nothing else on.
		bool slow_walk_is_a_held_key( Config& config, settings::FeatureSettings& rows ) {
			const setting_id_t slow = config.find( CvarRows::slow_walk_setting );
			const setting_id_t sp   = config.find( CvarRows::slow_speed_setting );
			char               note[ 160 ]{ };

			rows.set_places( slow, { } );
			rows.set_places( sp, { } );
			config.set_toggle( slow, false );
			const bool dependent = !settings::SettingsModel::listed( *config.info( slow ) ) &&
			                       settings::SettingsModel::listed( *config.info( sp ) ) &&
			                       !settings::FeatureSettings::row_state( &rows, sp, note, sizeof( note ) );

			return dependent;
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

			// rows in a given mode.
			settings::FeatureSettings::sources_t sources{ };
			sources.m_context   = &mode;
			sources.m_apply     = apply_nothing;
			sources.m_available = always_available;
			sources.m_mode      = mode_of;
			settings::FeatureSettings rows;

			// install both.
			if( !config.load( folder.path( ) ) || !cvars.install( config, game.sources( ) ) ||
			    !rows.install( config, sources ) )
				return false;

			const setting_id_t slow = config.find( CvarRows::slow_walk_setting );

			// each subject in turn.
			const bool places = places_act_on_free_loads( config, rows, cvars, game );
			const bool holds  = holds_and_practice_act( rows, game, slow );
			const bool funnel = funnel_stays_on_in_runs( config, rows, cvars, game, mode );
			const bool held   = slow_walk_is_a_held_key( config, rows );

			// remove.
			cvars.remove( );
			rows.remove( );

			// say which part failed.
			if( !( places && holds && funnel && held ) )
				std::printf( "  places=%d holds=%d funnel=%d held=%d\n", places, holds, funnel, held );

			return places && holds && funnel && held;
		}

		// where a run is: its mode, and whether it is challenge mode.
		struct run_place_t {
			run_mode_t m_mode;
			bool       m_challenge_mode;
		};

		run_mode_t place_mode( void* context ) {
			return static_cast< run_place_t* >( context )->m_mode;
		}

		bool funnel_allowed_there( void* context, feature_t which ) {
			return which == feature_t::funnel_into_portals &&
			       game_options::funnel_run_allowed( static_cast< run_place_t* >( context )->m_challenge_mode );
		}

		// the gate: Practice anywhere, a run only in challenge mode.
		bool funnel_gate_holds( ) {
			const bool gate = game_options::funnel_off( 0, run_mode_t::run, true ) &&
			                  !game_options::funnel_off( 0, run_mode_t::run, false ) &&
			                  game_options::funnel_off( 0, run_mode_t::practice, false ) &&
			                  !game_options::funnel_off( 1, run_mode_t::run, true );

			return gate;
		}

		// the row is free in a challenge mode run only, and no other practice_only row is.
		bool funnel_row_unlocks( Config& config, settings::FeatureSettings& rows, run_place_t& place ) {
			// the funnel row.
			const setting_id_t funnel = config.find( "feature_funnel_into_portals" );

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

			if( !( cm_free && fullgame_locked && others_locked ) )
				std::printf( "  cm_free=%d fullgame_locked=%d others=%d\n", cm_free, fullgame_locked, others_locked );

			return cm_free && fullgame_locked && others_locked;
		}

		// the badge: the funnel off in a run is legal, as before.
		bool funnel_off_badge_legal( ) {
			feature_values_t values{ };
			feature_flags_t  available{ };

			// every feature at its default and available,
			for( std::size_t index = 0; index < feature_count; ++index ) {
				values[ index ]    = feature_table[ index ].m_default;
				available[ index ] = true;
			}

			// and the funnel off.
			values[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ] = 0;
			const run_mode::badge_t badge = run_mode::make_badge( run_mode_t::run, values, available, false, false,
			                                                      run_mode::game_setup_t{ } );
			const bool              legal = badge.m_level == run_mode::badge_level_t::legal;

			return legal;
		}

		// the demo records it allowed in a challenge mode run, practice only elsewhere.
		bool funnel_demo_stamped( ) {
			char text[ 64 ]{ };
			demos::feature_text( text, sizeof( text ), feature_t::funnel_into_portals, { 0, true, false, true } );
			const bool stamp_cm = std::strcmp( text, "0 off allowed" ) == 0;
			demos::feature_text( text, sizeof( text ), feature_t::funnel_into_portals, { 0, true, false, false } );
			const bool stamp_fullgame = std::strcmp( text, "0 off practice_only" ) == 0;

			if( !( stamp_cm && stamp_fullgame ) )
				std::printf( "  stamp=%d/%d\n", stamp_cm, stamp_fullgame );

			return stamp_cm && stamp_fullgame;
		}

		// a challenge mode run may switch the funnel off, a fullgame run
		// keeps it on. The row unlocks only where Run mode allows it, the badge
		// stays legal, and the demo records the row as allowed there.
		bool test_funnel_in_challenge_mode_runs( ) {
			TempFolder  folder{ "funnel_cm_runs" };
			Config      config;
			run_place_t place{ run_mode_t::run, true };

			// rows by place.
			settings::FeatureSettings::sources_t sources{ };
			sources.m_context     = &place;
			sources.m_apply       = apply_nothing;
			sources.m_available   = always_available;
			sources.m_mode        = place_mode;
			sources.m_run_allowed = funnel_allowed_there;

			// the rows.
			settings::FeatureSettings rows;

			// load and install.
			if( !config.load( folder.path( ) ) || !rows.install( config, sources ) )
				return false;

			const bool gate  = funnel_gate_holds( );
			const bool row   = funnel_row_unlocks( config, rows, place );
			const bool legal = funnel_off_badge_legal( );
			const bool stamp = funnel_demo_stamped( );
			rows.remove( );

			// say which part failed.
			if( !( gate && row && legal && stamp ) )
				std::printf( "  gate=%d row=%d legal=%d stamp=%d\n", gate, row, legal, stamp );

			return gate && row && legal && stamp;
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
