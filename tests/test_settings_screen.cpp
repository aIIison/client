#include "config.h"
#include "config_file.h"
#include "demos/demos.h"
#include "menus/menu_screen.h"
#include "run/ghost.h"
#include "settings/about_rows.h"
#include "settings/feature_settings.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "settings/menu_sounds.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "elements/commit_field.h"
#include "elements/keep_in_view.h"
#include "elements/scroll_spy.h"

#include "fps/multicore.h"
#include "fps/occlusion_skip.h"
#include "fps/partner_view.h"
#include "fps/projected_shadow_cache.h"
#include "fps/queued_frames.h"
#include "ui_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"
#include "ui_sounds.h"
#include "version.h"
#include "visuals/crosshair_scale.h"
#include "visuals/hold_fov.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the list's pages as "id:label".
		std::string pages_outline( const settings::SettingsModel& model ) {
			std::string outline;

			for( std::size_t index = 0; index < model.page_count( ); ++index )
				outline += std::string( model.pages( )[ index ].m_id ) + ":" + model.pages( )[ index ].m_label + "|";

			return outline;
		}

		// the navigation's sections as "index:label".
		std::string sections_outline( const settings::SettingsModel& model ) {
			std::string outline;

			for( std::size_t index = 0; index < *model.section_count( ); ++index ) {
				const settings::section_t& section = model.sections( )[ index ];
				outline += std::to_string( section.m_index ) + ":" + section.m_label + "|";
			}

			return outline;
		}

		// the row with a label in what the model shows now.
		const settings::row_t* settings_row( const settings::SettingsModel& model, const char* label ) {
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( std::strcmp( model.rows( )[ index ].m_label, label ) == 0 )
					return &model.rows( )[ index ];
			}

			return nullptr;
		}

		// the client's sections go on the layout's pages in order, unknown ones on General, and mods' rows on Mods.
		// a page shows all its sections under headings: picking one scrolls there, the scroll spy only moves the
		// highlight.
		bool mods_page_lists_mods( Config& config ) {
			settings::SettingsModel mods( config, true );

			return mods.show_page( "mods" ) && sections_outline( mods ) == "0:alpha|1:zeta|" &&
			       settings_outline( mods ) ==
			           "0:alpha|1:Binds|2:Reset alpha|0:zeta|1:Display|2:Show zeta|1:Binds|2:Restart|" &&
			       mods.rows( )[ 3 ].m_anchor == 1 && mods.rows( )[ 4 ].m_anchor == -1 &&
			       mods.show_page( "mods", "zeta" ) &&
			       settings_outline( mods ) == "0:zeta|1:Display|2:Show zeta|1:Binds|2:Restart|" &&
			       !mods.show_page( "mods", "nobody" ) && !mods.show_page( "mods", "client" ) &&
			       mods.any_rows( "alpha" ) && !mods.any_rows( "nobody" ) && !mods.any_rows( "client" );
		}

		bool test_settings_sections( ) {
			Config config;
			add_settings_fixture( config );
			config.add( { "restart_early", "client", "Portal indicator", "Restart early", "Restarts behind the PB.",
			              setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );

			// the client's keys are game binds on Keys & mouse: a
			// client key setting, like the old ones kept to move them there,
			// is never listed.
			config.add( { "restart_key", "client", "Challenge mode", "Restart", "An old key.", setting_type_t::key,
			              28.0, 0.0, 0.0, nullptr } );
			settings::SettingsModel model( config );
			model.rebuild( );

			const bool pages = pages_outline( model ) ==
			                   "hud:HUD & crosshair|fullgame:Full game|general:General|";
			const bool first = model.page( ) == 0 && model.selected( ) == 0 &&
			                   sections_outline( model ) == "0:HUD|1:Portal indicator|" &&
			                   settings_outline( model ) == "0:HUD|2:HUD scale|0:Portal indicator|2:Restart early|";
			const bool anchor = model.rows( )[ 0 ].m_anchor == 0 && model.rows( )[ 1 ].m_anchor == -1 &&
			                    model.rows( )[ 2 ].m_anchor == 1 && model.sections( )[ 1 ].m_row == 2;

			// a section: highlighted, and the list asked to scroll there smoothly.
			const std::int32_t serial = model.jump_serial( );
			const bool         picked = model.select( 1 ) && model.selected( ) == 1 && model.jump_section( ) == 1 &&
			                    model.jump_row( ) == -1 && !model.jump_instant( ) &&
			                    model.jump_serial( ) == serial + 1 && !model.select( 2 ) && model.selected( ) == 1;

			// the scroll shows another: only the highlight follows.
			const bool spied = model.spied( 0 ) && model.selected( ) == 0 && model.jump_serial( ) == serial + 1 &&
			                   !model.spied( 0 ) && !model.spied( 2 ) && model.selected( ) == 0;

			// another page starts at its top at once.
			const bool timer = model.select_page( 1 ) && model.page( ) == 1 && model.selected( ) == 0 &&
			                   settings_outline( model ) == "0:Timer|2:Show the timer|2:Decimal places|" &&
			                   model.jump_instant( ) && model.jump_section( ) == 0 &&
			                   model.jump_serial( ) == serial + 2;
			const bool out = !model.select_page( 3 ) && model.page( ) == 1;

			const bool mod = mods_page_lists_mods( config );

			// a new section keeps the page by id and the highlight by name.
			model.select_page( 0 );
			model.select( 1 );
			config.add( { "timer_extra", "client", "Crosshair", "Margin", "A margin.", setting_type_t::toggle, 0.0, 0.0,
			              0.0, nullptr } );
			model.rebuild( );
			const bool kept = model.page( ) == 0 && model.selected( ) == 2 &&
			                  sections_outline( model ) == "0:HUD|1:Crosshair|2:Portal indicator|" &&
			                  settings_row( model, "Margin" ) && !settings_row( model, "Restart" );

			// a setting found elsewhere: its page at once, its section, its row kept in view.
			const setting_id_t digits   = config.find( "timer_digits" );
			const bool         revealed = model.reveal( digits ) && model.page( ) == 1 && model.selected( ) == 0 &&
			                      model.jump_instant( ) && settings_row( model, "Decimal places" ) &&
			                      model.jump_row( ) == settings_row( model, "Decimal places" )->m_index &&
			                      model.reveal( config.find( "restart_early" ) ) && model.page( ) == 0 &&
			                      model.selected( ) == 2 && model.reveal( config.find( "sample_scale" ) ) &&
			                      model.selected( ) == 0 && !model.jump_instant( ) &&
			                      !model.reveal( config.find( "restart_key" ) );

			return pages && first && anchor && picked && spied && timer && mod && out && kept && revealed;
		}

		// a row the layout names shows in its section there, any other in its own; a section the layout doesn't know
		// is on General.
		bool test_settings_layout( ) {
			setting_info_t info{ "feature_pb_ghost",
			                     "client",
			                     "Challenge mode",
			                     "A row",
			                     "",
			                     setting_type_t::toggle,
			                     0.0,
			                     0.0,
			                     0.0,
			                     nullptr };
			const bool     panel_row = settings::shown_section( info ) == std::string( settings::run_section ) &&
			                       settings::shown_page( info ) == settings::session_page &&
			                       settings::off_settings( info );

			info.m_name      = "feature_stock_cm_timer";
			const bool named = settings::shown_section( info ) == std::string( settings::hud_section ) &&
			                   settings::shown_page( info ) == settings::hud_page &&
			                   !settings::off_settings( info );

			// one the panel alone has.
			info.m_name      = "tool_noclip";
			const bool panel = settings::shown_section( info ) == std::string( settings::tools_section );

			// new rows, in a section the layout has and in one it hasn't.
			info.m_name       = "brand_new";
			info.m_section    = "Console";
			const bool joined = settings::shown_page( info ) == settings::general_page;
			info.m_section    = "Something new";
			const bool own    = settings::shown_section( info ) == std::string( "Something new" ) &&
			                 settings::shown_page( info ) == settings::general_page;
			info.m_section   = "";
			const bool other = settings::shown_section( info ) == std::string( "Other" );

			// labels are what the player reads, ids stay.
			const bool labels = settings::section_label( "Quality" ) == std::string( "Graphics quality" ) &&
			                    settings::section_label( "Something new" ) == std::string( "Something new" );

			return panel_row && named && panel && joined && own && other && labels;
		}

		// a popup kept on screen: under its button while it fits, else
		// above it, else as low as fits, never past the top margin.
		bool test_popup_top( ) {
			// a 36-high button with its 200-high popup 4 under it, 720 high, 12 margins.
			return popup_top( 100.0f, 140.0f, 4.0f, 200.0f, 720.0f, 12.0f ) == 140.0f &&
			       popup_top( 600.0f, 640.0f, 4.0f, 200.0f, 720.0f, 12.0f ) == 396.0f &&
			       popup_top( 300.0f, 340.0f, 4.0f, 500.0f, 720.0f, 12.0f ) == 208.0f &&
			       popup_top( 300.0f, 340.0f, 4.0f, 800.0f, 720.0f, 12.0f ) == 12.0f &&
			       popup_top( 500.0f, 504.0f, 4.0f, 204.0f, 720.0f, 12.0f ) == 504.0f &&
			       popup_left( 300.0f, 260.0f, 1280.0f, 12.0f ) == 300.0f &&
			       popup_left( 1200.0f, 260.0f, 1280.0f, 12.0f ) == 1008.0f &&
			       popup_left( 5.0f, 260.0f, 1280.0f, 12.0f ) == 12.0f;
		}

		// the scroll spy: which section a scroll position shows, where
		// a jump scrolls to, and reports held while a jump runs.
		bool test_scroll_spy( ) {
			// three sections at 0, 400 and 900 in 1200 of content, 500 in view.
			const float tops[]{ 0.0f, 400.0f, 900.0f };
			const bool  spied = spied_section( tops, 3, 0.0f, 500.0f, 1200.0f ) == 0 &&
			                   spied_section( tops, 3, 200.0f, 500.0f, 1200.0f ) == 0 &&
			                   spied_section( tops, 3, 240.0f, 500.0f, 1200.0f ) == 1 &&
			                   spied_section( tops, 3, 600.0f, 500.0f, 1200.0f ) == 1 &&
			                   spied_section( tops, 3, 700.0f, 500.0f, 1200.0f ) == 2 &&
			                   spied_section( tops, 3, 0.0f, 500.0f, 400.0f ) == -1 &&
			                   spied_section( nullptr, 0, 0.0f, 500.0f, 1200.0f ) == -1;

			// short sections at the end: the end of the list reaches the last.
			const float short_tops[]{ 0.0f, 800.0f, 1000.0f };
			const bool  end = spied_section( short_tops, 3, 400.0f, 500.0f, 1200.0f ) == 0 &&
			                 spied_section( short_tops, 3, 700.0f, 500.0f, 1200.0f ) == 2;

			// a heading to the top, a row under it kept in view, both kept in range.
			const bool jumps = jump_top( 400.0f, false, 0.0f, 0.0f, 500.0f, 1200.0f ) == 400.0f &&
			                   jump_top( 1000.0f, false, 0.0f, 0.0f, 500.0f, 1200.0f ) == 700.0f &&
			                   jump_top( 100.0f, true, 300.0f, 380.0f, 500.0f, 1200.0f ) == 100.0f &&
			                   jump_top( 100.0f, true, 700.0f, 780.0f, 500.0f, 1200.0f ) == 280.0f &&
			                   jump_top( 100.0f, true, 700.0f, 1300.0f, 500.0f, 2000.0f ) == 700.0f &&
			                   jump_top( 0.0f, false, 0.0f, 0.0f, 500.0f, 300.0f ) == 0.0f;

			// scrolling reports each change once.
			ScrollSpy  spy;
			const bool follows = spy.update( 10.0f, 0 ) == 0 && spy.update( 20.0f, 0 ) == -1 &&
			                     spy.update( 300.0f, 1 ) == 1 && spy.update( 310.0f, -1 ) == -1;

			// a jump: nothing while it moves, nor when it lands; then the scroll is followed again.
			spy.jump( 900.0f );
			const bool held = spy.jumping( ) && spy.update( 400.0f, 1 ) == -1 && spy.update( 700.0f, 2 ) == -1 &&
			                  spy.update( 900.0f, 2 ) == -1 && !spy.jumping( ) && spy.update( 880.0f, 2 ) == -1 &&
			                  spy.update( 500.0f, 1 ) == 1;

			// a jump the player stops short of its target settles once the list keeps still.
			spy.jump( 0.0f );
			bool stopped = spy.update( 450.0f, 1 ) == -1;

			for( int update = 0; update < ScrollSpy::settle_updates; ++update )
				stopped = stopped && spy.jumping( ) && spy.update( 450.0f, 1 ) == -1;

			stopped = stopped && !spy.jumping( ) && spy.update( 100.0f, 0 ) == 0;

			return spied && end && jumps && follows && held && stopped;
		}

		// values as text, ranges and a key conflict.
		bool test_settings_rows( ) {
			Config config;
			add_settings_fixture( config );
			settings::SettingsModel model( config );
			model.rebuild( );
			model.select_page( 1 );

			const settings::row_t* shown  = settings_row( model, "Show the timer" );
			const settings::row_t* digits = settings_row( model, "Decimal places" );

			const bool timer = shown && shown->m_on && std::strcmp( shown->m_value, "On" ) == 0 && digits &&
			                   std::strcmp( digits->m_value, "3" ) == 0 && digits->m_minimum == 0.0f &&
			                   digits->m_maximum == 3.0f;
			model.select_page( 0 );
			const settings::row_t* scale = settings_row( model, "HUD scale" );

			const bool hud = scale && std::strcmp( scale->m_value, "1" ) == 0 && scale->m_minimum == 0.5f &&
			                 scale->m_maximum == 2.0f;
			model.select_page( 2 );
			const settings::row_t* name    = settings_row( model, "Demo name" );
			const bool             general = name && std::strcmp( name->m_value, "run" ) == 0;

			// the mods' rows, on Mods.
			settings::SettingsModel mods( config, true );
			mods.show_page( "mods" );
			const settings::row_t* restart = settings_row( mods, "Restart" );

			const bool binds = restart && std::strcmp( restart->m_value, "S" ) == 0 && restart->m_conflict &&
			                   std::strcmp( restart->m_note, "Also bound to Reset alpha" ) == 0;
			const settings::row_t* reset = settings_row( mods, "Reset alpha" );

			return timer && hud && general && binds && reset && reset->m_conflict;
		}

		// a feature row's problem among the client's errors, without the
		// row's name; a group's problem for the group's rows.
		bool test_feature_reason( ) {
			const std::vector< std::string > errors{ "hold_fov_extra: not this one", "hold_fov: the reset wasn't found",
			                                         "hud unavailable: the UI can't draw",
			                                         "performance fixes: no signatures for this OS yet" };
			const char*                      fov         = settings::feature_reason( HoldFov::which( ), errors );
			const char*                      hud         = settings::feature_reason( hud::Hud::which( ), errors );
			const char*                      performance = settings::feature_reason( ProjectedShadowCache::which( ), errors );

			return fov && std::strcmp( fov, "the reset wasn't found" ) == 0 && hud &&
			       std::strcmp( hud, "the UI can't draw" ) == 0 && performance &&
			       std::strcmp( performance, "no signatures for this OS yet" ) == 0 &&
			       !settings::feature_reason( ghost::Ghost::which( ), errors ) &&
			       !settings::feature_reason( no_feature, errors );
		}

		// the client behind the feature rows: its values, its mode and what it was told to apply.
		struct feature_client_t {
			feature_values_t          m_values{ default_features( ) };
			run_mode_t                m_mode{ run_mode_t::run };
			int                       m_applied{ };
			settings::FeatureSettings m_rows;

			static void apply( void* context, feature_t which, int value, bool ) {
				feature_client_t& self = *static_cast< feature_client_t* >( context );

				self.m_values[ static_cast< std::size_t >( which ) ] = value;
				++self.m_applied;
			}

			// auto demos is the one row that couldn't start.
			static bool available( void*, feature_t which ) {
				return which != demos::Demos::which( );
			}

			static const char* reason( void*, feature_t which ) {
				return which == demos::Demos::which( ) ? "the demo hook wasn't found" : nullptr;
			}

			static run_mode_t mode( void* context ) {
				return static_cast< feature_client_t* >( context )->m_mode;
			}

			// what Fixes::set_performance does through the client: every
			// performance row to 0, or back to its default.
			static void set_performance( void* context, bool on ) {
				feature_client_t& self = *static_cast< feature_client_t* >( context );

				for( std::size_t index = 0; index < feature_count( ); ++index ) {
					if( feature_rows( )[ index ].m_group != feature_group_t::performance )
						continue;

					self.m_values[ index ] = on ? feature_rows( )[ index ].m_default : 0;
					self.m_rows.set( static_cast< feature_t >( index ), self.m_values[ index ] );
				}
			}

			bool install( Config& config ) {
				settings::FeatureSettings::sources_t sources{ };
				sources.m_context         = this;
				sources.m_apply           = apply;
				sources.m_available       = available;
				sources.m_reason          = reason;
				sources.m_mode            = mode;
				sources.m_set_performance = set_performance;

				return m_rows.install( config, sources );
			}
		};

		// which features get a setting, and where each one stands.
		bool feature_rows_listed( Config& config, const feature_client_t& client ) {
			// a setting per row a player switches; none that would switch off
			// the way into the menus, nor for a fix or menu takeover with no
			// downside. every saved value went to the client.
			std::size_t listed = 0;

			for( std::size_t index = 0; index < feature_count( ); ++index )
				listed += settings::FeatureSettings::listed( static_cast< feature_t >( index ) ) ? 1 : 0;

			const setting_id_t ghost = config.find( "feature_pb_ghost" );
			const setting_id_t rate  = config.find( "feature_partner_view_fps" );

			bool passed = ghost != invalid_setting && config.find( "feature_main_menu" ) == invalid_setting &&
			              config.find( "feature_settings_screen" ) == invalid_setting &&
			              config.find( "feature_pause_menu" ) == invalid_setting &&
			              client.m_applied == static_cast< int >( listed ) && listed == feature_count( ) - 34;
			const setting_info_t* rate_info = config.info( rate );

			passed = passed && rate_info && rate_info->m_type == setting_type_t::integer && rate_info->m_maximum == 1000.0 &&
			         std::strcmp( rate_info->m_section, "Rendering" ) == 0 &&
			         std::strcmp( config.info( ghost )->m_description,
			                      "Races the run you compare against. A PB set while Ghost was off may have none." ) == 0;

			// each switch with the settings it belongs to.
			passed = passed && std::strcmp( config.info( ghost )->m_section, "Challenge mode" ) == 0 &&
			         std::strcmp( config.info( config.find( "feature_stock_cm_timer" ) )->m_section, "HUD" ) == 0 &&
			         config.find( "feature_cm_timer" ) == invalid_setting &&
			         config.find( "feature_autosplitter" ) == invalid_setting &&
			         std::strcmp( config.info( config.find( "feature_trigger_view" ) )->m_section, "Triggers" ) == 0 &&
			         config.find( "feature_trigger_editor" ) == invalid_setting &&
			         std::strcmp( config.info( config.find( "feature_auto_demos" ) )->m_section, "Demos" ) == 0 &&
			         config.find( "feature_hold_fov" ) == invalid_setting &&
			         config.find( "feature_hold_viewmodel_fov" ) == invalid_setting &&
			         config.find( "feature_hide_coop_score" ) == invalid_setting &&
			         config.find( "feature_hide_sar_chat" ) == invalid_setting &&
			         config.find( "feature_pace_taunt_accepts" ) == invalid_setting &&
			         config.find( "feature_ugc_download_guard" ) == invalid_setting &&
			         config.find( "feature_keep_guest_settings" ) == invalid_setting &&
			         config.find( "feature_leave_without_partner" ) == invalid_setting &&
			         config.find( "feature_modpacks" ) == invalid_setting &&
			         config.find( "feature_console" ) == invalid_setting &&
			         config.find( "feature_chat_takeover" ) == invalid_setting &&
			         config.find( "feature_hide_stock_menu" ) == invalid_setting &&
			         config.find( "feature_loading_screen" ) == invalid_setting &&
			         config.find( "feature_hide_cm_popup" ) == invalid_setting &&
			         config.find( "feature_coop_lobby" ) == invalid_setting &&
			         config.find( "feature_fix_viewmodel" ) == invalid_setting &&
			         config.find( "feature_send_heavy_entities" ) == invalid_setting &&
			         config.find( "feature_keep_funnel_beams" ) == invalid_setting;

			// the two fixes the speedrun moderators want switchable.
			for( const char* fix : { "feature_keep_steam_logon", "feature_frametime_uncap" } ) {
				const setting_info_t* info = config.info( config.find( fix ) );

				passed = passed && info && info->m_type == setting_type_t::toggle && info->m_default == 1.0 &&
				         std::strcmp( info->m_section, "Fixes" ) == 0;
			}

			return passed;
		}

		// the player's edits reach the client, and locked rows take none.
		bool feature_rows_edit( Config& config, feature_client_t& client, settings::SettingsModel& model ) {
			settings::FeatureSettings& rows  = client.m_rows;
			const setting_id_t         ghost = config.find( "feature_pb_ghost" );

			// the player's edit, through the settings list.
			model.reveal( ghost );
			if( !( model.toggle( ghost ) &&
			       client.m_values[ static_cast< std::size_t >( ghost::Ghost::which( ) ) ] == 1 ) )
				return false;

			// p2sr_feature: the setting follows, nothing is applied again.
			const int applied = client.m_applied;

			if( !( rows.set( ghost::Ghost::which( ), 0 ) && !config.toggle( ghost ) && client.m_applied == applied &&
			       !rows.set( menu::MenuScreen::which( ), 0 ) ) )
				return false;

			// a row that couldn't start: locked, with why.
			model.reveal( config.find( "feature_auto_demos" ) );
			const settings::row_t* demos = settings_row( model, "Record every attempt" );
			if( !( demos && demos->m_locked &&
			       std::strcmp( demos->m_note, "Unavailable: the demo hook wasn't found" ) == 0 &&
			       !model.toggle( config.find( "feature_auto_demos" ) ) ) )
				return false;

			// a practice tool: locked in run mode, free in practice mode.
			settings::SettingsModel session( config, true );
			session.set_row_state( member_callback< &settings::FeatureSettings::row_state >, &rows );
			session.show_page( settings::session_page_id );
			const settings::row_t* funnel = settings_row( session, "Funnel into portals" );
			if( !( funnel && funnel->m_locked ) )
				return false;

			client.m_mode = run_mode_t::practice;
			session.rebuild( );
			funnel = settings_row( session, "Funnel into portals" );
			if( !( funnel && !funnel->m_locked && !funnel->m_note[ 0 ] &&
			       session.toggle( config.find( "feature_funnel_into_portals" ) ) ) )
				return false;

			return true;
		}

		bool feature_rows_approved( const Config& config, settings::SettingsModel& model ) {
			// rows approved for runs have no note: the portal gun's shadow
			// (on Video) and the performance fixes.
			model.reveal( config.find( "feature_no_viewmodel_shadow" ) );
			const settings::row_t* shadow = settings_row( model, "No shadows on the portal gun" );
			bool                   passed = shadow && !shadow->m_locked && !shadow->m_note[ 0 ];
			model.reveal( config.find( "performance_rendering" ) );
			const settings::row_t* cache = settings_row( model, "Faster rendering" );
			passed                       = passed && cache && !cache->m_locked && !cache->m_note[ 0 ] &&
			         !settings_row( model, "Shadow receiver cache" );

			return passed;
		}

		// the rows that switch several rows at once.
		bool feature_group_rows( Config& config, feature_client_t& client, settings::SettingsModel& model ) {
			settings::FeatureSettings& rows = client.m_rows;
			const setting_id_t         rate = config.find( "feature_partner_view_fps" );

			// a group's row: off switches each of its rows off, and it
			// follows them (one row on is on again); the other rows keep theirs.
			const setting_id_t faster = config.find( "performance_rendering" );
			const setting_id_t loads  = config.find( "performance_loading" );

			if( !( faster != invalid_setting && loads != invalid_setting && config.toggle( faster ) &&
			       model.toggle( faster ) && !config.toggle( faster ) &&
			       !config.toggle( config.find( "feature_shadow_cache" ) ) &&
			       !config.toggle( config.find( "feature_shadow_depth_reuse" ) ) &&
			       client.m_values[ static_cast< std::size_t >( Multicore::which( ) ) ] == 0 &&
			       config.toggle( loads ) && config.toggle( config.find( "feature_load_uncap" ) ) ) )
				return false;

			if( !( rows.set( Multicore::which( ), 1 ) && config.toggle( faster ) &&
			       rows.set( Multicore::which( ), 0 ) && !config.toggle( faster ) && model.toggle( faster ) &&
			       config.toggle( faster ) &&
			       client.m_values[ static_cast< std::size_t >( OcclusionSkip::which( ) ) ] == 1 ) )
				return false;

			// a locked row can't be reset either.
			if( model.reset( config.find( "feature_auto_demos" ) ) )
				return false;

			// the switch for all performance rows: off switches every one
			// off, and it follows the rows (one row on is on again).
			const setting_id_t all     = config.find( settings::FeatureSettings::performance_setting );
			const auto         rate_at = static_cast< std::size_t >( PartnerView::which( ) );
			model.reveal( all );
			const settings::row_t* all_row = settings_row( model, "All performance fixes" );

			if( !( all != invalid_setting && all_row && !all_row->m_locked && !all_row->m_note[ 0 ] &&
			       config.toggle( all ) && model.toggle( all ) && !config.toggle( all ) &&
			       client.m_values[ rate_at ] == 0 && config.integer( rate ) == 0 &&
			       !config.toggle( config.find( "feature_shadow_cache" ) ) ) )
				return false;

			if( !( rows.set( ProjectedShadowCache::which( ), 1 ) && config.toggle( all ) &&
			       rows.set( ProjectedShadowCache::which( ), 0 ) && !config.toggle( all ) && model.toggle( all ) &&
			       config.toggle( all ) && client.m_values[ rate_at ] == 120 && config.integer( rate ) == 120 ) )
				return false;

			// a rate up to 1000 walks the frame rates and takes a typed value.
			model.reveal( rate );
			const settings::row_t* rate_row = settings_row( model, "Partner view rate" );

			if( !( rate_row && model.step( rate, 1 ) && config.integer( rate ) == 144 &&
			       model.set_value( rate, "130" ) && config.integer( rate ) == 130 && model.step( rate, -1 ) &&
			       config.integer( rate ) == 120 && client.m_values[ rate_at ] == 120 ) )
				return false;

			return true;
		}

		bool feature_section_lock( Config& config, feature_client_t& client, settings::SettingsModel& model ) {
			settings::FeatureSettings& rows  = client.m_rows;
			const setting_id_t         ghost = config.find( "feature_pb_ghost" );

			// a section locked while a map is loaded: its feature rows
			// and plain options are locked, the note is the heading's once, a bind can't hold
			// them, the other rows stay free, and unlocking frees them again.
			const setting_info_t arm{ "test_arm", "client", "Crosshair", "Arm length", "", setting_type_t::integer,
			                          6.0, 0.0, 64.0, nullptr };
			const setting_id_t   arm_id    = config.add( arm );
			const setting_id_t   crosshair = config.find( "feature_crosshair" );
			const char*          note      = "Locked while a map is loaded: change it from the main menu";
			rows.set_locked_section( "Crosshair", note );
			model.reveal( crosshair );
			model.reveal( arm_id );
			const settings::row_t* crosshair_row = row_of( model, crosshair );
			const settings::row_t* arm_row       = settings_row( model, "Arm length" );
			char                   heading_note[ 96 ]{ };
			char                   other_note[ 96 ]{ };
			rows.heading_state( "Crosshair", heading_note, sizeof( heading_note ) );
			rows.heading_state( "HUD", other_note, sizeof( other_note ) );
			if( !( crosshair_row && crosshair_row->m_locked && !crosshair_row->m_note[ 0 ] && arm_row &&
			       arm_row->m_locked && !arm_row->m_note[ 0 ] && std::strcmp( heading_note, note ) == 0 &&
			       !other_note[ 0 ] && !model.toggle( crosshair ) && !model.set_value( arm_id, "9" ) &&
			       config.integer( arm_id ) == 6 && rows.section_lock( crosshair::Crosshair::which( ) ) == note &&
			       rows.section_lock( CrosshairScale::which( ) ) == note &&
			       !rows.section_lock( ghost::Ghost::which( ) ) && !rows.hold( crosshair, settings::hold_t::on ) &&
			       model.toggle( ghost ) ) )
				return false;

			rows.set_locked_section( nullptr, nullptr );
			model.rebuild( );
			crosshair_row = row_of( model, crosshair );
			if( !( crosshair_row && !crosshair_row->m_locked && !rows.section_lock( arm_id ) &&
			       model.set_value( arm_id, "9" ) && config.integer( arm_id ) == 9 ) )
				return false;

			return true;
		}

		// a setting per feature row, what the player and p2sr_feature change, and the locks.
		bool test_feature_settings( ) {
			Config           config;
			feature_client_t client;

			if( !client.install( config ) || !feature_rows_listed( config, client ) )
				return false;

			// one list on the client's row state, as the screen has it.
			settings::SettingsModel model( config );
			model.set_row_state( member_callback< &settings::FeatureSettings::row_state >, &client.m_rows );

			const bool all = feature_rows_edit( config, client, model ) && feature_rows_approved( config, model ) &&
			                 feature_group_rows( config, client, model ) &&
			                 feature_section_lock( config, client, model );
			client.m_rows.remove( );

			return all;
		}

		// a client with every row available, in practice mode. its switch for the performance rows only tells the
		// rows, so m_values holds what was applied.
		struct queue_client_t {
			feature_values_t          m_values{ default_features( ) };
			settings::FeatureSettings m_rows;

			static void apply( void* context, feature_t which, int value, bool ) {
				static_cast< queue_client_t* >( context )->m_values[ static_cast< std::size_t >( which ) ] = value;
			}

			static bool available( void*, feature_t ) {
				return true;
			}

			static run_mode_t mode( void* ) {
				return run_mode_t::practice;
			}

			static void set_performance( void* context, bool on ) {
				queue_client_t& self = *static_cast< queue_client_t* >( context );

				for( std::size_t index = 0; index < feature_count( ); ++index ) {
					if( feature_rows( )[ index ].m_group == feature_group_t::performance )
						self.m_rows.set( static_cast< feature_t >( index ), on ? feature_rows( )[ index ].m_default : 0 );
				}
			}

			bool install( Config& config ) {
				settings::FeatureSettings::sources_t sources{ };
				sources.m_context         = this;
				sources.m_apply           = apply;
				sources.m_available       = available;
				sources.m_mode            = mode;
				sources.m_set_performance = set_performance;

				return m_rows.install( config, sources );
			}
		};

		// the row offers 1 to 2 (1 is the game's own depth): 0 is made 1, and at 1 it counts as off for the
		// switch for every performance row.
		bool test_render_queue_minimum( ) {
			queue_client_t client;

			// a config that saved 0.
			TempFolder folder{ "render_queue_minimum" };
			write_file( folder.file( config_file_name ), "version = 2\nfeature_frame_queue_depth = 0\n" );
			Config                     config;
			settings::FeatureSettings& rows   = client.m_rows;
			bool                       passed = config.load( folder.path( ) ) && client.install( config );

			// the row runs from 1 to 2, and the 0 loaded as 1.
			const auto            at   = static_cast< std::size_t >( QueuedFrames::which( ) );
			const setting_id_t    row  = config.find( "feature_frame_queue_depth" );
			const setting_id_t    all  = config.find( settings::FeatureSettings::performance_setting );
			const setting_info_t* info = config.info( row );

			passed = passed && info && info->m_minimum == 1.0 && info->m_maximum == 2.0 && config.integer( row ) == 1 &&
			         client.m_values[ at ] == 1;

			// p2sr_feature and the switch for every performance row: 0 is 1,
			// and the switch reads off with the row at 1.
			passed = passed && rows.set( QueuedFrames::which( ), 2 ) && config.integer( row ) == 2 &&
			         rows.set( QueuedFrames::which( ), 0 ) && config.integer( row ) == 1 &&
			         client.m_values[ at ] == 1 && !config.set_integer( row, 0 ) && config.integer( row ) == 1;
			passed = passed && rows.set( QueuedFrames::which( ), 2 ) && config.toggle( all ) &&
			         config.set_toggle( all, false ) && !config.toggle( all ) && config.integer( row ) == 1 &&
			         client.m_values[ at ] == 1 && config.set_toggle( all, true ) && config.toggle( all ) &&
			         config.integer( row ) == 1;

			// Reset goes back to the default, 1.
			passed = passed && rows.set( QueuedFrames::which( ), 2 ) && config.reset( row ) &&
			         config.integer( row ) == 1 && client.m_values[ at ] == 1;
			rows.remove( );

			return passed;
		}

		bool test_settings_edits( ) {
			Config config;
			add_settings_fixture( config );
			settings::SettingsModel model( config );
			model.rebuild( );

			const setting_id_t visible = config.find( "timer_visible" );
			const setting_id_t digits  = config.find( "timer_digits" );
			const setting_id_t scale   = config.find( "sample_scale" );
			const setting_id_t name    = config.find( "demo_name" );
			const setting_id_t restart = config.find( "zeta_restart" );

			const bool values = model.toggle( visible ) && !config.toggle( visible ) &&
			                    model.set_value( digits, "2" ) && config.integer( digits ) == 2 &&
			                    model.set_value( digits, "1.4" ) && config.integer( digits ) == 1 &&
			                    model.set_value( digits, "9" ) && config.integer( digits ) == 3 &&
			                    !model.set_value( digits, "x" ) && config.integer( digits ) == 3 &&
			                    model.set_value( scale, "1.25" ) &&
			                    std::fabs( config.decimal( scale ) - 1.25f ) < 1e-6f && model.set_value( name, "pb" ) &&
			                    std::strcmp( config.text( name ), "pb" ) == 0 && !model.toggle( digits ) &&
			                    model.reset( digits ) && config.integer( digits ) == 3;

			// the bind editor: escape cancels, an unbindable code keeps
			// waiting, a real key binds and ends the capture, clear unbinds.
			const bool started = model.begin_capture( restart ) && model.capturing( ) && !model.begin_capture( digits );
			const bool escaped = !model.capture_key( sdk::KEY_ESCAPE ) && !model.capturing( ) &&
			                     config.key( restart ) == 29;
			model.begin_capture( restart );
			const bool waiting = !model.capture_key( 200 ) && model.capturing( );
			const bool bound   = model.capture_key( sdk::KEY_F1 ) && !model.capturing( ) &&
			                   config.key( restart ) == sdk::KEY_F1;
			const bool cleared = model.clear_key( restart ) && config.key( restart ) == sdk::KEY_NONE;

			return values && started && escaped && waiting && bound && cleared;
		}

		// a number field: typing only edits its text; Enter, or leaving after an edit, commits it, clamped into range.
		// text that isn't a number changes nothing.
		bool test_settings_typed_numbers( ) {
			bool       edited{ };
			const bool typing = !commit_now( field_event_t::typed, edited ) && edited &&
			                    !commit_now( field_event_t::typed, edited ) && edited;
			const bool enter = commit_now( field_event_t::enter, edited ) && !edited &&
			                   !commit_now( field_event_t::left, edited ) && !edited;
			const bool left = !commit_now( field_event_t::typed, edited ) &&
			                  commit_now( field_event_t::left, edited ) && !edited &&
			                  !commit_now( field_event_t::left, edited );

			Config config;
			add_settings_fixture( config );
			config.add( { "tiny", "client", "Timer", "Tiny", "A small range.", setting_type_t::decimal, 0.05, 0.0, 0.1,
			              nullptr } );
			settings::SettingsModel model( config );
			model.rebuild( );

			const setting_id_t digits = config.find( "timer_digits" );
			const setting_id_t scale  = config.find( "sample_scale" );
			const setting_id_t tiny   = config.find( "tiny" );

			const auto same    = []( float value, float expected ) { return std::fabs( value - expected ) < 1e-6f; };
			const bool partial = !model.set_value( scale, "-" ) && !model.set_value( scale, "" ) &&
			                     !model.set_value( scale, "." ) && same( config.decimal( scale ), 1.0f );
			const bool decimal = model.set_value( scale, "1." ) && same( config.decimal( scale ), 1.0f ) &&
			                     model.set_value( scale, "0.75" ) && same( config.decimal( scale ), 0.75f ) &&
			                     model.set_value( scale, "-0.5" ) && same( config.decimal( scale ), 0.5f ) &&
			                     model.set_value( scale, "99" ) && same( config.decimal( scale ), 2.0f ) &&
			                     model.set_value( tiny, "5" ) && config.decimal( tiny ) <= 0.1f &&
			                     config.decimal( tiny ) > 0.0999f && model.set_value( tiny, "-0.5" ) &&
			                     !std::signbit( config.decimal( tiny ) ) && model.set_value( tiny, "-0" ) &&
			                     !std::signbit( config.decimal( tiny ) ) && config.decimal( tiny ) == 0.0f;
			const bool whole = model.set_value( digits, "-3" ) && config.integer( digits ) == 0 &&
			                   model.set_value( digits, "2.6" ) && config.integer( digits ) == 3;

			model.reveal( scale );
			const settings::row_t* row = settings_row( model, "HUD scale" );

			return typing && enter && left && partial && decimal && whole && row &&
			       std::strcmp( row->m_value, "2" ) == 0;
		}

		// what a HUD element shows and where belongs to the layout editor: its older settings are state now, so no
		// section or search lists them; the HUD's other settings stay.
		bool test_settings_placement_rows( ) {
			Config           config;
			Ui               ui;
			hud::HudRegistry registry;
			registry.install( ui, &config );
			registry.add( { "timer", "screens/hud/timer.rml", "Timer", 0.025f, 0.044f, true } );
			config.add( { "hud_example", "client", "HUD", "Example HUD row", "Another HUD setting.",
			              setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			settings::SettingsModel model( config );
			model.rebuild( );
			std::size_t hud = 0;
			while( hud < *model.section_count( ) && std::strcmp( model.sections( )[ hud ].m_label, "HUD" ) != 0 )
				++hud;

			const bool shown = model.select( hud ) && settings_row( model, "Example HUD row" ) &&
			                   !settings_row( model, "Timer" ) && !settings_row( model, "Timer (Challenge mode)" ) &&
			                   !settings_row( model, "Timer_anchor" ) && !settings_row( model, "Timer_x" );
			const settings::search_page_t pages[]{ { "Client", -1, list_source( model ) } };
			settings::SettingsSearch      search;
			search.run( "timer", pages, 1 );
			const bool searched = *search.result_count( ) == 0 && config.find( "hud.cm.timer" ) != invalid_setting &&
			                      config.find( "hud_timer_anchor" ) != invalid_setting;

			return shown && searched;
		}

		// a mod's entry and heading show its manifest name, from its switch
		// on the Mods page; a mod without one shows its id.
		bool test_settings_mod_names( ) {
			Config config;
			add_settings_fixture( config );
			config.add( { "mods.zeta", "client", "Mods", "Zeta Tools", "Loads this mod when the client starts.",
			              setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			settings::SettingsModel model( config, true );

			const bool listed  = model.show_page( "mods" ) && sections_outline( model ) == "0:alpha|1:Zeta Tools|";
			const bool heading = settings_outline( model ).find( "0:Zeta Tools|1:Display|2:Show zeta|" ) !=
			                     std::string::npos;
			const settings::search_page_t pages[]{ { "Mods", 0, list_source( model ) } };
			settings::SettingsSearch      search;
			search.run( "zeta", pages, 1 );
			const bool searched = search_outline( search ).rfind( "0:Mods|1:Zeta Tools|2:Show zeta|", 0 ) == 0;

			return listed && heading && searched;
		}

		// settings are the same in every game mode: the screen offers no
		// profile selector and marks no row as per profile.
		bool test_settings_no_profiles( ) {
			const std::string document = read_text( fixture_path( "../src/ui/screens/settings/settings.rml" ) );
			return document.find( "settings-list" ) != std::string::npos &&
			       document.find( "profile" ) == std::string::npos && document.find( "Fullgame" ) == std::string::npos;
		}

		// each click action gets its kind of sound, and the first in
		// precedence plays when several were asked for.
		bool test_ui_sound_picks( ) {
			const bool picks = click_sound( "back()", false, false ) == ui_sound_t::back &&
			                   click_sound( "action('close')", false, false ) == ui_sound_t::back &&
			                   click_sound( "cancel_reset()", false, false ) == ui_sound_t::back &&
			                   click_sound( "leave()", false, false ) == ui_sound_t::back &&
			                   click_sound( "cancel_quit()", false, false ) == ui_sound_t::back &&
			                   click_sound( "value_close()", false, false ) == ui_sound_t::back &&
			                   click_sound( "invite_dismiss()", false, false ) == ui_sound_t::back &&
			                   click_sound( "step(row.id, 1)", false, false ) == ui_sound_t::step &&
			                   click_sound( "map_step(-1)", false, false ) == ui_sound_t::step &&
			                   click_sound( "speed(1)", false, false ) == ui_sound_t::step &&
			                   click_sound( "select(3)", false, false ) == ui_sound_t::click &&
			                   click_sound( "backup()", false, false ) == ui_sound_t::click &&
			                   click_sound( nullptr, false, false ) == ui_sound_t::click &&
			                   click_sound( "option_step(option.index, 1)", true, false ) == ui_sound_t::toggle_on &&
			                   click_sound( "toggle(row.id)", true, true ) == ui_sound_t::toggle_off;
			bool files = true;

			for( std::size_t index = 0; index < ui_sound_count; ++index ) {
				const std::string file = ui_sound_file( static_cast< ui_sound_t >( index ) );
				files                  = files && file.rfind( "ui/", 0 ) == 0 && file.size( ) > 7 &&
				        file.compare( file.size( ) - 4, 4, ".wav" ) == 0 &&
				        ui_sound_name( static_cast< ui_sound_t >( index ) )[ 0 ] != '\0';
			}

			ui_sound_t first{ };
			const bool order = !first_sound( 0, first ) &&
			                   first_sound( ( 1u << static_cast< int >( ui_sound_t::hover ) ) |
			                                    ( 1u << static_cast< int >( ui_sound_t::click ) ),
			                                first ) &&
			                   first == ui_sound_t::click;

			return picks && files && order;
		}

		// the sounds a UiSounds asked its player for.
		struct played_sounds_t {
			std::size_t m_count{ };
			ui_sound_t  m_sound{ };
			float       m_volume{ };

			static void play( void* context, ui_sound_t sound, const char*, float volume ) {
				played_sounds_t& played = *static_cast< played_sounds_t* >( context );
				++played.m_count;
				played.m_sound  = sound;
				played.m_volume = volume;
			}

			// does the pending request play this one sound?
			bool plays( UiSounds& sounds, ui_sound_t sound ) {
				const std::size_t before = m_count;
				sounds.play_pending( );

				return m_count == before + 1 && m_sound == sound;
			}

			bool silent( UiSounds& sounds ) {
				const std::size_t before = m_count;
				sounds.play_pending( );

				return m_count == before;
			}
		};

		// a volume past the end is clamped; volume 0 and off are silent.
		bool sound_volume_and_off( UiSounds& sounds, played_sounds_t& played ) {
			// louder than full plays at full.
			sounds.set_volume( 2.0f );
			sounds.request( ui_sound_t::back, 7.0 );
			const bool clamped = played.plays( sounds, ui_sound_t::back ) && played.m_volume == 1.0f;

			// nothing at volume 0.
			sounds.set_volume( 0.0f );
			sounds.request( ui_sound_t::back, 8.0 );
			const bool muted = played.silent( sounds );

			// nothing while off.
			sounds.set_volume( 0.5f );
			sounds.set_enabled( false );
			sounds.request( ui_sound_t::error, 9.0 );
			const bool off = played.silent( sounds );

			// on again, at the volume set.
			sounds.set_enabled( true );
			sounds.request( ui_sound_t::success, 10.0 );
			const bool on = played.plays( sounds, ui_sound_t::success ) && played.m_volume == 0.5f;

			return clamped && muted && off && on;
		}

		// hovers are spaced out, a screen's sound needs a press just before and no other sound, one sound plays
		// a frame, and off or at volume 0 nothing plays.
		bool test_ui_sound_requests( ) {
			played_sounds_t played;
			UiSounds        sounds;
			sounds.set_player( played_sounds_t::play, &played );

			// hovers close together play once.
			sounds.request( ui_sound_t::hover, 1.0 );
			const bool hover = played.plays( sounds, ui_sound_t::hover );
			sounds.request( ui_sound_t::hover, 1.05 );
			const bool hover_spaced = played.silent( sounds );
			sounds.request( ui_sound_t::hover, 1.2 );
			const bool hover_again = played.plays( sounds, ui_sound_t::hover );

			// opening needs a press just before.
			sounds.request( ui_sound_t::open, 2.0 );
			const bool open_unpressed = played.silent( sounds );
			sounds.note_press( 3.0 );
			sounds.request( ui_sound_t::open, 3.1 );
			const bool open_pressed = played.plays( sounds, ui_sound_t::open );
			// a close right after a click stays silent.
			sounds.note_press( 4.0 );
			sounds.request( ui_sound_t::click, 4.0 );
			const bool click = played.plays( sounds, ui_sound_t::click );
			sounds.request( ui_sound_t::close, 4.1 );
			const bool close_after_click = played.silent( sounds );

			// two requests in one frame play one sound.
			sounds.request( ui_sound_t::hover, 6.0 );
			sounds.request( ui_sound_t::toggle_on, 6.0 );
			const bool one_a_frame = played.plays( sounds, ui_sound_t::toggle_on ) && played.silent( sounds );

			return hover && hover_spaced && hover_again && open_unpressed && open_pressed && click &&
			       close_after_click && one_a_frame && sound_volume_and_off( sounds, played );
		}

		// Settings > Audio's two rows are client settings the Settings
		// list leaves to the Audio page, served and set by their command names.
		bool test_menu_sound_settings( ) {
			Config               config;
			UiSounds             sounds;
			settings::MenuSounds menu_sounds;

			// installed, both rows start at their defaults.

			if( !menu_sounds.install( config, sounds ) )
				return false;

			float      value{ };
			const bool defaults = sounds.enabled( ) && sounds.volume( ) == default_menu_volume &&
			                      menu_sounds.value( settings::MenuSounds::enabled_command, value ) && value == 1.0f;

			// set by command name; the volume is clamped, bad input refused.
			const bool off = menu_sounds.set( settings::MenuSounds::enabled_command, "0" ) && !sounds.enabled( ) &&
			                 menu_sounds.value( settings::MenuSounds::enabled_command, value ) && value == 0.0f;
			const bool volume = menu_sounds.set( settings::MenuSounds::volume_command, "1.5" ) &&
			                    sounds.volume( ) == 1.0f &&
			                    menu_sounds.set( settings::MenuSounds::volume_command, "0.25" ) &&
			                    menu_sounds.value( settings::MenuSounds::volume_command, value ) && value == 0.25f;
			const bool refused = !menu_sounds.set( settings::MenuSounds::volume_command, "loud" ) &&
			                     !menu_sounds.set( "volume", "1" ) && !menu_sounds.value( "volume", value );

			// the Settings list leaves the row to the Audio page, and it goes with removal.
			const setting_info_t* info     = config.info( config.find( menu_sounds_setting ) );
			const bool            unlisted = info && !settings::SettingsModel::listed( *info );
			menu_sounds.remove( );
			const bool removed = !menu_sounds.value( settings::MenuSounds::enabled_command, value );

			return defaults && off && volume && refused && unlisted && removed;
		}

		// General's About shows the client's version and the folder with the player's files as rows, added once even when
		// installed again.
		bool test_settings_about( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen screen( config, ui );
			settings::AboutRows      about;

			const char* folder = "C:/Data/P2SR Client";
			if( !screen.install( ) || !about.install( config, screen, version( ), folder ) )
				return false;

			// both are kept, and the rows are General's, the page after the empty Favourites.
			const bool shown = std::string( about.version( ) ) == std::string{ "P2SR Client " } + version( ) &&
			                   std::strcmp( about.folder( ), folder ) == 0;
			screen.show_list_page( 1 );
			const bool page = screen.model( ).page_count( ) == 2 &&
			                  settings_outline( screen.model( ) ).find( "0:About|2:P2SR Client " ) != std::string::npos;

			const std::size_t rows  = *screen.model( ).row_count( );
			const bool        again = about.install( config, screen, version( ), "" ) && *screen.model( ).row_count( ) == rows;
			about.remove( );

			if( !( shown && page && again ) )
				std::printf( "\n  shown=%d page=%d again=%d (%s, %s)\n", shown, page, again, about.version( ),
				             settings_outline( screen.model( ) ).c_str( ) );

			return shown && page && again;
		}

		// a picture behind it at the main menu; in a map the paused game.
		bool test_settings_backdrop( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen screen( config, ui );
			bool                     in_map = true;

			screen.set_in_map( []( void* flag ) { return *static_cast< const bool* >( flag ); }, &in_map );
			if( !screen.install( ) || !screen.open( ) )
				return false;

			const bool game = screen.over_game( );
			screen.close( );
			in_map = false;

			return screen.open( ) && game && !screen.over_game( );
		}

		// the list always has a picked row: its first, then the one the mouse is over or the keys move to.
		bool test_picked_row( ) {
			Ui     ui;
			Config config;
			add_settings_fixture( config );
			settings::SettingsScreen screen( config, ui );
			if( !screen.install( ) || !screen.open( ) )
				return false;

			// the page after the empty Favourites.
			screen.show_list_page( 1 );

			const settings::SettingsModel& model  = screen.model( );
			const settings::row_t*         first  = model.focused_row( );
			const bool                     starts = first && first->m_id == screen.picked( ) && !model.showing_focus( ) &&
			                    std::strcmp( screen.about_text( ), first->m_description ) == 0;

			// its own row on another page.
			const auto before = screen.picked( );
			const bool turned = screen.show_list_page( 2 ) && screen.picked( ) != before && screen.picked( ) >= 0;

			// the mouse, and a key from there.
			const auto last = static_cast< setting_id_t >( screen.picked( ) );
			screen.key( ui_key::end );
			const auto end = screen.picked( );
			screen.hover_row( last );
			const bool hovered = screen.picked( ) == static_cast< std::int32_t >( last ) && !model.showing_focus( );

			if( !( starts && turned && end >= 0 && hovered ) )
				std::printf( "\n  starts=%d turned=%d end=%d hovered=%d\n", starts, turned, end, hovered );

			return starts && turned && end >= 0 && hovered;
		}

		// the crosshair's preview is beside each page that shows one of its settings.
		bool test_crosshair_preview( ) {
			Ui     ui;
			Config config;
			add_settings_fixture( config );
			config.add( { "quickhud_blue", "client", "Crosshair", "Blue portal colour", "", setting_type_t::text, 0.0, 0.0, 0.0,
			              "#40A0FF" } );
			const setting_id_t       style = config.add( { "quickhud_style", "client", "Crosshair", "Style", "", setting_type_t::text,
			                                               0.0, 0.0, 0.0, "bars" } );
			settings::SettingsScreen screen( config, ui );
			if( !screen.install( ) || !screen.open( ) )
				return false;

			// its own page, once there is a picture.
			const bool without = screen.select_section( "Portal indicator" ) && !screen.preview_shown( );
			screen.set_preview( "?p2sr/image/preview", 22 );
			const bool home = screen.preview_shown( );

			// Favourites with one of them, until it is of no use.
			const bool none = screen.show_list_page( 0 ) && !screen.preview_shown( );
			screen.turn_favourite( config.find( "quickhud_blue" ) );
			const bool favourite = screen.preview_shown( );
			config.set_text( style, "portal2" );
			const bool unused = !screen.preview_shown( );
			config.set_text( style, "bars" );

			const bool other = screen.select_section( "Full game timer" ) && !screen.preview_shown( );

			if( !( without && home && none && favourite && unused && other ) )
				std::printf( "\n  without=%d home=%d none=%d favourite=%d unused=%d other=%d\n", without, home, none, favourite,
				             unused, other );

			return without && home && none && favourite && unused && other;
		}

		// what the hint says on a setting's row; "" when no page shows it.
		std::string row_hint( settings::SettingsScreen& screen, setting_id_t setting ) {
			for( std::int32_t page = 0; screen.show_list_page( page ); ++page ) {
				if( !row_of( screen.model( ), setting ) )
					continue;

				screen.hover_row( setting );
				return screen.about_does( );
			}

			return "";
		}

		// the hints name what the picked row's key does, and typing while the changed-by-place list shows searches
		// every setting again.
		bool test_row_hints( ) {
			Ui     ui;
			Config config;
			add_settings_fixture( config );
			settings::SettingsScreen screen( config, ui );
			if( !screen.install( ) || !screen.open( ) )
				return false;

			const bool toggles = row_hint( screen, config.find( "timer_visible" ) ) == "Switch";
			const bool numbers = row_hint( screen, config.find( "timer_digits" ) ) == "Change";
			const bool texts   = row_hint( screen, config.find( "demo_name" ) ).empty( );

			screen.set_by_place( true );
			const bool listed = screen.by_place( );
			screen.set_query( "timer" );
			const bool searches = !screen.by_place( );

			if( !( toggles && numbers && texts && listed && searches ) )
				std::printf( "\n  toggles=%d numbers=%d texts=%d listed=%d searches=%d\n", toggles, numbers, texts, listed,
				             searches );

			return toggles && numbers && texts && listed && searches;
		}

		// picking a sub-section jumps there, and Page Up and Down walk over the pages' ends.
		bool subsection_jumps_and_turns( Ui& ui, settings::SettingsScreen& screen, ui_model_t video, ui_model_t mods ) {
			// each page is one scrolling list: picking a sub-section jumps there smoothly, a row kept in view; the
			// scroll's own sub-section moves only the highlight; a page that opens is there at once.
			const settings::page_jump_t start = screen.page_jump( video );
			screen.set_subsection( video, 1, 7 );
			const settings::page_jump_t to = screen.page_jump( video );

			const bool jumps = start.m_instant && to.m_serial == start.m_serial + 1 && to.m_section == 1 &&
			                   to.m_row == 7 && !to.m_instant && screen.subsection( video ) == 1;
			screen.spy_subsection( video, 2 );
			const bool spied = screen.subsection( video ) == 2 && screen.page_jump( video ).m_serial == to.m_serial;

			// Page Up and Page Down past a page's ends: the page before at
			// its last sub-section (the empty favourites before the first
			// page), the one after at its first.
			const bool counted = screen.set_page_sections( "video", 3 ) && !screen.set_page_sections( "none", 1 );
			const bool back    = screen.turn_from( "audio", -1 ) && ui.showing( "sample_video" ) &&
			                  !ui.showing( "sample_mods" ) && screen.subsection( video ) == 2 &&
			                  screen.page_jump( video ).m_section == 2 && screen.page_jump( video ).m_instant;
			const bool on = screen.turn_from( "video", 1 ) && ui.showing( "sample_mods" ) &&
			                screen.subsection( mods ) == 0 && !screen.turn_from( "none", 1 );
			const bool top = screen.turn_from( "video", -1 ) && screen.model( ).page( ) == 0 &&
			                 screen.model( ).lists_favourites( 0 ) && screen.model( ).empty( );
			const bool list = screen.turn_from( "audio", 1 ) && ui.showing( settings::SettingsScreen::screen_id ) &&
			                  std::strcmp( screen.model( ).pages( )[ screen.model( ).page( ) ].m_id, "hud" ) == 0 &&
			                  screen.model( ).selected( ) == 0;
			const bool walked = jumps && spied && counted && back && on && top && list;

			if( !walked )
				std::printf( "\n  jumps=%d spied=%d counted=%d back=%d on=%d top=%d list=%d\n", jumps, spied, counted,
				             back, on, top, list );

			return walked;
		}

		// each page's document lists its sub-sections under its own entry
		// (Mods lists its mods there, all of them in one list).
		bool documents_list_subsections( ) {
			bool listed = true;

			for( const char* path : { "../src/ui/screens/game_options/game_options.rml",
			                          "../src/ui/screens/triggers/triggers.rml", "../src/ui/screens/mods/mods.rml" } ) {
				const std::string document = read_text( fixture_path( path ) );
				listed                     = listed && document.find( "nav-sections" ) != std::string::npos &&
				         document.find( "subsection" ) != std::string::npos &&
				         document.find( "<scroll-spy" ) != std::string::npos &&
				         document.find( "spy-section" ) != std::string::npos;
			}

			return listed;
		}

		// every page under the navigation highlights one sub-section, kept by its own model, as the
		// list does; a model given back frees its slot.
		bool test_settings_subsections( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen screen( config, ui );
			add_settings_fixture( config );

			// two pages that share the navigation.
			const ui_model_t video = ui.create_model( "sample_video" );
			const ui_model_t mods  = ui.create_model( "sample_mods" );
			if( !screen.install( ) || !screen.bind_navigation( video ) || !screen.bind_navigation( mods ) ||
			    !screen.add_page( "video", "Video", "sample_video" ) ||
			    !screen.add_page( "audio", "Audio", "sample_mods" ) )
				return false;

			// every page starts at the first one.
			const bool first = screen.subsection( video ) == 0 && screen.subsection( mods ) == 0;

			// each page keeps the one picked for it.
			screen.set_subsection( video, 2 );
			screen.set_subsection( mods, -1 );
			const bool picked = screen.subsection( video ) == 2 && screen.subsection( mods ) == 0;

			// opening a page starts it at the one asked for.
			const bool opened = screen.show( 1, 3 ) && screen.subsection( mods ) == 3 && screen.show( 0 ) &&
			                    screen.subsection( video ) == 0 && !screen.show( 2, 1 );
			const bool walked = subsection_jumps_and_turns( ui, screen, video, mods );

			// an unbound model frees its slot for another.
			screen.unbind_navigation( video );
			const ui_model_t other = ui.create_model( "sample_other" );
			const bool       freed = screen.subsection( video ) == -1 && screen.bind_navigation( other ) &&
			                   screen.subsection( other ) == 0 && screen.subsection( mods ) == 0;

			const bool listed = documents_list_subsections( );

			ui.destroy_model( video );
			ui.destroy_model( mods );
			ui.destroy_model( other );

			if( !( first && picked && opened && walked && freed && listed ) )
				std::printf( "\n  first=%d picked=%d opened=%d walked=%d freed=%d listed=%d\n", first, picked, opened,
				             walked, freed, listed );

			return first && picked && opened && walked && freed && listed;
		}

		// - and + move a number by its step and stop at the range's ends.
		bool test_settings_steps( ) {
			Config config;
			add_settings_fixture( config );
			settings::SettingsModel model( config );
			model.rebuild( );

			// whole numbers step by one and stop at the end.
			const setting_id_t digits = config.find( "timer_digits" );
			const setting_id_t scale  = config.find( "sample_scale" );

			const bool whole = model.step( digits, -1 ) && config.integer( digits ) == 2 && model.step( digits, 1 ) &&
			                   model.step( digits, 1 ) && config.integer( digits ) == 3;

			// 0.5 to 2 steps automatically, never more than crosses it in
			// 30 presses: 0.05s.
			model.select_page( 1 );

			const bool decimal = model.step( scale, 1 ) && std::fabs( config.decimal( scale ) - 1.05f ) < 1e-6f &&
			                     model.step( scale, -1 ) && model.step( scale, -1 ) &&
			                     std::fabs( config.decimal( scale ) - 0.95f ) < 1e-6f;

			for( int press = 0; press < 40; ++press )
				model.step( scale, -1 );

			return whole && decimal && std::fabs( config.decimal( scale ) - 0.5f ) < 1e-6f &&
			       !model.step( config.find( "demo_name" ), 1 );
		}

		constexpr test_t tests[]{
		    { "settings sections", test_settings_sections },
		    { "settings layout", test_settings_layout },
		    { "scroll spy", test_scroll_spy },
		    { "popup kept on screen", test_popup_top },
		    { "settings rows", test_settings_rows },
		    { "settings feature reason", test_feature_reason },
		    { "settings feature rows", test_feature_settings },
		    { "settings render queue minimum", test_render_queue_minimum },
		    { "settings edits", test_settings_edits },
		    { "settings typed numbers", test_settings_typed_numbers },
		    { "settings placement rows", test_settings_placement_rows },
		    { "settings mod names", test_settings_mod_names },
		    { "settings no profiles", test_settings_no_profiles },
		    { "settings subsections", test_settings_subsections },
		    { "settings about", test_settings_about },
		    { "settings backdrop", test_settings_backdrop },
		    { "settings picked row", test_picked_row },
		    { "settings crosshair preview", test_crosshair_preview },
		    { "settings row hints", test_row_hints },
		    { "ui sound picks", test_ui_sound_picks },
		    { "ui sound requests", test_ui_sound_requests },
		    { "settings menu sounds", test_menu_sound_settings },
		    { "settings steps", test_settings_steps },
		};
	}

	const add_tests_t add{ tests };
}
