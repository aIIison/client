#include "client.h"
#include "config.h"
#include "feature_table.h"
#include "loading/load_delay.h"
#include "run/ghost.h"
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
#include "triggers/trigger_tools.h"
#include "ui.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace settings;

		// the file's values are the defaults, and an edit isn't saved.
		bool session_edits( fake_client_t& client, Config& config, SessionRows& session, SettingsModel& model ) {
			const auto view      = config.find( "feature_trigger_view" );
			const auto slot      = config.find( "bookmark_slot" );
			const auto every     = config.find( "trigger_view_every_trigger" );
			const auto timescale = config.find( "practice_timescale" );

			// the file's values are the start's defaults.
			if( !( !config.toggle( view ) && client.value( triggers::TriggerView::which( ) ) == 0 &&
			       config.integer( slot ) == 1 && !config.toggle( every ) ) )
				return false;

			if( !( session.session( view ) && session.session( slot ) && !session.session( timescale ) &&
			       session.kept( timescale ) && !session.session( config.find( "feature_stock_cm_timer" ) ) ) )
				return false;

			// an edit is read by the features at once, and the saved value stays.
			if( !( model.toggle( view ) && config.toggle( view ) && client.value( triggers::TriggerView::which( ) ) == 1 &&
			       config.saved( view ) == 0.0 && model.stored( view ) == 1.0 && model.set_value( slot, "5" ) &&
			       config.integer( slot ) == 5 && config.saved( slot ) == 1.0 && model.stored( slot ) == 5.0 &&
			       model.step( slot, 1.0 ) && config.integer( slot ) == 6 ) )
				return false;

			if( !( model.changed_from_default( view ) && model.reset( view ) && !config.toggle( view ) &&
			       client.value( triggers::TriggerView::which( ) ) == 0 && !model.changed_from_default( view ) ) )
				return false;

			if( !( model.set_value( slot, "5" ) && !session.set( slot, 12.0 ) && session.set( slot, 3.0 ) &&
			       config.integer( slot ) == 3 ) )
				return false;

			return true;
		}

		// a hold and an exception stand in for the row, then the session value is back.
		bool session_holds( Config& config, FeatureSettings& rows, SettingsModel& model ) {
			const auto every = config.find( "trigger_view_every_trigger" );

			// a hold bind stands in for the row while the key is down, and the session value is back after.
			if( !( model.toggle( every ) && config.toggle( every ) && rows.hold( every, hold_t::off ) &&
			       !config.toggle( every ) && model.stored( every ) == 1.0 && rows.hold( every, hold_t::none ) &&
			       config.toggle( every ) ) )
				return false;

			// so does an exception, and the row is the session's again where it doesn't hold.
			if( !rows.set_places( every, one_place( only_in::coop, 0.0 ) ) )
				return false;

			rows.set_context( in_level( true, true, false, true, false ), "mp_coop_doors" );
			if( !( !config.toggle( every ) && model.stored( every ) == 1.0 ) )
				return false;

			rows.set_context( in_level( false, false, false, false, false ), "sp_a1_intro3" );
			if( !config.toggle( every ) )
				return false;

			return true;
		}

		// p2sr_feature edits the same way, a kept row is saved, the load delay takes no place.
		bool session_kept( fake_client_t& client, Config& config, SessionRows& session, FeatureSettings& rows,
		                   SettingsModel& model ) {
			const auto view      = config.find( "feature_trigger_view" );
			const auto timescale = config.find( "practice_timescale" );

			// p2sr_feature edits a session row the same way.
			if( !( rows.set( triggers::TriggerView::which( ), 1 ) && config.toggle( view ) && config.saved( view ) == 0.0 ) )
				return false;

			// a kept row is saved.
			if( !( model.set_value( timescale, "2" ) && config.saved( timescale ) == 2.0 &&
			       model.stored( timescale ) == 2.0 ) )
				return false;

			// the load delay starts at 0 whatever the file had, takes no place, and an edit is never saved.
			const auto delay = config.find( "feature_load_delay" );

			if( !( session.session( delay ) && config.integer( delay ) == 0 && config.variant_count( delay ) == 0 &&
			       !rows.placeable( delay ) && model.set_value( delay, "2000" ) && config.integer( delay ) == 2000 &&
			       client.value( LoadDelay::which( ) ) == 2000 && config.saved( delay ) == 0.0 ) )
				return false;

			return true;
		}

		// the next start: the session rows are at their defaults, the kept one is as left.
		bool session_next_start( TempFolder& folder ) {
			const std::string text = read_text( folder.file( "settings.ini" ) );
			if( !( text.find( "feature_trigger_view = 1" ) == std::string::npos &&
			       text.find( "bookmark_slot = 4" ) == std::string::npos &&
			       text.find( "bookmark_slot = 3" ) == std::string::npos &&
			       text.find( "trigger_view_every_trigger = 1" ) == std::string::npos &&
			       text.find( "practice_timescale = 2" ) != std::string::npos &&
			       text.find( "feature_load_delay" ) == std::string::npos ) )
				return false;

			Config config;
			if( !config.load( folder.path( ) ) )
				return false;

			const auto slot  = config.add( { "bookmark_slot", "client", "Practice", "Bookmark slot", "",
			                                 setting_type_t::integer, 1.0, 1.0, 9.0, nullptr } );
			const auto view  = config.add( { "feature_trigger_view", "client", "Triggers", "Show triggers", "",
			                                 setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const auto scale = config.add( { "practice_timescale", "client", "Practice", "Practice timescale", "",
			                                 setting_type_t::decimal, 0.5, 0.1, 10.0, nullptr } );
			if( !( config.integer( slot ) == 1 && !config.toggle( view ) && config.decimal( scale ) == 2.0f ) )
				return false;

			return true;
		}

		// a load delay value and place an earlier build saved are dropped at the start.
		bool session_load_delay_dropped( ) {
			bool passed = true;

			TempFolder older{ "session_rows_load_delay" };
			write_file( older.file( "settings.ini" ),
			            "version = 3\nfeature_load_delay = 1500\nfeature_load_delay @ coop = 900\n" );
			{
				fake_client_t   client;
				Config          saved;
				SessionRows     session( saved );
				FeatureSettings rows;
				rows.use_session( &session );
				passed           = saved.load( older.path( ) ) && rows.install( saved, client.sources( ) );
				const auto delay = saved.find( "feature_load_delay" );
				passed           = passed && saved.integer( delay ) == 0 && saved.variant_count( delay ) == 0 &&
				         rows.places( delay ).empty( );
				rows.remove( );
				saved.save( );
			}

			return passed && read_text( older.file( "settings.ini" ) ).find( "feature_load_delay" ) == std::string::npos;
		}

		// the Session settings panel's rows: an edit is never saved, so the next start has the default,
		// while a kept row is saved. holds and conditions still apply, and an older file's values don't.
		bool test_session_rows( ) {
			TempFolder folder{ "session_rows" };

			// a file from an earlier build, with values the session rows no longer read.
			write_file( folder.file( "config.ini" ), "version = 2\nfeature_trigger_view = 1\nbookmark_slot = "
			                                         "4\ntrigger_view_every_trigger = 1\nfeature_load_delay = 1500\n" );
			bool passed = true;
			{
				fake_client_t   client;
				Config          config;
				SessionRows     session( config );
				FeatureSettings rows;
				passed = config.load( folder.path( ) );
				rows.use_session( &session );
				passed = passed && rows.install( config, client.sources( ) );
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
				passed = passed && session_edits( client, config, session, model ) && session_holds( config, rows, model ) &&
				         session_kept( client, config, session, rows, model );
				rows.remove( );
				config.save( );
			}

			return passed && session_next_start( folder ) && session_load_delay_dropped( );
		}

		// a change from the chamber panel or the session panel shows in the other.
		bool run_options_shared( fake_client_t& client, Config& config, SessionRows& session, FeatureSettings& rows,
		                         SettingsModel& panel ) {
			const setting_id_t compare = config.find( "timer_compare" );
			const setting_id_t ghost   = config.find( "feature_pb_ghost" );

			if( !( session.kept( ghost ) && !session.session( ghost ) && session.kept( compare ) &&
			       !session.session( compare ) ) )
				return false;

			// the chamber panel's switch: the panel shows it, and it is saved.
			if( !( rows.set( ghost::Ghost::which( ), 1 ) && panel.stored( ghost ) == 1.0 &&
			       config.saved( ghost ) == 1.0 ) )
				return false;

			// the panel's switch: the feature (what the chamber panel reads) follows, saved.
			if( !( panel.toggle( ghost ) && client.value( ghost::Ghost::which( ) ) == 0 &&
			       config.saved( ghost ) == 0.0 ) )
				return false;

			// the comparison: a choice row the panel changes, and the chamber panel's pick shows in it.
			if( !( panel.step( compare, 1.0 ) && text_is( config.text( compare ), "world_record" ) &&
			       config.set_text( compare, "personal_best" ) ) )
				return false;

			panel.rebuild( );
			bool shows_pb{ };

			for( std::size_t index = 0; index < *panel.row_count( ); ++index )
				shows_pb = shows_pb || ( panel.rows( )[ index ].m_id == static_cast< std::int32_t >( compare ) &&
				                         text_is( panel.rows( )[ index ].m_value, "PB" ) );

			if( !shows_pb )
				return false;

			return true;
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
			bool           passed = rows.install( config, client.sources( ) );
			setting_info_t compare_info{
			    "timer_compare", "client", "Timer", "Race against", "", setting_type_t::choice, 0.0, 0.0, 0.0,
			    "personal_best" };
			compare_info.m_choices      = choices;
			compare_info.m_choice_count = std::size( choices );
			config.add( compare_info );
			rows.rows_added( );

			// the session panel's rows.
			SettingsModel panel( config, true );
			panel.set_session( &session );
			passed = passed && panel.show_page( session_page_id ) && run_options_shared( client, config, session, rows, panel );
			rows.remove( );

			return passed;
		}

		// the panel's rows where the player is, read as "section:row,row|".
		std::string panel_shows( const Config& config, SettingsModel& panel, const session_where_t& where ) {
			panel.set_where( where );
			panel.rebuild( );
			std::string text;

			for( std::size_t row = 0; row < *panel.row_count( ); ++row ) {
				const row_t& shown = panel.rows( )[ row ];
				if( shown.m_folded )
					continue;

				if( shown.m_kind == static_cast< std::int32_t >( row_kind_t::owner ) )
					text += std::string( text.empty( ) ? "" : "|" ) + shown.m_label + ":";
				else if( shown.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) )
					text += std::string( config.info( static_cast< setting_id_t >( shown.m_id ) )->m_name ) + ",";
			}

			return text;
		}

		// each section shows only where it applies.
		bool sections_by_context( const Config& config, SettingsModel& panel ) {
			const std::string run_solo = panel_shows( config, panel, { false, false, false, false, false } );
			const std::string practice = panel_shows( config, panel, { true, false, false, false, false } );
			const std::string hosting  = panel_shows( config, panel, { true, true, true, true, false } );
			const std::string takeover = panel_shows( config, panel, { true, false, false, false, true } );

			const bool contexts = run_solo.find( "Run:" ) == 0 && run_solo.find( "Savestates" ) == std::string::npos &&
			                      run_solo.find( "|Entity handles (EHM):" ) != std::string::npos &&
			                      run_solo.find( "ehm_slot" ) == std::string::npos &&
			                      practice.find( "Savestates and restarts:bookmark_slot,instant_restart_lead,|" ) ==
			                          0 &&

			                      // a takeover's rows take the place of the wait after a restart.
			                      takeover.find( "Savestates and restarts:bookmark_slot,takeover_point,"
			                                     "takeover_lead_in,|" ) == 0 &&
			                      practice.find( "guest_" ) == std::string::npos &&
			                      hosting.find( "guest_bookmarks,guest_savestates," ) != std::string::npos &&

			                      // in coop a restart goes to the run's start, so there is no wait.
			                      hosting.find( "instant_restart_lead" ) == std::string::npos &&
			                      practice.find( "|Run:" ) != std::string::npos &&
			                      practice.find( "|Entity handles (EHM):" ) != std::string::npos;

			if( !contexts )
				std::printf( "\n  run: %s\n  practice: %s\n  hosting: %s\n  takeover: %s\n", run_solo.c_str( ),
				             practice.c_str( ), hosting.c_str( ), takeover.c_str( ) );

			return contexts;
		}

		// Auto-restart margin shows under its switch only while it is on.
		bool margin_under_switch( Config& config, SettingsModel& panel ) {
			const setting_id_t margin =
			    config.add( { "auto_restart_margin", "client", "Challenge mode", "Auto-restart margin", "",
			                  setting_type_t::decimal, 0.5, 0.0, 60.0, nullptr } );
			const bool off =
			    panel_shows( config, panel, { false, false, false, false, false } ).find( "auto_restart_margin" ) ==
			    std::string::npos;
			config.set_toggle( config.find( "feature_auto_restart" ), true );

			// on, it shows right under its switch.
			const bool under = panel_shows( config, panel, { false, false, false, false, false } )
			                       .find( "feature_auto_restart,auto_restart_margin," ) != std::string::npos;

			return margin != invalid_setting && off && under;
		}

		// the panel's sections by where the player is.
		bool test_session_layout( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            passed = rows.install( config, client.sources( ) );
			config.add( { "bookmark_slot", "client", "Practice", "Bookmark slot", "", setting_type_t::integer, 1.0, 1.0,
			              9.0, nullptr } );
			for( const char* name : { "instant_restart_lead", "takeover_point", "takeover_lead_in" } )
				config.add( { name, "client", "Practice", name, "", setting_type_t::decimal, 2.0, 0.0, 5.0, nullptr } );

			config.add( { "ehm_slot", "client", "Practice", "EHM entity slot", "", setting_type_t::integer, 0.0, 0.0,
			              8191.0, nullptr } );
			config.add( { "trigger_view_every_trigger", "client", "Triggers", "Show every map trigger", "",
			              setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			config.add( { "guest_bookmarks", "client", "Practice", "Guest bookmarks", "", setting_type_t::toggle, 1.0,
			              0.0, 1.0, nullptr } );
			config.add( { "guest_savestates", "client", "Practice", "Guest savestates", "", setting_type_t::toggle, 1.0,
			              0.0, 1.0, nullptr } );

			SettingsModel panel( config, true );
			passed = passed && panel.show_page( session_page_id ) && sections_by_context( config, panel ) &&
			         margin_under_switch( config, panel );
			rows.remove( );

			return passed;
		}

		// the panel over Settings' own model with the features' rows, in Practice mode.
		struct panel_rig_t {
			fake_client_t   m_client;
			Ui              m_ui;
			Config          m_config;
			SessionRows     m_session{ m_config };
			FeatureSettings m_rows;
			SettingsScreen  m_screen{ m_config, m_ui };
			SessionPanel    m_panel;

			bool install( ) {
				// the rows.
				m_client.m_mode = run_mode_t::practice;
				m_rows.use_session( &m_session );
				m_screen.set_session( &m_session );
				m_screen.set_row_state( member_callback< &FeatureSettings::row_state >, &m_rows );

				if( !m_rows.install( m_config, m_client.sources( ) ) )
					return false;

				// the panel, with the button that goes to Practice mode.
				SessionPanel::sources_t sources{ &m_ui, nullptr, &m_screen, this };
				sources.m_edit_triggers = open_editor;
				sources.m_run_mode      = in_run_mode;
				sources.m_practice      = go_to_practice;

				return m_screen.install( ) && m_panel.install( sources );
			}

			// the arrow keys, down to a setting's row.
			bool move_down_to( setting_id_t setting ) {
				const SettingsModel& page = m_screen.page_model( );
				for( std::size_t row = 0; row < *page.row_count( ) && page.focused( ) != setting; ++row )
					m_panel.key( ui_key::down );

				return page.focused( ) == setting;
			}

			static bool open_editor( void* ) {
				return true;
			}

			static bool in_run_mode( void* context ) {
				return static_cast< panel_rig_t* >( context )->m_client.m_mode == run_mode_t::run;
			}

			static void go_to_practice( void* context ) {
				static_cast< panel_rig_t* >( context )->m_client.m_mode = run_mode_t::practice;
			}
		};

		// the panel on its screen: it opens over Settings' own model, a key
		// switches the focused row for this session only, and Escape closes it.
		bool test_session_panel( ) {
			panel_rig_t          rig;
			Config&              config = rig.m_config;
			SessionPanel&        panel  = rig.m_panel;
			const SettingsModel& page   = rig.m_screen.page_model( );

			if( !( rig.install( ) && !panel.showing( ) && panel.open( ) && panel.showing( ) &&
			       rig.m_ui.showing( SessionPanel::screen_id ) ) )
				return false;

			// the keyboard starts on the first row and shows it.
			if( !( page.focused( ) != invalid_setting && page.showing_focus( ) ) )
				return false;

			// down to the Run section's Ghost: Enter switches it, and as a run option it is saved.
			const setting_id_t ghost  = config.find( "feature_pb_ghost" );
			const bool         before = config.toggle( ghost );
			if( !rig.move_down_to( ghost ) )
				return false;

			panel.key( ui_key::enter );
			if( !( config.toggle( ghost ) != before && config.saved( ghost ) == ( before ? 0.0 : 1.0 ) &&
			       rig.m_client.value( ghost::Ghost::which( ) ) == ( before ? 0 : 1 ) ) )
				return false;

			panel.key( ui_key::down );
			if( page.focused( ) == ghost )
				return false;

			panel.key( ui_key::up );
			panel.key( ui_key::del );
			if( config.toggle( ghost ) != before )
				return false;

			// escape closes it.
			panel.key( ui_key::escape );

			return !panel.showing( ) && !rig.m_ui.showing( SessionPanel::screen_id );
		}

		constexpr const char* ghost_sentence{
		    "Races the run you compare against. A PB set while Ghost was off may have none." };
		constexpr const char* route_line_sentence{
		    "In challenge mode, a soft line shows where the run you compare against goes next." };

		// the line under the rows says what the row with the focus does. a row without a sentence empties it, and so
		// does the Advanced row, the panel's last.
		bool sentence_follows_keys( panel_rig_t& rig, setting_id_t bare ) {
			const SessionPanel&  panel = rig.m_panel;
			const SettingsModel& page  = rig.m_screen.page_model( );

			// the panel opens on its first row, which has none.
			if( !( page.focused( ) == bare && text_is( panel.sentence( ), "" ) ) )
				return false;

			if( !( rig.move_down_to( rig.m_config.find( "feature_route_line" ) ) &&
			       text_is( panel.sentence( ), route_line_sentence ) ) )
				return false;

			if( !( rig.move_down_to( rig.m_config.find( "feature_pb_ghost" ) ) &&
			       text_is( panel.sentence( ), ghost_sentence ) ) )
				return false;

			rig.m_panel.key( ui_key::end );
			return fold_row( page.focused( ) ) && text_is( panel.sentence( ), "" );
		}

		// it also says what the row under the pointer does. Left and Right change that row once it was pressed only.
		bool sentence_follows_pointer( panel_rig_t& rig, setting_id_t bare ) {
			const setting_id_t   ghost = rig.m_config.find( "feature_pb_ghost" );
			const setting_id_t   route = rig.m_config.find( "feature_route_line" );
			SessionPanel&        panel = rig.m_panel;
			const SettingsModel& page  = rig.m_screen.page_model( );

			panel.key( ui_key::home );
			rig.m_screen.hover_row( route );
			if( !( page.focused( ) == route && text_is( panel.sentence( ), route_line_sentence ) ) )
				return false;

			// a press on another row, which the wheel brought under the pointer.
			rig.m_screen.press_row( ghost, 0 );
			if( !( page.focused( ) == ghost && text_is( panel.sentence( ), ghost_sentence ) ) )
				return false;

			rig.m_screen.hover_row( bare );
			if( !text_is( panel.sentence( ), "" ) )
				return false;

			panel.key( ui_key::right );
			if( !( page.focused( ) == bare && rig.m_config.integer( bare ) == 1 && rig.m_screen.taken( ) == -1 ) )
				return false;

			rig.m_screen.press_row( bare, 0 );
			panel.key( ui_key::right );
			if( !( rig.m_config.integer( bare ) == 2 && rig.m_screen.taken( ) == static_cast< std::int32_t >( bare ) ) )
				return false;

			// a key that only changes the focused row leaves the line alone; one that goes to a row takes it along.
			rig.m_screen.hover_row( route );
			panel.key( ui_key::enter );
			if( !( rig.m_screen.taken( ) == -1 && page.focused( ) == route && text_is( panel.sentence( ), route_line_sentence ) ) )
				return false;

			panel.key( ui_key::home );

			return page.focused( ) == bare && text_is( panel.sentence( ), "" );
		}

		// in the panel's document the line stands between the rows and the keys, and a row says when the pointer moves
		// over it.
		bool sentence_in_the_document( ) {
			const std::string document = read_text( fixture_path( "../src/ui/screens/session/session.rml" ) );
			const std::size_t rows     = document.find( "data-event-mousemove=\"row_hover(row.id)\"" );
			const std::size_t line     = document.find( "{{ sentence }}" );
			const std::size_t keys     = document.find( "<div class=\"hints\">" );

			return rows < line && line < keys && keys != std::string::npos;
		}

		// what the line under the rows says, in a panel whose first row has no sentence.
		bool test_session_sentence( ) {
			panel_rig_t        rig;
			const setting_id_t bare = rig.m_config.add( { "bookmark_slot", "client", "Practice", "Bookmark slot", "",
			                                              setting_type_t::integer, 1.0, 1.0, 9.0, nullptr } );

			bool passed = rig.install( ) && rig.m_panel.open( ) && sentence_follows_keys( rig, bare ) &&
			              sentence_follows_pointer( rig, bare );

			// closed, it doesn't hear of the rows of other pages.
			rig.m_screen.hover_row( bare );
			rig.m_panel.close( );
			rig.m_screen.hover_row( rig.m_config.find( "feature_pb_ghost" ) );
			passed = passed && text_is( rig.m_panel.sentence( ), "" );

			// in Run mode the first row is another one. Switch to Practice lays the rows out again, and no row has the
			// focus then.
			rig.m_client.m_mode = run_mode_t::run;
			passed              = passed && rig.m_panel.open( ) && text_is( rig.m_panel.sentence( ), ghost_sentence );
			rig.m_panel.switch_to_practice( );

			return passed && text_is( rig.m_panel.sentence( ), "" ) && sentence_in_the_document( );
		}

		// every sentence the line can show, as the client adds the panel's rows, has room on it.
		bool test_session_sentence_lengths( ) {
			const TempFolder temp{ "session_sentences" };

			// nothing goes online.
			write_file( temp.file( "settings.ini" ),
			            "version = 3\ntriggers_base_updates = 0\nviewsnaps_base_updates = 0\n" );

			const auto client = std::make_unique< Client >( );
			if( !client->startup( { temp.path( ), false, false } ) )
				return false;

			// is every row of the panel's table there? the maps' route rows have one entry for all of them.
			const Config& config = client->config( );
			bool          passed = true;

			for( const session_row_t& row : session_rows ) {
				if( route_row( row.m_name ) || config.find( row.m_name ) != invalid_setting )
					continue;

				std::printf( "\n  no setting \"%s\"\n", row.m_name );
				passed = false;
			}

			for( setting_id_t setting = 0; setting < config.count( ); ++setting ) {
				const setting_info_t& info   = *config.info( setting );
				const std::size_t     length = std::strlen( info.m_description );
				if( !find_session_row( info.m_name ) || length <= SessionPanel::max_sentence )
					continue;

				std::printf( "\n  %s: \"%s\" has %u characters, the line has room for %u\n", info.m_name,
				             info.m_description, static_cast< unsigned >( length ),
				             static_cast< unsigned >( SessionPanel::max_sentence ) );
				passed = false;
			}

			client->shutdown( );
			return passed;
		}

		constexpr test_t tests[]{
		    { "settings session rows", test_session_rows },
		    { "settings session layout", test_session_layout },
		    { "settings session run section", test_session_run_section },
		    { "settings session panel", test_session_panel },
		    { "settings session sentence", test_session_sentence },
		    { "settings session sentence lengths", test_session_sentence_lengths },
		};
	}

	const add_tests_t add{ tests };
}
