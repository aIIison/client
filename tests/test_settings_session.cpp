#include "config.h"
#include "feature_table.h"
#include "screen_input.h"
#include "settings/feature_settings.h"
#include "settings/row_conditions.h"
#include "settings/session_panel.h"
#include "settings/session_rows.h"
#include "settings/settings_model.h"
#include "settings/settings_layout.h"
#include "settings/settings_screen.h"
#include "settings_test_support.h"
#include "test_support.h"
#include "run/timer.h"
#include "tests.h"
#include "ui.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace settings;

		// the file's values are the defaults, and an edit isn't saved.
		bool session_edits( fake_client_t& client, Config& config, SessionRows& session, SettingsModel& model ) {
			bool       ok        = true;
			const auto view      = config.find( "feature_trigger_view" );
			const auto slot      = config.find( "bookmark_slot" );
			const auto every     = config.find( "trigger_view_every_trigger" );
			const auto timescale = config.find( "practice_timescale" );

			// the file's values are the start's defaults.
			ok = ok && !config.toggle( view ) && client.value( feature_t::trigger_view ) == 0 &&
			     config.integer( slot ) == 1 && !config.toggle( every );
			ok = ok && session.session( view ) && session.session( slot ) && !session.session( timescale ) &&
			     session.kept( timescale ) && !session.session( config.find( "feature_cm_timer" ) );

			// an edit is read by the features at once, and the saved value stays.
			ok = ok && model.toggle( view ) && config.toggle( view ) && client.value( feature_t::trigger_view ) == 1 &&
			     config.saved( view ) == 0.0 && model.stored( view ) == 1.0 && model.set_value( slot, "5" ) &&
			     config.integer( slot ) == 5 && config.saved( slot ) == 1.0 && model.stored( slot ) == 5.0 &&
			     model.step( slot, 1.0 ) && config.integer( slot ) == 6;
			ok = ok && model.changed_from_default( view ) && model.reset( view ) && !config.toggle( view ) &&
			     client.value( feature_t::trigger_view ) == 0 && !model.changed_from_default( view );
			ok = ok && model.set_value( slot, "5" ) && !session.set( slot, 12.0 ) && session.set( slot, 3.0 ) &&
			     config.integer( slot ) == 3;

			return ok;
		}

		// a hold and an exception stand in for the row, then the session value is back.
		bool session_holds( Config& config, FeatureSettings& rows, SettingsModel& model ) {
			bool       ok    = true;
			const auto every = config.find( "trigger_view_every_trigger" );

			// a hold bind stands in for the row while the key is down, and the session value is back after.
			ok = ok && model.toggle( every ) && config.toggle( every ) && rows.hold( every, hold_t::off ) &&
			     !config.toggle( every ) && model.stored( every ) == 1.0 && rows.hold( every, hold_t::none ) &&
			     config.toggle( every );

			// so does an exception, and the row is the session's again where it doesn't hold.
			ok = ok && rows.set_places( every, one_place( only_in::coop, 0.0 ) );
			rows.set_context( in_level( true, true, false, true, false ), "mp_coop_doors" );
			ok = ok && !config.toggle( every ) && model.stored( every ) == 1.0;
			rows.set_context( in_level( false, false, false, false, false ), "sp_a1_intro3" );
			ok = ok && config.toggle( every );

			return ok;
		}

		// p2sr_feature edits the same way, a kept row is saved, the load delay takes no place.
		bool session_kept( fake_client_t& client, Config& config, SessionRows& session, FeatureSettings& rows,
		                   SettingsModel& model ) {
			bool       ok        = true;
			const auto view      = config.find( "feature_trigger_view" );
			const auto timescale = config.find( "practice_timescale" );

			// p2sr_feature edits a session row the same way.
			ok = ok && rows.set( feature_t::trigger_view, 1 ) && config.toggle( view ) && config.saved( view ) == 0.0;

			// a kept row is saved.
			ok = ok && model.set_value( timescale, "2" ) && config.saved( timescale ) == 2.0 &&
			     model.stored( timescale ) == 2.0;

			// the load delay starts at 0 whatever the file had, takes no place, and an edit is never saved.
			const auto delay = config.find( "feature_load_delay" );
			ok = ok && session.session( delay ) && config.integer( delay ) == 0 && config.variant_count( delay ) == 0 &&
			     !rows.placeable( delay ) && model.set_value( delay, "2000" ) && config.integer( delay ) == 2000 &&
			     client.value( feature_t::load_delay ) == 2000 && config.saved( delay ) == 0.0;

			return ok;
		}

		// the next start: the session rows are at their defaults, the kept one is as left.
		bool session_next_start( TempFolder& folder ) {
			const std::string text = read_text( folder.file( "settings.ini" ) );
			bool              ok   = text.find( "feature_trigger_view = 1" ) == std::string::npos &&
			          text.find( "bookmark_slot = 4" ) == std::string::npos &&
			          text.find( "bookmark_slot = 3" ) == std::string::npos &&
			          text.find( "trigger_view_every_trigger = 1" ) == std::string::npos &&
			          text.find( "practice_timescale = 2" ) != std::string::npos &&
			          text.find( "feature_load_delay" ) == std::string::npos;
			Config config;
			ok               = ok && config.load( folder.path( ) );
			const auto slot  = config.add( { "bookmark_slot", "client", "Practice", "Bookmark slot", "",
			                                 setting_type_t::integer, 1.0, 1.0, 9.0, nullptr } );
			const auto view  = config.add( { "feature_trigger_view", "client", "Triggers", "Show triggers", "",
			                                 setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const auto scale = config.add( { "practice_timescale", "client", "Practice", "Practice timescale", "",
			                                 setting_type_t::decimal, 0.5, 0.1, 10.0, nullptr } );
			ok = ok && config.integer( slot ) == 1 && !config.toggle( view ) && config.decimal( scale ) == 2.0f;

			return ok;
		}

		// a load delay value and place an earlier build saved are dropped at the start.
		bool session_load_delay_dropped( ) {
			bool ok = true;

			TempFolder older{ "session_rows_load_delay" };
			write_file( older.file( "settings.ini" ),
			            "version = 3\nfeature_load_delay = 1500\nfeature_load_delay @ coop = 900\n" );
			{
				fake_client_t   client;
				Config          saved;
				SessionRows     session( saved );
				FeatureSettings rows;
				rows.use_session( &session );
				ok               = saved.load( older.path( ) ) && rows.install( saved, client.sources( ) );
				const auto delay = saved.find( "feature_load_delay" );
				ok               = ok && saved.integer( delay ) == 0 && saved.variant_count( delay ) == 0 &&
				     rows.places( delay ).empty( );
				rows.remove( );
				saved.save( );
			}

			return ok && read_text( older.file( "settings.ini" ) ).find( "feature_load_delay" ) == std::string::npos;
		}

		// the Session settings panel's rows: an edit is never saved, so the next start has the default,
		// while a kept row is saved. holds and conditions still apply, and an older file's values don't.
		bool test_session_rows( ) {
			TempFolder folder{ "session_rows" };

			// a file from an earlier build, with values the session rows no longer read.
			write_file( folder.file( "config.ini" ), "version = 2\nfeature_trigger_view = 1\nbookmark_slot = "
			                                         "4\ntrigger_view_every_trigger = 1\nfeature_load_delay = 1500\n" );
			bool ok = true;
			{
				fake_client_t   client;
				Config          config;
				SessionRows     session( config );
				FeatureSettings rows;
				ok = config.load( folder.path( ) );
				rows.use_session( &session );
				ok = ok && rows.install( config, client.sources( ) );
				config.add( { "bookmark_slot", "client", "Practice", "Bookmark slot", "", setting_type_t::integer, 1.0,
				              1.0, 9.0, nullptr } );
				config.add( { "trigger_view_every_trigger", "client", "Triggers", "Show every map trigger", "",
				              setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
				config.add( { "practice_timescale", "client", "Practice", "Practice timescale", "",
				              setting_type_t::decimal, 0.5, 0.1, 10.0, nullptr } );
				rows.rows_added( );
				SettingsModel model( config );
				model.set_session( &session );

				// this start's edits, holds and kept rows.
				ok = ok && session_edits( client, config, session, model ) && session_holds( config, rows, model ) &&
				     session_kept( client, config, session, rows, model );
				rows.remove( );
				config.save( );
			}

			return ok && session_next_start( folder ) && session_load_delay_dropped( );
		}

		// the panel's first section is Run, with the run options.
		bool run_section_lists( const Config& config, const SessionRows& session, const SettingsModel& panel ) {
			bool                       ok = true;
			std::vector< std::string > run;

			for( std::size_t index = 0; index < *panel.row_count( ); ++index ) {
				const row_t& shown = panel.rows( )[ index ];
				if( shown.m_kind == static_cast< std::int32_t >( row_kind_t::owner ) && !run.empty( ) )
					break;

				if( shown.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) ) {
					const char* name = config.info( static_cast< setting_id_t >( shown.m_id ) )->m_name;
					run.emplace_back( name );
					ok = ok &&
					     session.kept( static_cast< setting_id_t >( shown.m_id ) ) == find_session_row( name )->m_kept;
				}
			}

			// Funnel into portals is a run option too, the panel's own and not saved.
			ok = ok && run == std::vector< std::string >{ timer::compare_setting, "feature_pb_ghost",
			                                              "feature_auto_restart", "feature_auto_demos",
			                                              "feature_viewsnaps",    "feature_funnel_into_portals" };

			return ok;
		}

		// a change from the chamber panel or the session panel shows in the other.
		bool run_options_shared( fake_client_t& client, Config& config, SessionRows& session, FeatureSettings& rows,
		                         SettingsModel& panel ) {
			bool               ok      = true;
			const setting_id_t compare = config.find( "timer_compare" );
			// one setting, two places, each with its Settings label: the Settings list keeps the row.
			const setting_id_t ghost = config.find( "feature_pb_ghost" );
			ok = ok && session.kept( ghost ) && !session.session( ghost ) && session.kept( compare ) &&
			     !session.session( compare ) &&
			     shown_section( *config.info( ghost ) ) == std::string( "Challenge mode" ) &&
			     shown_section( *config.info( compare ) ) == std::string( "Timer" );

			// the chamber panel's switch: the panel shows it, and it is saved.
			ok = ok && rows.set( feature_t::pb_ghost, 1 ) && panel.stored( ghost ) == 1.0 &&
			     config.saved( ghost ) == 1.0;

			// the panel's switch: the feature (what the chamber panel reads) follows, saved.
			ok = ok && panel.toggle( ghost ) && client.value( feature_t::pb_ghost ) == 0 &&
			     config.saved( ghost ) == 0.0;

			// the comparison: a choice row the panel changes, and the chamber panel's pick shows in it.
			ok = ok && panel.step( compare, 1.0 ) && text_is( config.text( compare ), "world_record" ) &&
			     config.set_text( compare, "personal_best" );
			panel.rebuild( );
			bool shows_pb{ };

			for( std::size_t index = 0; index < *panel.row_count( ); ++index )
				shows_pb = shows_pb || ( panel.rows( )[ index ].m_id == static_cast< std::int32_t >( compare ) &&
				                         text_is( panel.rows( )[ index ].m_value, "PB" ) );

			ok = ok && shows_pb;

			return ok;
		}

		// the panel's Run section shows the chamber panel's run options as the same saved settings,
		// so a change from either place is seen by the other.
		bool test_session_run_section( ) {
			static constexpr setting_choice_t choices[]{ { "personal_best", "PB" }, { "world_record", "WR" } };
			fake_client_t                     client;
			Config                            config;
			SessionRows                       session( config );
			FeatureSettings                   rows;
			rows.use_session( &session );
			bool           ok = rows.install( config, client.sources( ) );
			setting_info_t compare_info{
			    "timer_compare", "client", "Timer", "Compare against", "", setting_type_t::choice, 0.0, 0.0, 0.0,
			    "personal_best" };
			compare_info.m_choices      = choices;
			compare_info.m_choice_count = std::size( choices );
			config.add( compare_info );
			rows.rows_added( );

			// the session panel's rows.
			SettingsModel panel( config, true );
			panel.set_session( &session );
			ok = ok && panel.show_page( session_page_id ) && text_is( panel.sections( )[ 0 ].m_label, run_section );

			// what the section lists, then changes from either side.
			ok = ok && run_section_lists( config, session, panel ) &&
			     run_options_shared( client, config, session, rows, panel );
			rows.remove( );

			return ok;
		}

		// adds the names of a model's shown setting rows.
		void add_shown_settings( const Config& config, const SettingsModel& model, std::vector< std::string >& names ) {
			for( std::size_t row = 0; row < *model.row_count( ); ++row ) {
				if( model.rows( )[ row ].m_kind == static_cast< std::int32_t >( row_kind_t::setting ) )
					names.emplace_back(
					    config.info( static_cast< setting_id_t >( model.rows( )[ row ].m_id ) )->m_name );
			}
		}

		bool contains_name( const std::vector< std::string >& names, const char* name ) {
			return std::find( names.begin( ), names.end( ), name ) != names.end( );
		}

		// the panel's rows where the player is, read as "section:row,row|".
		std::string panel_shows( const Config& config, SettingsModel& panel, const session_where_t& where ) {
			panel.set_where( where );
			panel.rebuild( );
			std::string text;

			for( std::size_t row = 0; row < *panel.row_count( ); ++row ) {
				const row_t& shown = panel.rows( )[ row ];
				if( shown.m_kind == static_cast< std::int32_t >( row_kind_t::owner ) )
					text += std::string( text.empty( ) ? "" : "|" ) + shown.m_label + ":";
				else if( shown.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) )
					text += std::string( config.info( static_cast< setting_id_t >( shown.m_id ) )->m_name ) + ",";
			}

			return text;
		}

		// what Settings lists, the Viewsnaps page included.
		bool collect_listed( Config& config, std::vector< std::string >& names ) {
			// every setting on every page of the list.
			SettingsModel list( config );
			list.rebuild( );

			for( std::size_t page = 0; page < list.page_count( ); ++page ) {
				list.select_page( page );
				add_shown_settings( config, list, names );
			}

			// the Viewsnaps page shows its rows itself, as a page of the game's does.
			SettingsModel viewsnaps( config, true );
			const bool    ok = viewsnaps.show_page( "viewsnaps" );
			add_shown_settings( config, viewsnaps, names );

			return ok;
		}

		// the session page has every row of its table, and which of them Settings keeps.
		bool session_page_rows( Config& config, SettingsModel& panel, const std::vector< std::string >& listed ) {
			bool                       ok = panel.show_page( session_page_id );
			std::vector< std::string > session;
			std::string                outline;

			// the panel's settings, and an outline of it to print on a failure.
			for( std::size_t row = 0; row < *panel.row_count( ); ++row ) {
				const row_t& shown = panel.rows( )[ row ];
				if( shown.m_kind == static_cast< std::int32_t >( row_kind_t::owner ) )
					outline += std::string( shown.m_label ) + ":";
				else if( shown.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) ) {
					session.emplace_back( config.info( static_cast< setting_id_t >( shown.m_id ) )->m_name );
					outline += std::string( " " ) + shown.m_label + ";";
				}
			}

			// every row of the table the panel knows is on it, except ones the config doesn't have here.
			// each session row is there when its setting is.
			for( const session_row_t& row : session_rows ) {
				if( config.find( row.m_name ) != invalid_setting && !row.m_follows )
					ok = ok && contains_name( session, row.m_name ) &&
					     contains_name( listed, row.m_name ) == row.m_shared;
			}

			// guest rows are the session's only.
			ok = ok && !contains_name( listed, "guest_bookmarks" ) && contains_name( session, "guest_bookmarks" ) &&
			     !contains_name( listed, "guest_savestates" ) && contains_name( session, "guest_savestates" ) &&
			     !contains_name( listed, "feature_segment_loops" ) && contains_name( listed, "feature_auto_restart" ) &&
			     contains_name( listed, "feature_cm_timer" );
			if( !ok )
				std::printf( "\n  panel: %s\n", outline.c_str( ) );

			return ok;
		}

		// each section shows only where it applies.
		bool sections_by_context( const Config& config, SettingsModel& panel ) {
			const std::string run_solo = panel_shows( config, panel, { false, false, false, false } );
			const std::string practice = panel_shows( config, panel, { true, false, false, false } );
			const std::string hosting  = panel_shows( config, panel, { true, true, true, true } );
			const bool contexts = run_solo.find( "Run:" ) == 0 && run_solo.find( "Savestates" ) == std::string::npos &&
			                      run_solo.find( "EHM" ) == std::string::npos &&
			                      practice.find( "Savestates & bookmarks:feature_instant_restart,bookmark_slot,|" ) !=
			                          std::string::npos &&
			                      practice.find( "guest_" ) == std::string::npos &&
			                      hosting.find( "bookmark_slot,guest_bookmarks,guest_savestates," ) !=
			                          std::string::npos &&
			                      practice.rfind( "EHM:" ) != std::string::npos;

			if( !contexts )
				std::printf( "\n  run: %s\n  practice: %s\n  hosting: %s\n", run_solo.c_str( ), practice.c_str( ),
				             hosting.c_str( ) );

			return contexts;
		}

		// Auto-restart margin shows under its switch only while it is on.
		bool margin_under_switch( Config& config, SettingsModel& panel ) {
			const setting_id_t margin =
			    config.add( { "auto_restart_margin", "client", "Challenge mode", "Auto-restart margin", "",
			                  setting_type_t::decimal, 0.5, 0.0, 60.0, nullptr } );
			const bool off =
			    panel_shows( config, panel, { false, false, false, false } ).find( "auto_restart_margin" ) ==
			    std::string::npos;
			config.set_toggle( config.find( "feature_auto_restart" ), true );

			// on, it shows right under its switch.
			const bool under = panel_shows( config, panel, { false, false, false, false } )
			                       .find( "feature_auto_restart,auto_restart_margin," ) != std::string::npos;

			return margin != invalid_setting && off && under;
		}

		// the moved rows leave the Settings list for the panel's page, which
		// has the rows with their sections, in the order the panel lists them.
		bool test_session_layout( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok = rows.install( config, client.sources( ) );
			config.add( { "bookmark_slot", "client", "Practice", "Bookmark slot", "", setting_type_t::integer, 1.0, 1.0,
			              9.0, nullptr } );
			config.add( { "ehm_slot", "client", "Practice", "EHM entity slot", "", setting_type_t::integer, 0.0, 0.0,
			              8191.0, nullptr } );
			config.add( { "trigger_view_every_trigger", "client", "Triggers", "Show every map trigger", "",
			              setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			config.add( { "guest_bookmarks", "client", "Practice", "Guest bookmarks", "", setting_type_t::toggle, 1.0,
			              0.0, 1.0, nullptr } );
			config.add( { "guest_savestates", "client", "Practice", "Guest savestates", "", setting_type_t::toggle, 1.0,
			              0.0, 1.0, nullptr } );

			// what Settings lists, then the panel's page.
			std::vector< std::string > listed;
			SettingsModel              panel( config, true );
			ok = ok && collect_listed( config, listed ) && session_page_rows( config, panel, listed ) &&
			     sections_by_context( config, panel ) && margin_under_switch( config, panel );
			rows.remove( );

			return ok;
		}

		// counts the times the trigger editor opens.
		bool count_editor_open( void* context ) {
			++*static_cast< int* >( context );
			return true;
		}

		// the panel on its screen: it opens over Settings' own model, a key
		// switches the focused row for this session only, and Escape closes it.
		bool test_session_panel( ) {
			fake_client_t client;
			client.m_mode = run_mode_t::practice;
			Ui              ui;
			Config          config;
			SessionRows     session( config );
			FeatureSettings rows;
			rows.use_session( &session );
			bool           ok = rows.install( config, client.sources( ) );
			SettingsScreen screen( config, ui );
			screen.set_session( &session );
			screen.set_row_state( &FeatureSettings::row_state, &rows );

			int                     editor_opened{ };
			SessionPanel::sources_t sources{ &ui, nullptr, &screen, &editor_opened };
			sources.m_edit_triggers = count_editor_open;

			// install the screen and the panel.
			SessionPanel panel;
			ok = ok && screen.install( ) && panel.install( sources ) && !panel.showing( ) && panel.open( ) &&
			     panel.showing( ) && ui.showing( SessionPanel::screen_id );

			// the keyboard starts on the first row, the Run section's Ghost (Compare
			// against comes first where the timer adds it); Enter switches it, and
			// as a run option it is saved.
			const setting_id_t first = screen.page_model( ).focused( );
			ok = ok && first == config.find( "feature_pb_ghost" ) && screen.page_model( ).showing_focus( ) &&
			     config.info( first )->m_type == setting_type_t::toggle;
			const bool before = config.toggle( first );
			panel.key( ui_key::enter );
			ok = ok && config.toggle( first ) != before && config.saved( first ) == ( before ? 0.0 : 1.0 ) &&
			     client.value( feature_t::pb_ghost ) == ( before ? 0 : 1 );
			panel.key( ui_key::down );
			ok = ok && screen.page_model( ).focused( ) != first;
			panel.key( ui_key::up );
			panel.key( ui_key::del );
			ok = ok && config.toggle( first ) == before;

			// escape closes it.
			panel.key( ui_key::escape );
			ok = ok && !panel.showing( ) && !ui.showing( SessionPanel::screen_id );
			panel.remove( );
			rows.remove( );

			return ok;
		}

		constexpr test_t tests[]{
		    { "settings session rows", test_session_rows },
		    { "settings session layout", test_session_layout },
		    { "settings session run section", test_session_run_section },
		    { "settings session panel", test_session_panel },
		};
	}

	test_table_t settings_session_tests( ) noexcept {
		return make_table( tests );
	}
}
