#include "config.h"
#include "display.h"
#include "elements/dropdown.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "game_options_test_support.h"
#include "screen_input.h"
#include "settings/row_conditions.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "settings/settings_screen.h"
#include "tests.h"
#include "ui.h"
#include "ui_backend.h"
#include "window.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		using game_options::aspect_name;

		using game_options::option_section_t;

		using game_options::resolution_label;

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

		constexpr test_t tests[]{
		    { "game options video trial", test_video_trial },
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
		};
	}

	test_table_t game_options_tests( ) noexcept {
		return make_table( tests );
	}
}
