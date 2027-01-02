#include "config.h"
#include "config_file.h"
#include "custom_actions/custom_actions.h"
#include "files.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "game_options_test_support.h"
#include "screen_input.h"
#include "settings/feature_settings.h"
#include "settings/row_conditions.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "settings_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the keys' picture, and the key rows the focus and the highlight are on (-1 for none).
		game_options::KeyMapScreen GameOptionsScreen::* g_key_map{ };
		std::int32_t GameOptionsScreen::* g_focus{ };
		std::int32_t GameOptionsScreen::* g_highlight{ };

		// a game option's row on the list, as its focus and highlight name it.
		setting_id_t option_row( const GameOptionsScreen& screen, const char* name ) {
			return game_row_id( screen.model( ).find( name ) );
		}

		// a game option is found on its page and section, and opening it highlights it.
		bool search_opens_game_option( options_bench_t& pages ) {
			Ui&                       ui       = pages.m_client.ui( );
			settings::SettingsScreen& settings = pages.m_settings;
			GameOptionsScreen&        screen   = pages.m_screen;

			settings.set_query( "anti-aliasing" );
			const settings::SettingsSearch&  search = settings.search( );
			const settings::search_result_t* match  = search.first_match( );
			const bool                       found  = match && std::strcmp( match->m_label, "Anti-aliasing" ) == 0 &&
			                   std::strcmp( search.results( )[ 0 ].m_label, "Video" ) == 0 &&
			                   std::strcmp( search.results( )[ 1 ].m_label, "Graphics quality" ) == 0;

			// opening the result highlights it.
			const bool opened = match && settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                    ui.showing( settings::SettingsScreen::screen_id ) &&
			                    settings.highlight( ) ==
			                        static_cast< std::int32_t >( option_row( screen, "mat_antialias" ) );

			return found && opened;
		}

		// other pages' rows are found by help text and by variable, a key on Keys & mouse; an old name finds its row.
		bool search_finds_other_pages( options_bench_t& pages ) {
			Ui&                       ui       = pages.m_client.ui( );
			settings::SettingsScreen& settings = pages.m_settings;
			GameOptionsScreen&        screen   = pages.m_screen;

			settings.set_query( "soundtrack" );
			const settings::search_result_t* music = settings.search( ).first_match( );
			const bool                       audio = music &&
			                   music->m_item == static_cast< std::int32_t >( option_row( screen, "snd_musicvolume" ) );

			settings.set_query( "fps_max" );
			const settings::search_result_t* cap      = settings.search( ).first_match( );
			const bool                       variable = cap && std::strcmp( cap->m_label, "FPS cap" ) == 0;

			settings.set_query( "portal visibility optimization" );
			const settings::search_result_t* renamed  = settings.search( ).first_match( );
			const bool                       old_name = renamed && renamed->m_item == static_cast< std::int32_t >( option_row( screen, "r_portal_use_pvs_optimization" ) );

			screen.model( ).bind( settings::key_named( "SPACE" ), "+jump" );
			screen.fill( );
			settings.set_query( "jump" );
			const auto                       action = static_cast< std::int32_t >( screen.model( ).find( "+jump" ) );
			const settings::search_result_t* jump   = settings.search( ).first_match( );
			const bool                       opened = jump && jump->m_page == 0 && jump->m_item == action &&
			                    settings.open_result( static_cast< std::size_t >( jump->m_index ) ) &&
			                    ui.showing( GameOptionsScreen::screen_id );

			// the key map goes to its key.
			const bool binds = opened && ( screen.*g_key_map ).chosen_code( ) == settings::key_named( "SPACE" );

			if( !( audio && variable && old_name && binds ) )
				std::printf( "\n  audio=%d variable=%d old_name=%d binds=%d\n", audio, variable, old_name, binds );

			return audio && variable && old_name && binds;
		}

		// a match under a folded Advanced row opens it, so its row shows.
		bool match_unfolds_advanced( options_bench_t& pages ) {
			settings::SettingsScreen& settings   = pages.m_settings;
			GameOptionsScreen&        screen     = pages.m_screen;
			const setting_id_t        screenshot = option_row( screen, "save_screenshot" );
			const settings::row_t*    folded     = row_for( settings.model( ), screenshot );
			const bool                before     = folded && folded->m_folded;

			settings.set_query( "screenshots with saves" );
			const settings::search_result_t* match = settings.search( ).first_match( );

			const bool opened = match && settings.open_result( static_cast< std::size_t >( match->m_index ) );

			const settings::row_t* shown = row_for( settings.model( ), screenshot );

			return before && opened && shown && !shown->m_folded;
		}

		// picking a sub-section or leaving the page ends a search.
		bool leaving_ends_search( options_bench_t& pages ) {
			settings::SettingsScreen& settings = pages.m_settings;
			GameOptionsScreen&        screen   = pages.m_screen;

			screen.open( );
			settings.set_query( "jump" );
			screen.select_section( GameOptionsScreen::first_settings_section );
			const bool picked = !settings.search( ).searching( );
			settings.set_query( "jump" );
			screen.close( );
			const bool left = !settings.search( ).searching( );

			return picked && left;
		}

		// Settings' search finds the game's own options: a match opens its page at its sub-section with the row
		// highlighted.
		bool test_settings_search( ) {
			options_bench_t pages;
			if( !pages.start_pages( ) || !pages.m_settings.open( ) ||
			    !pages.m_settings.show_list_page( settings::video_page ) )
				return false;

			const bool unfolded = match_unfolds_advanced( pages );
			const bool opened   = search_opens_game_option( pages );
			const bool others   = search_finds_other_pages( pages );
			const bool ended    = leaving_ends_search( pages );

			if( !( unfolded && opened && others && ended ) )
				std::printf( "\n  unfolded=%d opened=%d others=%d ended=%d\n", unfolded, opened, others, ended );

			return unfolded && opened && others && ended;
		}

		// opens the first match of a search, as its Enter does.
		bool open_match( settings::SettingsScreen& settings, const char* query ) {
			settings.set_query( query );
			const settings::search_result_t* match = settings.search( ).first_match( );

			return match && settings.open_result( static_cast< std::size_t >( match->m_index ) );
		}

		// on the list the arrows go on from the row a search opened, Left steps it at once, and after a press on another
		// row they go on from that one.
		bool keys_follow_list_match( options_bench_t& pages ) {
			settings::SettingsScreen&      settings = pages.m_settings;
			FakeGame&                      game     = pages.m_game;
			GameOptionsScreen&             screen   = pages.m_screen;
			const settings::SettingsModel& model    = settings.model( );

			const bool opened = open_match( settings, "fps_max" );
			settings.key( ui_key::down );
			const bool next = model.focused( ) == option_row( screen, "cl_fov" ) && settings.highlight( ) == -1;
			settings.key( ui_key::up );
			const bool back = model.focused( ) == option_row( screen, "fps_max" );

			const bool scale = open_match( settings, "render scale" );
			settings.key( ui_key::left );
			const bool stepped = std::fabs( value_of( game, "mat_viewportscale" ) - 0.95f ) < 1e-6f;

			const bool again = open_match( settings, "fps_max" );
			settings.press_row( option_row( screen, "display_mode" ), 0 );
			settings.key( ui_key::down );
			const bool pressed = model.focused( ) == option_row( screen, "resolution" ) && model.showing_focus( );

			const bool all = opened && next && back && scale && stepped && again && pressed;
			if( !all )
				std::printf( "\n  opened=%d next=%d back=%d scale=%d stepped=%d again=%d pressed=%d\n", opened, next, back,
				             scale, stepped, again, pressed );

			return all;
		}

		// on Keys & mouse too: from one of Settings' own rows, and from a key row. down and back up ends on the match.
		bool keys_follow_page_match( options_bench_t& pages ) {
			settings::SettingsScreen&      settings = pages.m_settings;
			GameOptionsScreen&             screen   = pages.m_screen;
			const settings::SettingsModel& rows     = settings.page_model( );

			const bool own = open_match( settings, "m_rawinput" );
			screen.key( ui_key::down, false, false );
			const bool own_next = rows.focused( ) == option_row( screen, "m_pitch" ) && settings.highlight( ) == -1;
			screen.key( ui_key::up, false, false );
			const bool own_back = rows.focused( ) == option_row( screen, "m_rawinput" );

			// the keys as a list, not the picture.
			screen.show_map( false );
			const auto jump = static_cast< std::int32_t >( screen.model( ).find( "+jump" ) );
			const bool key  = open_match( settings, "jump" ) && screen.*g_highlight == jump;
			screen.key( ui_key::down, false, false );
			const bool onward = screen.*g_focus >= 0 && screen.*g_focus != jump && screen.*g_highlight == -1;
			screen.key( ui_key::up, false, false );
			const bool key_back = screen.*g_focus == jump;

			const bool all = own && own_next && own_back && key && onward && key_back;
			if( !all )
				std::printf( "\n  own=%d own_next=%d own_back=%d key=%d onward=%d key_back=%d\n", own, own_next, own_back,
				             key, onward, key_back );

			return all;
		}

		// the keys go on from the row a search opened.
		bool test_keys_after_search( ) {
			options_bench_t pages;
			if( !pages.start_pages( ) || !pages.m_settings.open( ) )
				return false;

			pages.m_screen.fill( );
			const bool list = keys_follow_list_match( pages );
			const bool page = keys_follow_page_match( pages );

			return list && page;
		}

		// arrows step Video's Display rows, and Delete resets one.
		bool keys_step_display_rows( options_bench_t& pages ) {
			settings::SettingsScreen& settings = pages.m_settings;
			FakeGame&                 game     = pages.m_game;
			GameOptionsScreen&        screen   = pages.m_screen;

			// Video's Display: Display mode, picked from the start, then Resolution and Render scale.
			const bool first = settings.model( ).focused( ) == option_row( screen, "display_mode" );
			settings.key( ui_key::down );
			settings.key( ui_key::down );
			settings.key( ui_key::left );
			const bool stepped = settings.model( ).focused( ) == option_row( screen, "mat_viewportscale" ) &&
			                     std::fabs( value_of( game, "mat_viewportscale" ) - 0.95f ) < 1e-6f;
			settings.key( ui_key::del );
			const bool reset = value_of( game, "mat_viewportscale" ) == 1.0f;

			if( !( first && stepped && reset ) )
				std::printf( "\n  first=%d stepped=%d reset=%d\n", first, stepped, reset );

			return first && stepped && reset;
		}

		// space toggles a switch row, and Right leaves it on.
		bool keys_toggle_switch( options_bench_t& pages ) {
			settings::SettingsScreen& settings = pages.m_settings;
			FakeGame&                 game     = pages.m_game;
			GameOptionsScreen&        screen   = pages.m_screen;
			const setting_id_t        vsync    = option_row( screen, "mat_vsync" );

			settings.key( ui_key::down );
			settings.key( ui_key::space );
			const bool toggled = settings.model( ).focused( ) == vsync && value_of( game, "mat_vsync" ) == 1.0f;
			settings.key( ui_key::right );
			const bool stays = settings.model( ).focused( ) == vsync && value_of( game, "mat_vsync" ) == 1.0f;

			if( !( toggled && stays ) )
				std::printf( "\n  toggled=%d stays=%d\n", toggled, stays );

			return toggled && stays;
		}

		// the page is one list, so Down goes on into the next sub-section; Home and End reach its ends, where Enter
		// opens the Advanced row.
		bool keys_walk_the_page( options_bench_t& pages ) {
			settings::SettingsScreen& settings = pages.m_settings;
			GameOptionsScreen&        screen   = pages.m_screen;

			// past Display's last rows.
			const setting_id_t fps_max = option_row( screen, "fps_max" );
			for( std::size_t presses = 0; presses < 5 && settings.model( ).focused( ) != fps_max; ++presses )
				settings.key( ui_key::down );

			const bool cap = settings.model( ).focused( ) == fps_max;
			settings.key( ui_key::down );
			const bool onward = cap && settings.model( ).focused( ) == option_row( screen, "cl_fov" );
			settings.key( ui_key::end );
			const bool end = settings::fold_row( settings.model( ).focused( ) );
			settings.key( ui_key::enter );
			settings.key( ui_key::end );
			const bool unfolded = settings.model( ).focused( ) == option_row( screen, "save_screenshot" );
			settings.key( ui_key::home );
			const bool home = settings.model( ).focused( ) == option_row( screen, "display_mode" );

			if( !( onward && end && unfolded && home ) )
				std::printf( "\n  onward=%d end=%d unfolded=%d home=%d\n", onward, end, unfolded, home );

			return onward && end && unfolded && home;
		}

		// Page Down and Up scroll between sub-sections, the focus on the first row there.
		bool keys_jump_subsections( options_bench_t& pages ) {
			settings::SettingsScreen&      settings = pages.m_settings;
			GameOptionsScreen&             screen   = pages.m_screen;
			const settings::SettingsModel& model    = settings.model( );

			settings.key( ui_key::page_down );
			const std::int32_t serial = model.jump_serial( );

			const bool paged = model.selected( ) == 1 && model.jump_section( ) == 1 && !model.jump_instant( ) &&
			                   model.focused( ) == option_row( screen, "fps_max" );
			settings.key( ui_key::page_up );
			const bool up = model.selected( ) == 0 && model.jump_serial( ) == serial + 1;

			if( !( paged && up ) )
				std::printf( "\n  paged=%d up=%d\n", paged, up );

			return paged && up;
		}

		// the keyboard moves between the game's options on the list and changes them.
		bool test_keyboard( ) {
			options_bench_t pages;
			if( !pages.start_pages( ) || !pages.m_settings.open( ) ||
			    !pages.m_settings.show_list_page( settings::video_page ) )
				return false;

			// each subject in turn, the focus carrying on.
			const bool stepped = keys_step_display_rows( pages );
			const bool toggled = keys_toggle_switch( pages );
			const bool walked  = keys_walk_the_page( pages );
			const bool jumped  = keys_jump_subsections( pages );

			return stepped && toggled && walked && jumped;
		}

		// on Keys & mouse the focus goes from the keys on to Settings' own rows and back.
		bool test_keys_page_focus( ) {
			options_bench_t pages;
			if( !pages.start_pages( ) || !pages.m_screen.open( ) )
				return false;

			pages.m_screen.fill( );
			settings::SettingsScreen&      settings = pages.m_settings;
			FakeGame&                      game     = pages.m_game;
			GameOptionsScreen&             screen   = pages.m_screen;
			const settings::SettingsModel& rows     = settings.page_model( );

			// the key map as a list.
			screen.show_map( false );
			screen.key( ui_key::home, false, false );
			const bool keys = screen.*g_focus >= 0 && rows.focused( ) == invalid_setting;

			// Page Down: the mouse's rows, and Left steps the first.
			screen.key( ui_key::page_down, false, false );
			const bool mouse = screen.*g_focus == -1 && rows.focused( ) == option_row( screen, "sensitivity" );
			screen.key( ui_key::right, false, false );
			const bool stepped = value_of( game, "sensitivity" ) > 0.42f;

			// Up leaves them for the last key row.
			screen.key( ui_key::up, false, false );
			const bool back = screen.*g_focus >= 0 && rows.focused( ) == invalid_setting;

			if( !( keys && mouse && stepped && back ) )
				std::printf( "\n  keys=%d mouse=%d stepped=%d back=%d\n", keys, mouse, stepped, back );

			return keys && mouse && stepped && back;
		}

		// an action deleted on its own section is gone from the key it had when the key map shows again.
		bool test_deleted_action( ) {
			options_bench_t                pages;
			custom_actions::CustomActions& actions = pages.m_client.get< custom_actions::CustomActions >( );

			// an action with a key of its own in coop.
			const std::uint32_t action = actions.add( "Mine" );
			actions.set_condition( action, settings::only_in::coop );
			actions.add_key( action, settings::key_named( "k" ) );

			GameOptionsScreen& screen = pages.m_screen;
			if( !pages.start_pages( ) || !screen.open( ) )
				return false;

			( screen.*g_key_map ).select_key( settings::key_named( "k" ) );
			const bool there = ( screen.*g_key_map ).*g_job_count == 1;

			// deleted while the custom actions show, then back to the keys.
			screen.select_section( GameOptionsScreen::first_settings_section );
			actions.erase( action );
			screen.select_section( 0 );

			const bool gone = ( screen.*g_key_map ).*g_job_count == 0;

			return there && gone;
		}

		// the game runs a bind only in its next frame: the picture shows it at once, a second edit builds on it, and
		// Undo takes both back.
		bool test_late_binds( ) {
			options_bench_t    pages;
			GameOptionsScreen& screen = pages.m_screen;
			if( !pages.start_pages( ) || !screen.open( ) )
				return false;

			game_options::KeyMapScreen& map  = screen.*g_key_map;
			const std::int32_t          code = settings::key_named( "k" );

			const auto shown = [ &map ]( ) { return std::string{ ( map.*g_keys )[ map.chosen( ) ].m_job }; };

			map.select_key( code );
			const std::string before    = shown( );
			const std::string bound     = pages.m_game.m_keys[ code ];
			pages.m_game.m_runs_at_once = false;

			// one action, then another beside it.
			map.click_action( 0 );
			const std::string one = shown( );
			map.act( game_options::map_control::add );
			map.click_action( 1 );
			const bool both = map.*g_job_count == 2 && one != before;

			// Undo, before the game ran any of it.
			screen.key( ui_key::z, false, true );
			const bool undone = shown( ) == one && map.*g_job_count == 1;
			screen.key( ui_key::z, false, true );
			const bool start = shown( ) == before;

			// once it did, it has what the map says.
			pages.m_game.run_commands( );
			const bool same = pages.m_game.m_keys[ code ] == bound;

			if( !( both && undone && start && same ) )
				std::printf( "\n  both=%d undone=%d start=%d same=%d\n", both, undone, start, same );

			return both && undone && start && same;
		}

		// Restore defaults that changes a value but no key is an edit of its own: Undo leaves the key edit before it.
		bool test_restore_undo( ) {
			options_bench_t    pages;
			GameOptionsScreen& screen = pages.m_screen;
			if( !pages.start_pages( ) || !screen.open( ) )
				return false;

			// every row at its default, the keys by an edit.
			GameOptionsModel& model = screen.model( );
			model.bind( settings::key_named( "l" ), "+jump" );
			screen.on_restore( );
			const std::string edit = model.undo_text( );
			const std::string jump = model.keys_of( "+jump" );

			model.set_value( model.find( "sensitivity" ), "7" );
			pages.m_settings.show_page_rows( "controls" );
			screen.on_restore( );
			const bool restored = value_of( pages.m_game, "sensitivity" ) != 7.0f;

			// its Undo, then the keys' own.
			screen.key( ui_key::z, false, true );
			const bool value = value_of( pages.m_game, "sensitivity" ) == 7.0f;
			const bool kept  = model.keys_of( "+jump" ) == jump && edit == model.undo_text( );

			screen.key( ui_key::z, false, true );
			const bool keys = model.keys_of( "+jump" ) != jump;

			if( !( restored && value && kept && keys ) )
				std::printf( "\n  restored=%d value=%d kept=%d keys=%d\n", restored, value, kept, keys );

			return restored && value && kept && keys;
		}

		// a row menu's entry by its label; max_items for none.
		std::size_t menu_item( const settings::RowMenu& menu, const char* label ) {
			for( std::size_t index = 0; index < menu.count( ); ++index ) {
				if( !menu.items( )[ index ].m_heading && std::strcmp( menu.items( )[ index ].m_label, label ) == 0 )
					return index;
			}

			return settings::RowMenu::max_items;
		}

		run_mode_t practice_mode( void* ) {
			return run_mode_t::practice;
		}

		// the client's rows beside the game's, and what the row menu last bound.
		struct client_page_t {
			options_bench_t           m_bench;
			Ui&                       m_ui{ m_bench.m_client.ui( ) };
			Config&                   m_config{ m_bench.m_client.config( ) };
			settings::FeatureSettings m_rows;
			settings::SettingsScreen& m_settings{ m_bench.m_settings };
			GameOptionsScreen&        m_screen{ m_bench.m_screen };
			setting_id_t              m_amount{ invalid_setting };
			setting_id_t              m_sway{ invalid_setting };
			setting_id_t              m_shadow{ invalid_setting };
			setting_id_t              m_bound{ invalid_setting };
			settings::bind_kind_t     m_kind{ };
		};

		std::uint32_t client_offers( void* context, setting_id_t setting ) {
			return static_cast< client_page_t* >( context )->m_settings.model( ).offers( setting );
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

			page.m_amount = config.add( { "test_sway_amount", "client", "View", "Sway amount", "How far it sways.",
			                              setting_type_t::integer, 5.0, 0.0, 10.0, nullptr } );
			rows.rows_added( );
			page.m_sway   = config.find( "feature_no_weapon_sway" );
			page.m_shadow = config.find( "feature_no_viewmodel_shadow" );

			return true;
		}

		// the client's wiring, as core/client.cpp does it: a number's bind
		// opens the value bar, a switch's waits for its key on Keys & mouse.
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
			page.m_settings.set_row_state( member_callback< &settings::FeatureSettings::row_state >, &page.m_rows );
			page.m_settings.set_row_menu( member_callback< &settings::FeatureSettings::row_menu >, &page.m_rows, menu );

			// a sample game.
			FakeGame& game                            = page.m_bench.m_game;
			game.m_variables[ "cl_viewmodelfov" ]     = "50";
			game.m_keys[ settings::key_named( "g" ) ] = settings::setting_bind( settings::bind_kind_t::toggle,
			                                                                    "feature_no_weapon_sway" );

			// install and open.
			return page.m_bench.start_pages( ) && page.m_settings.open( ) && page.m_settings.show_list_page( settings::video_page );
		}

		// a row's place on the page shown; the row count for none.
		std::size_t place_of( const settings::SettingsModel& model, setting_id_t setting ) {
			const settings::row_t* row = row_for( model, setting );
			return row ? static_cast< std::size_t >( row - model.rows( ) ) : *model.row_count( );
		}

		// the file's rows loaded, and they sit on Video among the game's own.
		bool client_rows_on_video( client_page_t& page ) {
			auto& [ bench, ui, config, rows, settings, screen, amount, sway, shadow, bound_row, kind ] = page;

			const settings::SettingsModel& model = settings.model( );

			const settings::row_t* sway_row   = row_for( model, sway );
			const settings::row_t* shadow_row = row_for( model, shadow );
			const std::string      bind       = settings::setting_bind( settings::bind_kind_t::toggle, "feature_no_weapon_sway" );

			const bool loaded = sway_row && sway_row->m_on && shadow_row && !shadow_row->m_on &&
			                    std::strcmp( shadow_row->m_tag, "Coop: On" ) == 0 &&
			                    rows.places( shadow ).size( ) == 1 &&
			                    screen.model( ).find( bind.c_str( ) ) >= GameOptionsModel::setting_bind_base;

			// right after the game's portal gun field of view; the shadow under Graphics quality's Advanced row.
			const std::size_t fov    = place_of( model, option_row( screen, "cl_viewmodelfov" ) );
			const bool        placed = fov < *model.row_count( ) && place_of( model, sway ) == fov + 1 && shadow_row &&
			                    shadow_row->m_folded;

			if( !( loaded && placed ) )
				std::printf( "\n  loaded=%d placed=%d\n", loaded, placed );

			return loaded && placed;
		}

		// the keyboard goes from the game's rows on to them and changes them.
		bool keys_change_client_rows( client_page_t& page ) {
			auto& [ bench, ui, config, rows, settings, screen, amount, sway, shadow, bound_row, kind ] = page;

			const settings::SettingsModel& model = settings.model( );

			settings.press_row( option_row( screen, "cl_viewmodelfov" ), 0 );
			settings.key( ui_key::down );

			// the focus reaches the row.
			const bool focused = model.focused( ) == sway && model.showing_focus( );
			settings.key( ui_key::left );
			const bool left = !config.toggle( sway );
			settings.key( ui_key::right );
			const bool right = config.toggle( sway );
			settings.key( ui_key::enter );
			const bool enter = !config.toggle( sway );
			settings.key( ui_key::enter );
			settings.key( ui_key::del );
			const bool reset = !config.toggle( sway ) && row_for( model, sway ) && !row_for( model, sway )->m_on;

			if( !( focused && left && right && enter && reset ) )
				std::printf( "\n  focused=%d left=%d right=%d enter=%d reset=%d\n", focused, left, right, enter,
				             reset );

			return focused && left && right && enter && reset;
		}

		// Shift+Enter's menu adds a place, then hands the bind over.
		bool client_row_menu_works( client_page_t& page ) {
			auto& [ bench, ui, config, rows, settings, screen, amount, sway, shadow, bound_row, kind ] = page;

			// Shift+Enter opens its menu: Add a place opens the editor, and the place shows on the row's tag
			// once it names somewhere; Escape closes it. Bind hands over to the page that takes the key.
			settings.key( ui_key::enter, true );
			settings::RowMenu& row_menu = settings.menu( );
			const bool         opened   = row_menu.showing( ) && row_menu.owner( ) == static_cast< std::int32_t >( sway );
			row_menu.pick( menu_item( row_menu, "Add a place\xE2\x80\xA6" ) );
			settings.places( ).flip( 1 );
			const bool limited = settings.places( ).showing( ) && rows.places( sway ).size( ) == 1 &&
			                     row_for( settings.model( ), sway ) &&
			                     std::strcmp( row_for( settings.model( ), sway )->m_tag, "Coop: On" ) == 0;
			settings.key( ui_key::escape );
			settings.key( ui_key::enter, true );
			const bool reopened = !settings.places( ).showing( ) && row_menu.showing( );
			row_menu.pick( menu_item( row_menu, settings::bind_kind_label( settings::bind_kind_t::toggle ) ) );
			const bool bound = bound_row == sway && kind == settings::bind_kind_t::toggle && !row_menu.showing( );

			if( !( opened && limited && reopened && bound ) )
				std::printf( "\n  opened=%d limited=%d reopened=%d bound=%d\n", opened, limited, reopened, bound );

			return opened && limited && reopened && bound;
		}

		// a right press on a number opens its menu, a left one doesn't; a value bind opens the value bar, and Escape
		// closes it.
		bool right_press_binds_values( client_page_t& page, setting_id_t number ) {
			settings::SettingsScreen& settings = page.m_settings;
			settings::RowMenu&        row_menu = settings.menu( );

			settings.press_row( number, 0 );
			const bool left = settings.model( ).focused( ) == number && !row_menu.showing( );
			settings.press_row( number, 1 );
			const bool right = row_menu.owner( ) == static_cast< std::int32_t >( number );

			row_menu.pick( menu_item( row_menu, settings::bind_kind_label( settings::bind_kind_t::values ) ) );
			const bool values = page.m_bound == number && settings.values( ).showing( );
			settings.key( ui_key::escape );
			const bool closed = !settings.values( ).showing( ) &&
			                    page.m_ui.showing( settings::SettingsScreen::screen_id );

			if( !( left && right && values && closed ) )
				std::printf( "\n  left=%d right=%d values=%d closed=%d\n", left, right, values, closed );

			return left && right && values && closed;
		}

		// the search finds them and opens the row highlighted.
		bool search_finds_client_row( client_page_t& page ) {
			auto& [ bench, ui, config, rows, settings, screen, amount, sway, shadow, bound_row, kind ] = page;

			settings.set_query( "weapon sway" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool                       found = match && std::strcmp( match->m_label, "No weapon sway" ) == 0 &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   settings.highlight( ) == static_cast< std::int32_t >( sway );

			return found;
		}

		// the client's rows on Video, among the game's own. an older file's value, condition and bind still load,
		// and the rows work as the others do: order, search, menu and binds.
		bool test_client_rows( ) {
			TempFolder    folder{ "client_rows" };
			client_page_t page;

			if( !load_client_rows( page, folder ) || !open_client_page( page ) )
				return false;

			// each subject in turn, on the one page.
			const bool shown  = client_rows_on_video( page );
			const bool keys   = keys_change_client_rows( page );
			const bool menu   = client_row_menu_works( page );
			const bool values = right_press_binds_values( page, page.m_amount );
			const bool option = right_press_binds_values( page, option_row( page.m_screen, "cl_viewmodelfov" ) );
			const bool found  = search_finds_client_row( page );

			// remove everything.
			page.m_bench.m_client.stop( );
			page.m_rows.remove( );

			return shown && keys && menu && values && option && found;
		}

		constexpr test_t tests[]{
		    { "game options keyboard", test_keyboard },
		    { "game options keys page focus", test_keys_page_focus },
		    { "game options keys after search", test_keys_after_search },
		    { "game options deleted custom action", test_deleted_action },
		    { "game options late binds", test_late_binds },
		    { "game options undo restored defaults", test_restore_undo },
		    { "game options client rows on video", test_client_rows },
		    { "game options in settings search", test_settings_search },
		};
	}

	template struct private_member_t< g_key_map, &GameOptionsScreen::m_key_map >;
	template struct private_member_t< g_focus, &GameOptionsScreen::m_focus >;
	template struct private_member_t< g_highlight, &GameOptionsScreen::m_highlight >;

	const add_tests_t add{ tests };
}
