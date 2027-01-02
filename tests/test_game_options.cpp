#include "config.h"
#include "display.h"
#include "elements/dropdown.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "game_options/kept_options.h"
#include "game_options/option_table.h"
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
		using game_options::mismatches;
		using game_options::options_answer;
		using game_options::resolution_label;

		bool test_bind_parts( ) {
			return settings::bind_has( "+forward; +remote_view", "+remote_view" ) &&
			       settings::bind_has( " +jump ", "+jump" ) && !settings::bind_has( "+jumpscript", "+jump" ) &&
			       !settings::bind_has( "", "+jump" ) &&
			       settings::bind_without( "+forward; +remote_view", "+forward" ) == "+remote_view" &&
			       settings::bind_without( "+jump", "+jump" ).empty( ) &&
			       settings::bind_without( "a;+jump; b", "+jump" ) == "a; b";
		}

		// a row shows its sentence whole. many have none: their name says it.
		bool test_descriptions( ) {
			bool fit = true;

			for( const game_options::option_t& option : game_options::options ) {
				const std::size_t length = option.m_description ? std::strlen( option.m_description ) : 0;
				const bool        fits   = length < sizeof( option_row_t::m_description );

				if( !fits )
					std::printf( "\n  %s: %u characters\n", option.m_label, static_cast< unsigned >( length ) );

				fit = fit && fits;
			}

			return fit;
		}

		// every value shows what the game holds; an edit sends the stock
		// menu's command and the row follows it.
		bool test_values( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;
			model.refresh( );

			// the values shown.
			const bool shown = value_is( model, "Brightness", "2.2" ) && value_is( model, "FPS cap", "300" ) &&
			                   value_is( model, "Anti-aliasing", "4x MSAA" ) &&
			                   value_is( model, "Anisotropic filtering", "Custom (3)" ) &&
			                   value_is( model, "Shader detail", "Very high" ) &&
			                   value_is( model, "Master volume", "35%" ) &&
			                   value_is( model, "Mouse sensitivity", "0.42" ) && value_row( model, "Raw input" ).m_on &&
			                   !value_row( model, "Invert mouse" ).m_on && !value_row( model, "Vertical sync" ).m_on &&
			                   mismatches( bench.m_screen ) == 0;

			// a variable the game doesn't have is left out.
			const bool missing = option_of( model, "Model and texture detail" ) == GameOptionsModel::option_count( );

			// a switch sends its command and saves.
			game.m_commands.clear( );
			const std::size_t vsync = model.find( "mat_vsync" );
			const bool        video = model.toggle( vsync ) && sent( game ) == "mat_vsync 1;mat_savechanges;" &&
			                   value_row( model, "Vertical sync" ).m_on;
			game.m_commands.clear( );
			const bool audio = model.step( model.find( "volume" ), 1 ) && sent( game ) == "volume 0.4;" &&
			                   value_is( model, "Master volume", "40%" ) &&
			                   model.set_value( model.find( "volume" ), "75%" ) &&
			                   value_is( model, "Master volume", "75%" ) &&
			                   !model.set_value( model.find( "volume" ), "loud" ) &&
			                   value_is( model, "Master volume", "75%" );
			game.m_commands.clear( );
			const bool fps = model.set_value( model.find( "fps_max" ), "144" ) && sent( game ) == "fps_max 144;" &&
			                 model.step( model.find( "fps_max" ), -1 ) && value_is( model, "FPS cap", "120" ) &&
			                 model.step( model.find( "fps_max" ), 1 ) && model.step( model.find( "fps_max" ), 1 ) &&
			                 value_is( model, "FPS cap", "165" );
			const bool invert = model.toggle( model.find( "m_pitch" ) ) && value_row( model, "Invert mouse" ).m_on &&
			                    value_of( game, "m_pitch" ) < 0.0f;

			// a choice off the list goes to the first one; then it steps on.
			const bool choice = model.step( model.find( "mat_forceaniso" ), 1 ) &&
			                    value_is( model, "Anisotropic filtering", "Off" ) &&
			                    model.step( model.find( "mat_forceaniso" ), -1 ) &&
			                    value_is( model, "Anisotropic filtering", "16x" ) &&
			                    model.step( model.find( "gpu_level" ), 1 ) && value_is( model, "Shader detail", "Low" );

			// the field of view is a plain cvar: no mat_savechanges.
			game.m_commands.clear( );
			const std::size_t fov_index = model.find( "cl_fov" );
			const bool        fov       = value_is( model, "Field of view", "90" ) && model.step( fov_index, 1 ) &&
			                 sent( game ) == "cl_fov 91;" && value_is( model, "Field of view", "91" ) &&
			                 model.set_value( fov_index, "120" ) && value_of( game, "cl_fov" ) == 120.0f;
			const bool matches = mismatches( bench.m_screen ) == 0;

			// a change made elsewhere shows as a difference until the page reads again.
			game.m_variables[ "sensitivity" ] = "1.5";
			const bool differs                = mismatches( bench.m_screen ) == 1;
			model.refresh( );
			const bool again = mismatches( bench.m_screen ) == 0 && value_is( model, "Mouse sensitivity", "1.50" );

			return shown && missing && video && audio && fps && invert && choice && fov && matches && differs && again;
		}

		// a typed number past an end of its range is moved to that end
		// when the field commits, as the client's own settings do, instead
		// of being refused; text that isn't a number still changes nothing.
		bool test_typed_clamped( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;
			model.refresh( );

			// the options with ranges.
			const std::size_t volume      = model.find( "volume" );
			const std::size_t fov         = model.find( "cl_fov" );
			const std::size_t sensitivity = model.find( "sensitivity" );
			game.m_commands.clear( );
			const bool high = model.set_value( volume, "120" ) && sent( game ) == "volume 1;" &&
			                  value_is( model, "Master volume", "100%" ) && value_of( game, "volume" ) == 1.0f;
			const bool low  = model.set_value( volume, "-5%" ) && value_is( model, "Master volume", "0%" );
			const bool view = model.set_value( fov, "150" ) && value_is( model, "Field of view", "140" ) &&
			                  model.set_value( fov, "40" ) && value_is( model, "Field of view", "45" );
			const bool mouse  = model.set_value( sensitivity, "25" ) && value_is( model, "Mouse sensitivity", "20.00" );
			const bool inside = model.set_value( fov, "100" ) && value_is( model, "Field of view", "100" );
			game.m_commands.clear( );
			const bool words = !model.set_value( fov, "wide" ) && game.m_commands.empty( ) &&
			                   value_is( model, "Field of view", "100" );

			// the FPS cap is 30 to 999, never uncapped: a typed 0 is 30.
			const std::size_t     fps_max = model.find( "fps_max" );
			const settings::row_t cap_row = value_row( model, "FPS cap" );

			// the client keeps the cap, as the game forgets it.
			if( !bench.m_client.start< game_options::KeptOptions >( ) )
				return false;

			const Config&      config   = bench.m_client.config( );
			const setting_id_t kept_cap = config.find( game_options::remembered_fps_max.m_setting );
			game.m_commands.clear( );
			const bool cap = cap_row.m_minimum == 30.0f && cap_row.m_maximum == 999.0f &&
			                 model.set_value( fps_max, "0" ) && sent( game ) == "fps_max 30;" &&
			                 config.decimal( kept_cap ) == 30.0f && model.set_value( fps_max, "5000" ) &&
			                 value_is( model, "FPS cap", "999" ) && !model.step( fps_max, 1 ) &&
			                 value_is( model, "FPS cap", "999" ) && model.set_value( fps_max, "35" ) &&
			                 model.step( fps_max, -1 ) && value_is( model, "FPS cap", "30" ) &&
			                 !model.step( fps_max, -1 );

			// say which part failed.
			if( !( high && low && view && mouse && inside && words && cap ) )
				std::printf( "\n  high=%d low=%d view=%d mouse=%d inside=%d words=%d cap=%d\n", high, low, view, mouse,
				             inside, words, cap );

			return high && low && view && mouse && inside && words && cap && mismatches( bench.m_screen ) == 0;
		}

		// the display mode isn't known until it is picked; then the size and
		// the mode go out together, as mat_setvideomode takes them.
		bool test_video_mode( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;
			model.refresh( );

			// until a mode is picked Resolution is off and Display mode says Unknown.
			const bool unknown = value_is( model, "Resolution", "1920 \xC3\x97 1080 (16:9)" ) &&
			                     value_row( model, "Resolution" ).m_locked &&
			                     value_is( model, "Display mode", "Unknown" ) && !model.step( model.find( "" ), 1 );
			const std::size_t resolution = option_of( model, "Resolution" );
			const std::size_t display    = option_of( model, "Display mode" );

			// a disabled row doesn't step.
			const bool blocked = !model.step( resolution, 1 ) && game.m_commands.empty( );

			// picking a mode sends size and mode, and opens up Resolution.
			const bool picked = model.step( display, 1 ) &&
			                    sent( game ) == "mat_setvideomode 1920 1080 0 0;mat_savechanges;" &&
			                    value_is( model, "Display mode", "Exclusive fullscreen" ) &&
			                    !value_row( model, "Resolution" ).m_locked;
			game.m_commands.clear( );
			const bool larger = model.step( resolution, 1 ) &&
			                    sent( game ) == "mat_setvideomode 1920 1200 0 0;mat_savechanges;" &&
			                    value_is( model, "Resolution", "1920 \xC3\x97 1200 (16:10)" );
			game.m_commands.clear( );
			const bool borderless = model.step( display, -1 ) &&
			                        sent( game ) == "mat_setvideomode 1920 1200 1 1;mat_savechanges;" &&
			                        value_is( model, "Display mode", "Borderless fullscreen" );

			// a size that isn't offered joins the list in its place: the next is the one past it.
			game.m_video_mode = fake_video_mode_t{ 1000, 700, true, false };
			model.refresh( );
			game.m_commands.clear( );
			const bool odd = value_is( model, "Display mode", "Windowed" ) && model.step( resolution, 1 ) &&
			                 sent( game ) == "mat_setvideomode 1280 720 1 0;mat_savechanges;";

			return unknown && blocked && picked && larger && borderless && odd;
		}

		// keys bound as a player might have them.
		void bind_sample_keys( FakeGame& game ) {
			game.m_keys[ settings::key_named( "w" ) ]          = "+forward; +remote_view";
			game.m_keys[ settings::key_named( "SPACE" ) ]      = "+jump";
			game.m_keys[ settings::key_named( "MWHEELDOWN" ) ] = "+jump";
			game.m_keys[ settings::key_named( "e" ) ]          = "+use";
			game.m_keys[ settings::key_named( "1" ) ]          = "toggle developer";
		}

		// a key row shows its keys, and what else they do.
		bool key_row_shown( options_bench_t& bench ) {
			const GameOptionsModel& model = bench.m_model;

			const option_row_t* forward = row_of( model, "Move forward" );
			const bool          shown   = keys_are( model, "+jump", "Space, Wheel Down" ) &&
			                   row_of( model, "Move back" )->m_key_count == 0 && forward &&
			                   forward->m_other_count == 1 &&
			                   std::strcmp( forward->m_others[ 0 ], "W also does Remote view" ) == 0 &&
			                   row_of( model, "Remote view" )->m_other_count == 1 && mismatches( bench.m_screen ) == 0;

			return shown;
		}

		// capturing: Escape cancels, a used key is shared, a key the action has changes nothing.
		bool captured_keys_bind( FakeGame& game, GameOptionsModel& model ) {
			// capture, cancel, bind, clear.
			const std::size_t jump   = model.find( "+jump" );
			const bool        escape = model.begin_capture( jump ) && row_of( model, "Jump" )->m_capturing &&
			                    !model.capture_key( sdk::KEY_ESCAPE ) && !model.capturing( ) &&
			                    game.m_commands.empty( ) && keys_are( model, "+jump", "Space, Wheel Down" );

			// E did Use: it does both now, as one bind, and each row shows the other.
			const bool bound = model.begin_capture( jump ) && model.capture_key( settings::key_named( "e" ) ) &&
			                   sent( game ) == "bind \"e\" \"+use; +jump\";" &&
			                   keys_are( model, "+jump", "E, Space, Wheel Down" ) && keys_are( model, "+use", "E" ) &&
			                   std::strcmp( row_of( model, "Jump" )->m_others[ 0 ], "E also does Use" ) == 0 &&
			                   model.keys_of( "+jump" ) == "e, SPACE, MWHEELDOWN" &&
			                   row_of( model, "Jump" )->m_key_count == 3 &&
			                   row_of( model, "Jump" )->m_key_codes[ 1 ] == settings::key_named( "SPACE" ) &&
			                   std::strcmp( row_of( model, "Jump" )->m_key_names[ 2 ], "Wheel Down" ) == 0;
			game.m_commands.clear( );

			// a key the action has already sends nothing.
			const bool again = model.begin_capture( jump ) && model.capture_key( settings::key_named( "SPACE" ) ) &&
			                   game.m_commands.empty( ) && !model.capturing( );

			// a key that runs something off the list keeps it, and the row shows it as text.
			const bool other =
			    model.begin_capture( model.find( "+use" ) ) && model.capture_key( settings::key_named( "1" ) ) &&
			    sent( game ) == "bind \"1\" \"toggle developer; +use\";" &&
			    std::strcmp( row_of( model, "Use" )->m_others[ 0 ], "1 also does toggle developer" ) == 0 &&
			    row_of( model, "Use" )->m_other_count == 2;
			game.m_commands.clear( );

			if( !( escape && bound && again && other ) )
				std::printf( "\n  escape=%d bound=%d again=%d other=%d\n", escape, bound, again, other );

			return escape && bound && again && other;
		}

		// clearing and removing take the action off a key, not the key's other actions.
		bool keys_come_off( FakeGame& game, GameOptionsModel& model ) {
			const std::size_t jump = model.find( "+jump" );

			// clearing one action of a shared key keeps the other on it.
			const bool cleared = model.clear_key( model.find( "+forward" ) ) &&
			                     sent( game ) == "bind \"w\" \"+remote_view\";" && keys_are( model, "+forward", "" ) &&
			                     keys_are( model, "+remote_view", "W" ) &&
			                     row_of( model, "Remote view" )->m_other_count == 0;
			game.m_commands.clear( );

			// removing one key takes the action off only it; the key keeps the rest.
			const bool removed = model.remove_key( jump, settings::key_named( "e" ) ) &&
			                     sent( game ) == "bind \"e\" \"+use\";" &&
			                     keys_are( model, "+jump", "Space, Wheel Down" ) &&
			                     !model.remove_key( jump, settings::key_named( "e" ) ) &&
			                     !model.remove_key( jump, sdk::KEY_NONE );

			if( !( cleared && removed ) )
				std::printf( "\n  cleared=%d removed=%d\n", cleared, removed );

			return cleared && removed;
		}

		// reading again shows console binds, and counts keys past those shown.
		bool rereads_binds( options_bench_t& bench ) {
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;

			// the page reads the engine again when it opens: what it set, and a
			// bind made in the console since.
			game.m_keys[ settings::key_named( "q" ) ] = "+jump";
			model.refresh( );
			const bool kept = keys_are( model, "+jump", "Q, Space, Wheel Down" ) && keys_are( model, "+use", "1, E" ) &&
			                  keys_are( model, "+forward", "" ) && mismatches( bench.m_screen ) == 0;

			// more keys than the row shows one by one are still counted.
			game.m_keys[ settings::key_named( "MOUSE4" ) ] = "+jump";
			game.m_keys[ settings::key_named( "MOUSE5" ) ] = "+jump";
			model.refresh( );
			const bool many = row_of( model, "Jump" )->m_key_count == 5 &&
			                  keys_are( model, "+jump", "Q, Space, Mouse 4, Mouse 5, Wheel Down" );

			if( !( kept && many ) )
				std::printf( "\n  kept=%d many=%d\n", kept, many );

			return kept && many;
		}

		// the engine's key bindings: pressing a key binds it, Escape cancels,
		// and a key two actions share is shown.
		bool test_bindings( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;

			bind_sample_keys( game );
			model.refresh( );

			// each subject in turn, on the same binds.
			const bool shown    = key_row_shown( bench );
			const bool captured = captured_keys_bind( game, model );
			const bool removed  = keys_come_off( game, model );
			const bool reread   = rereads_binds( bench );

			// say which part failed.
			if( !( shown && captured && removed && reread ) )
				std::printf( "\n  shown=%d captured=%d removed=%d reread=%d log=%s\n", shown, captured, removed, reread,
				             sent( game ).c_str( ) );

			return shown && captured && removed && reread;
		}

		// a key's two values for a game option: there, back, and only
		// for a number; a percentage is written as its row shows it. a hold
		// takes its value while down and the other one when let go.
		bool test_switch_value( ) {
			using settings::bind_kind_t;
			options_bench_t       bench;
			FakeGame&             game  = bench.m_game;
			GameOptionsModel&     model = bench.m_model;
			settings::value_row_t row{ };
			const bool            first = model.press_value( bind_kind_t::values, { "cl_fov", 90.0, 110.0 }, true ) &&
			                   value_of( game, "cl_fov" ) == 110.0f;
			const bool second = model.press_value( bind_kind_t::values, { "cl_fov", 90.0, 110.0 }, true ) &&
			                    value_of( game, "cl_fov" ) == 90.0f &&
			                    model.press_value( bind_kind_t::values, { "cl_fov", 90.0, 110.0 }, false ) &&
			                    value_of( game, "cl_fov" ) == 90.0f;
			const bool volume = model.press_value( bind_kind_t::values, { "volume", 35.0, 70.0 }, true ) &&
			                    std::fabs( value_of( game, "volume" ) - 0.7f ) < 0.001f;
			const bool held = model.press_value( bind_kind_t::hold_second, { "cl_fov", 90.0, 110.0 }, true ) &&
			                  value_of( game, "cl_fov" ) == 110.0f &&
			                  model.press_value( bind_kind_t::hold_second, { "cl_fov", 90.0, 110.0 }, false ) &&
			                  value_of( game, "cl_fov" ) == 90.0f &&
			                  model.press_value( bind_kind_t::hold_first, { "cl_fov", 90.0, 110.0 }, true ) &&
			                  value_of( game, "cl_fov" ) == 90.0f &&
			                  model.press_value( bind_kind_t::hold_first, { "cl_fov", 90.0, 110.0 }, false ) &&
			                  value_of( game, "cl_fov" ) == 110.0f;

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

		// the width of a size that Resolution lists.
		std::int32_t choice_width( const GameOptionsModel& model, std::size_t resolution, std::size_t index ) {
			char label[ 48 ]{ };
			model.choice_label( resolution, index, label, sizeof( label ) );

			return std::atoi( label );
		}

		// Resolution lists the display's sizes, deduplicated and sorted, with
		// the current one always in; the fixed list when the display can't say.
		bool test_resolution_list( ) {
			options_bench_t   bench;
			GameOptionsModel& model = bench.m_model;

			bench.m_game.m_video_mode = fake_video_mode_t{ 1600, 1024, false, false };
			model.refresh( );

			// the fixed list, with the current size sorted in.
			const std::size_t resolution = option_of( model, "Resolution" );

			const bool fallback = model.choice_count( resolution ) == 14 && choice_width( model, resolution, 0 ) == 1280 &&
			                      choice_width( model, resolution, 13 ) == 3840 &&
			                      model.current_choice( resolution ) == 5;

			// the display's sizes, in any order and with repeats (each refresh
			// rate is its own mode), as os::display_sizes would hand them over.
			os::display_size_t sizes[ os::max_display_sizes ];
			std::size_t        count{ };
			const std::int32_t modes[][ 2 ]{ { 1920, 1080 }, { 800, 600 }, { 1920, 1080 }, { 2560, 1440 }, { 1280, 720 }, { 1024, 768 }, { 1280, 720 } };

			// collect the display's sizes.
			for( const auto& mode : modes )
				os::add_display_size( sizes, os::max_display_sizes, count, mode[ 0 ], mode[ 1 ] );

			// and give them to the model.
			model.set_display_sizes( sizes, count );
			model.refresh( );

			// the list is now the display's, with the current size in it.
			char       label[ 48 ];
			const bool display = model.choice_count( resolution ) == 6 && choice_width( model, resolution, 0 ) == 800 &&
			                     choice_width( model, resolution, 3 ) == 1600 &&
			                     choice_width( model, resolution, 5 ) == 2560 && model.current_choice( resolution ) == 3 &&
			                     model.choice_label( resolution, 4, label, sizeof( label ) ) &&
			                     std::strcmp( label, "1920 \xC3\x97 1080 (16:9)" ) == 0 &&
			                     !model.choice_label( resolution, 6, label, sizeof( label ) );

			// none read: back to the fixed list.
			model.set_display_sizes( nullptr, 0 );
			model.refresh( );
			const bool again = model.choice_count( resolution ) == 14;

			return fallback && display && again;
		}

		// a dropdown's pick runs exactly what stepping to the same entry runs.
		bool test_choose( ) {
			options_bench_t   stepped_bench;
			options_bench_t   chosen_bench;
			FakeGame&         stepped_game = stepped_bench.m_game;
			FakeGame&         chosen_game  = chosen_bench.m_game;
			GameOptionsModel& stepped      = stepped_bench.m_model;
			GameOptionsModel& chosen       = chosen_bench.m_model;
			stepped.refresh( );
			chosen.refresh( );

			// Anti-aliasing holds 4x MSAA (2): the next is 8x MSAA (3).
			const std::size_t antialias = stepped.find( "mat_antialias" );
			const bool        list      = chosen.choice_count( antialias ) == 4 && chosen.current_choice( antialias ) == 2;

			const bool same = stepped.step( antialias, 1 ) && chosen.choose( antialias, 3 ) &&
			                  sent( stepped_game ) == sent( chosen_game ) &&
			                  sent( chosen_game ) == "mat_antialias 8;mat_savechanges;" &&
			                  value_is( chosen, "Anti-aliasing", "8x MSAA" ) && !chosen.choose( antialias, 4 );

			// the display mode and the size go out together, as the arrows sent them.
			stepped_game.m_commands.clear( );
			chosen_game.m_commands.clear( );
			const std::size_t display = option_of( chosen, "Display mode" );
			const bool        unknown = chosen.current_choice( display ) == 3 &&
			                     chosen.choice_count( option_of( chosen, "Resolution" ) ) == 0;
			const bool video = stepped.step( display, 1 ) && chosen.choose( display, 0 ) &&
			                   sent( stepped_game ) == sent( chosen_game ) &&
			                   sent( chosen_game ) == "mat_setvideomode 1920 1080 0 0;mat_savechanges;";
			stepped_game.m_commands.clear( );
			chosen_game.m_commands.clear( );
			const std::size_t resolution = option_of( chosen, "Resolution" );
			const std::size_t current    = chosen.current_choice( resolution );
			const bool        sized      = stepped.step( resolution, 1 ) && chosen.choose( resolution, current + 1 ) &&
			                   sent( stepped_game ) == sent( chosen_game ) &&
			                   sent( chosen_game ) == "mat_setvideomode 1920 1200 0 0;mat_savechanges;";

			// rows that aren't choices have no list.
			const bool others = chosen.choice_count( chosen.find( "volume" ) ) == 0 &&
			                    chosen.choice_count( chosen.find( "+jump" ) ) == 0 &&
			                    !chosen.choose( chosen.find( "volume" ), 0 );

			// say which part failed.
			if( !( list && same && unknown && video && sized && others ) )
				std::printf( "\n  list=%d same=%d unknown=%d video=%d sized=%d others=%d log=%s\n", list, same, unknown,
				             video, sized, others, sent( chosen_game ).c_str( ) );

			return list && same && unknown && video && sized && others;
		}

		// installing reads nothing of the game; fill makes the rows
		// before any page opened, as the client does once the main menu shows.
		bool test_screen_fill( ) {
			options_bench_t    bench;
			GameOptionsScreen& screen = bench.m_screen;
			screen.fill( );

			if( !bench.start_pages( ) )
				return false;

			// rows come with fill.
			const bool empty = *screen.model( ).row_count( ) == 0;
			screen.fill( );
			const bool filled = *screen.model( ).row_count( ) > 0 &&
			                    value_is( screen.model( ), "Anti-aliasing", "4x MSAA" );
			screen.remove( );

			return empty && filled;
		}

		// a choice row on Settings opens the dropdown over the model: the keys
		// pick what the arrows went to.
		bool test_screen_dropdown( ) {
			options_bench_t           bench;
			FakeGame&                 game     = bench.m_game;
			settings::SettingsScreen& settings = bench.m_settings;

			if( !bench.start_pages( ) )
				return false;

			settings.show_list_page( settings::video_page );

			// the dropdown of a choice row.
			const GameOptionsModel& model     = bench.m_model;
			Dropdown&               dropdown  = settings.dropdown( );
			const auto              antialias = static_cast< std::int32_t >( game_row_id( model.find( "mat_antialias" ) ) );

			const bool listed = dropdown.open( antialias ) && dropdown.count( ) == 4 && dropdown.highlighted( ) == 2 &&
			                    std::strcmp( dropdown.label( 3 ), "8x MSAA" ) == 0;
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::enter, -1, 0 );
			const bool picked = sent( game ) == "mat_antialias 8;mat_savechanges;" &&
			                    value_is( model, "Anti-aliasing", "8x MSAA" ) && !dropdown.showing( );

			// Resolution waits for a display mode; number rows have no list.
			const auto resolution = static_cast< std::int32_t >( game_row_id( option_of( model, "Resolution" ) ) );
			const auto volume     = static_cast< std::int32_t >( game_row_id( model.find( "volume" ) ) );
			const bool closed     = !dropdown.open( resolution ) && !dropdown.open( volume );

			// leaving the page closes an open list.
			dropdown.open( antialias );
			settings.close( );
			const bool left = !dropdown.showing( );

			return listed && picked && closed && left;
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
		bool each_input_binds( FakeGame& game, GameOptionsModel& model ) {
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
				game.m_commands.clear( );
				const std::string expected = std::string( "bind \"" ) + entry.m_name + "\" \"+jump\";";
				if( !model.begin_capture( jump ) || !deliver_capture( model, entry.m_event ) ||
				    sent( game ) != expected || model.capturing( ) ) {
					std::printf( "\n  %s didn't bind: %s\n", entry.m_name, sent( game ).c_str( ) );
					every = false;
				}
			}

			return every;
		}

		// a release or a move keeps the capture waiting, and Escape cancels it.
		bool only_presses_capture( FakeGame& game, GameOptionsModel& model ) {
			const std::size_t jump = model.find( "+jump" );

			// a release or a move isn't a press: the capture keeps waiting.
			os::input_event_t release = key_event( os::key_t::space );
			release.m_kind            = os::input_kind_t::key_up;
			os::input_event_t move{ };
			move.m_kind = os::input_kind_t::mouse_move;
			game.m_commands.clear( );
			const bool waits = model.begin_capture( jump ) && !deliver_capture( model, release ) &&
			                   !deliver_capture( model, move ) && model.capturing( ) && game.m_commands.empty( );

			// escape only cancels.
			const bool cancels = !deliver_capture( model, key_event( os::key_t::escape ) ) && !model.capturing( ) &&
			                     game.m_commands.empty( );

			if( !( waits && cancels ) )
				std::printf( "\n  waits=%d cancels=%d\n", waits, cancels );

			return waits && cancels;
		}

		// a capture takes the game window's events as the UI hands them over: keys, both wheel
		// directions and five mouse buttons each bind to Jump. Escape cancels.
		bool test_capture_events( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;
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

		// its page in Settings, and the console's p2sr_options doing what the pages' rows do.
		bool test_screen( ) {
			options_bench_t           bench;
			GameOptionsScreen&        screen   = bench.m_screen;
			settings::SettingsScreen& settings = bench.m_settings;

			if( !bench.start_pages( ) )
				return false;

			// the keys' page, and the navigation beside it has the pages the values are rows of.
			screen.open( );
			const settings::SettingsModel& list  = settings.model( );
			const bool                     pages = settings.page_count( ) == 1 &&
			                   std::strcmp( settings.pages( )[ 0 ].m_label, "Keys & mouse" ) == 0 &&
			                   list.page_count( ) == 4 && std::strcmp( list.pages( )[ 0 ].m_label, "Favourites" ) == 0 &&
			                   std::strcmp( list.pages( )[ 1 ].m_label, "Video" ) == 0 &&
			                   std::strcmp( list.pages( )[ 2 ].m_label, "Audio" ) == 0 &&
			                   std::strcmp( list.pages( )[ 3 ].m_label, "General" ) == 0;

			// set, check, bind and keys say what they did.
			const char* set[]{ "p2sr_options", "set", "volume", "50" };
			const char* check[]{ "p2sr_options", "check" };
			const char* bind[]{ "p2sr_options", "bind", "+jump", "SPACE" };
			const char* keys[]{ "p2sr_options", "keys", "+jump" };
			const bool  console = options_answer( screen, 4, set ) == "set volume to 50" &&
			                     options_answer( screen, 2, check ) == "0 values differ from the game's" &&
			                     options_answer( screen, 4, bind ) == "bound SPACE to +jump" &&
			                     options_answer( screen, 3, keys ) == "+jump is on: SPACE" &&
			                     value_of( bench.m_game, "volume" ) == 0.5f;

			// remove closes.
			screen.remove( );
			const bool removed = !screen.showing( );

			if( !( pages && console && removed ) )
				std::printf( "\n  pages=%d console=%d removed=%d\n", pages, console, removed );

			return pages && console && removed;
		}

		// a new resolution or display mode is on trial until kept;
		// reverting goes back to the mode before the trial's first change.
		bool test_video_trial( ) {
			options_bench_t   bench;
			FakeGame&         game  = bench.m_game;
			GameOptionsModel& model = bench.m_model;

			game.m_video_mode = fake_video_mode_t{ 1920, 1080, false, false };
			model.refresh( );

			// two changes make one trial.
			const std::size_t resolution = option_of( model, "Resolution" );
			const std::size_t display    = option_of( model, "Display mode" );
			const bool        none       = !model.video_trial( ) && !model.revert_video( ) && !model.keep_video( );

			const bool trial = model.step( resolution, 1 ) && model.step( display, 1 ) && model.video_trial( ) &&
			                   model.trial_serial( ) == 2;

			// reverting goes back to the first mode.
			game.m_commands.clear( );
			const bool reverted = model.revert_video( ) &&
			                      sent( game ) == "mat_setvideomode 1920 1080 0 0;mat_savechanges;" &&
			                      !model.video_trial( ) &&
			                      value_is( model, "Resolution", "1920 \xC3\x97 1080 (16:9)" ) &&
			                      value_is( model, "Display mode", "Exclusive fullscreen" );

			game.m_commands.clear( );
			const bool kept = model.step( resolution, 1 ) && model.keep_video( ) && !model.video_trial( ) &&
			                  !model.revert_video( ) && sent( game ) == "mat_setvideomode 1920 1200 0 0;mat_savechanges;";

			// back to the mode before by hand ends the trial; other rows start none.
			const bool by_hand = model.step( resolution, 1 ) && model.step( resolution, -1 ) && !model.video_trial( ) &&
			                     model.step( model.find( "mat_antialias" ), 1 ) && !model.video_trial( );

			// say which part failed.
			if( !( none && trial && reverted && kept && by_hand ) )
				std::printf( "\n  none=%d trial=%d reverted=%d kept=%d by_hand=%d log=%s\n", none, trial, reverted,
				             kept, by_hand, sent( game ).c_str( ) );

			return none && trial && reverted && kept && by_hand;
		}

		constexpr test_t tests[]{
		    { "game options video trial", test_video_trial },
		    { "game options bind parts", test_bind_parts },
		    { "game options descriptions", test_descriptions },
		    { "game options values", test_values },
		    { "game options typed numbers clamped", test_typed_clamped },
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

	const add_tests_t add{ tests };
}
