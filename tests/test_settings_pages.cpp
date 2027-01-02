#include "callback.h"
#include "config.h"
#include "game_display.h"
#include "game_options/game_options_model.h"
#include "game_options_test_support.h"
#include "latency_rows.h"
#include "settings/session_rows.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "settings_test_support.h"
#include "tests.h"
#include "ui_test_support.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

// where Settings shows each row (settings_layout.h): every one the client and the game have on exactly one page, and
// the Session settings panel's in its own order.
namespace p2sr::tests {
	namespace {
		using names_t = std::vector< std::string >;

		// a row's own section here, which the layout doesn't know: one it doesn't place shows under this heading.
		constexpr const char* unplaced{ "Unplaced" };

		// every row the client adds beside the feature table's, by its setting's name.
		constexpr const char* client_rows[]{
		    // the timers and restarts.
		    "timer_compare",
		    "auto_restart_margin",
		    "fullgame_category",
		    "fullgame_chapter_splits",
		    "fullgame_experimental",
		    "fullgame_start",
		    "fullgame_chapter_betsrighter",
		    "fullgame_chapter_fly",
		    "triggers_base_updates",

		    // practice.
		    "savestate_slot",
		    "bookmark_slot",
		    "guest_bookmarks",
		    "guest_savestates",
		    "instant_restart_lead",
		    "tool_noclip",
		    "tool_timescale",
		    "practice_timescale",
		    "trigger_view_every_trigger",
		    "tool_editors",
		    "tool_recorded_partner",
		    "recorded_partner_robot",
		    "takeover_point",
		    "takeover_lead_in",
		    "recorded_partner_timing",
		    "ehm_slot",
		    "ehm_serial",

		    // viewsnaps and coop.
		    "viewsnap_auto_arm",
		    "viewsnap_hint",
		    "viewsnap_auto_divider",
		    "viewsnap_divider",
		    "viewsnaps_base_updates",
		    "coop_remote_view",
		    "chat_line_seconds",

		    // the picture, the crosshair and the walk.
		    "fullbright",
		    "fullbright_brightness",
		    "slow_walk_speed",
		    "hud_scale",
		    "crosshair_style",
		    "crosshair_colour",
		    "crosshair_size",
		    "crosshair_gap",
		    "crosshair_line_thickness",
		    "crosshair_outline",
		    "crosshair_resolution_scale",
		    "crosshair_scaling",
		    "quickhud_style",
		    "quickhud_blue",
		    "quickhud_orange",

		    // demos, boards and imports.
		    "demos_keep",
		    "workshop_maps_gb",
		    "demo_commands_block",
		    "demo_commands_blocked",
		    "cm_finish_board_start",
		    "speedrun_name",
		    "leaderboard_old_fallback",
		    "leaderboard_demo_cache_mb",
		    "tool_checklist",
		    "tool_board_account",
		    "board_submit",
		    "tool_sar_import",
		    "tool_board_import",
		    "livesplit_import",

		    // the client itself.
		    "interface_scale",
		    "confirm_mode_switch",
		    "startup_film_volume",
		    "console_height",
		    "console_notify_lines",
		    "console_notify_time",
		    "console_hide_known",
		    "console_own_filters",
		    "console_details",
		    "update_check",
		    "update_install",
		    "update_prereleases",
		    "about_client",
		    "about_folder",
		    "about_licence",
		};

		// the client's work on the game's picture, and whether it is in.
		DisplayAdjustments GameDisplay::* g_adjustments{ };
		bool DisplayAdjustments::* g_installed{ };

		// settings as the client has them, with every row it could show; and the game's options.
		struct all_rows_t {
			fake_client_t     m_client;
			options_bench_t   m_bench;
			Config&           m_config{ m_bench.m_client.config( ) };
			FeatureSettings   m_features;
			LatencyRows       m_latency;
			GameOptionsModel& m_options{ m_bench.m_model };

			bool install( ) {
				FeatureSettings::sources_t sources = m_client.sources( );
				sources.m_set_performance          = []( void*, bool ) {};

				bool added = m_features.install( m_config, sources ) && m_latency.add( m_config );
				for( const char* name : client_rows )
					added = added && m_config.add( { name, "client", unplaced, name, "", setting_type_t::toggle, 0.0,
					                                 0.0, 0.0, nullptr } ) != invalid_setting;

				// the switches other rows show under.
				for( const char* name : { "feature_auto_restart", "fullbright" } )
					m_config.set_toggle( m_config.find( name ), true );

				// a game with every option.
				for( std::size_t option = 0; option < GameOptionsModel::option_count( ); ++option )
					m_bench.m_game.m_variables[ m_options.name_of( option ) ] = "1";

				// Intensity is the client's own, there once it works on the game's picture.
				m_bench.m_client.get< GameDisplay >( ).*g_adjustments.*g_installed = true;
				m_options.refresh( );

				return added;
			}

			~all_rows_t( ) {
				m_features.remove( );
			}
		};

		// the names of the page's rows, in its order.
		void add_rows( const Config& config, const SettingsModel& model, names_t& names ) {
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const row_t& row     = model.rows( )[ index ];
				const auto   setting = static_cast< setting_id_t >( row.m_id );

				if( !row.is( row_kind_t::setting ) || fold_row( setting ) )
					continue;

				names.emplace_back( game_row( setting ) ? row.m_name : config.info( setting )->m_name );
			}
		}

		// every row Settings has to show.
		names_t rows_to_show( const all_rows_t& all ) {
			names_t names;

			for( setting_id_t setting = 0; setting < all.m_config.count( ); ++setting ) {
				const setting_info_t& info = *all.m_config.info( setting );
				if( SettingsModel::listed( info ) && !hidden_row( info.m_name ) && !off_settings( info ) )
					names.emplace_back( info.m_name );
			}

			for( std::size_t option = 0; option < GameOptionsModel::option_count( ); ++option ) {
				std::size_t found{ };
				if( all.m_options.find_row( all.m_options.name_of( option ), found ) )
					names.emplace_back( all.m_options.name_of( option ) );
			}

			return names;
		}

		// every row its pages show: the list's, then those with a document of their own.
		names_t rows_on_pages( all_rows_t& all ) {
			names_t names;

			SettingsModel list( all.m_config );
			list.set_game_rows( &all.m_options );
			list.rebuild( );
			for( std::size_t page = 0; page < list.page_count( ); ++page ) {
				list.select_page( page );
				add_rows( all.m_config, list, names );
			}

			SettingsModel own( all.m_config, true );
			own.set_game_rows( &all.m_options );
			for( const layout_page_t& page : layout_pages ) {
				if( page.m_own && !page.m_hidden && own.show_page( page.m_id ) )
					add_rows( all.m_config, own, names );
			}

			return names;
		}

		// what one list has more often than the other.
		void print_missing( const char* text, const names_t& from, const names_t& in ) {
			names_t missing;
			std::set_difference( from.begin( ), from.end( ), in.begin( ), in.end( ), std::back_inserter( missing ) );

			for( const std::string& name : missing )
				std::printf( "\n  %s: %s\n", text, name.c_str( ) );
		}

		// every setting with a row is on exactly one page of Settings.
		bool test_every_row_once( ) {
			all_rows_t all;
			if( !all.install( ) )
				return false;

			names_t expected = rows_to_show( all );
			names_t shown    = rows_on_pages( all );
			std::sort( expected.begin( ), expected.end( ) );
			std::sort( shown.begin( ), shown.end( ) );

			print_missing( "on no page", expected, shown );
			print_missing( "on a page too often", shown, expected );

			return !expected.empty( ) && shown == expected;
		}

		// how a section of the HUD page shows, by its rows' names: those not folded away.
		std::string open_rows( SettingsModel& model, const Config& config, const char* first ) {
			std::string       rows;
			const std::size_t count   = *model.row_count( );
			bool              section = false;

			for( std::size_t index = 0; index < count; ++index ) {
				const row_t& row = model.rows( )[ index ];

				if( row.is( row_kind_t::owner ) ) {
					section = false;
					continue;
				}

				const bool  setting = row.is( row_kind_t::setting );
				const auto* info    = setting ? config.info( static_cast< setting_id_t >( row.m_id ) ) : nullptr;
				section             = section || ( info && std::strcmp( info->m_name, first ) == 0 );
				if( !section || row.m_folded )
					continue;

				rows += info ? info->m_label : row.m_label;
				rows += '|';
			}

			return rows;
		}

		// the crosshair's and the indicator's settings show only where they do something with the style.
		struct style_rows_t {
			bool        m_on;
			const char* m_style;
			const char* m_hud;
			const char* m_crosshair_rows;
			const char* m_indicator_rows;
		};

		constexpr style_rows_t style_rows[]{
		    { true, "portal2", "portal2", "Crosshair|Style|Size|Scale with resolution|", "Portal indicator|Style|" },
		    { true, "classic", "bars",
		      "Crosshair|Style|Colour|Arm length|Gap|Thickness|Outline|Scale with resolution|Scaling|",
		      "Portal indicator|Style|Blue portal colour|Orange portal colour|" },
		    { true, "dot", "portal2", "Crosshair|Style|Colour|Thickness|Outline|Scale with resolution|Scaling|",
		      "Portal indicator|Style|" },
		    { true, "picture:ring", "pictures:pads",
		      "Crosshair|Style|Colour|Size|Outline|Scale with resolution|Scaling|",
		      "Portal indicator|Style|" },
		    { false, "classic", "bars", "Crosshair|", "Portal indicator|" },
		};

		bool test_rows_of_styles( ) {
			static constexpr setting_choice_t styles[]{
			    { "portal2", "" }, { "classic", "" }, { "dot", "" }, { "picture:ring", "" } };
			static constexpr setting_choice_t sets[]{ { "portal2", "" }, { "bars", "" }, { "pictures:pads", "" } };

			Config     config;
			const auto add = [ & ]( const char* name, const char* label, setting_type_t type, double value = 0.0 ) {
				return config.add( { name, "client", "Crosshair", label, "", type, value, 0.0, 256.0, "" } );
			};

			const auto add_style = [ & ]( const char* name, const setting_choice_t* choices, std::size_t count ) {
				return config.add( { name, "client", "Crosshair", "Style", "", setting_type_t::choice, 0.0, 0.0, 0.0,
				                     "portal2", choices, count } );
			};

			const setting_id_t crosshair = add( "feature_crosshair", "Crosshair", setting_type_t::toggle, 1.0 );
			const setting_id_t indicator = add( "feature_portal_indicator", "Portal indicator", setting_type_t::toggle, 1.0 );
			const setting_id_t style     = add_style( "crosshair_style", styles, std::size( styles ) );
			const setting_id_t hud       = add_style( "quickhud_style", sets, std::size( sets ) );

			add( "crosshair_colour", "Colour", setting_type_t::text );
			add( "crosshair_size", "Arm length", setting_type_t::decimal );
			add( "crosshair_gap", "Gap", setting_type_t::decimal );
			add( "crosshair_line_thickness", "Thickness", setting_type_t::decimal );
			add( "crosshair_outline", "Outline", setting_type_t::decimal );
			add( "crosshair_resolution_scale", "Scale with resolution", setting_type_t::toggle );
			add( "crosshair_scaling", "Scaling", setting_type_t::text );
			add( "feature_crosshair_pixels", "Size", setting_type_t::integer, 21.0 );
			add( "quickhud_blue", "Blue portal colour", setting_type_t::text );
			add( "quickhud_orange", "Orange portal colour", setting_type_t::text );

			SettingsModel model{ config };
			bool          passed = true;

			for( const style_rows_t& row : style_rows ) {
				config.set_toggle( crosshair, row.m_on );
				config.set_toggle( indicator, row.m_on );
				config.set_text( style, row.m_style );
				config.set_text( hud, row.m_hud );
				model.rebuild( );

				const std::string crosshair_rows = open_rows( model, config, "feature_crosshair" );
				const std::string indicator_rows = open_rows( model, config, "feature_portal_indicator" );
				if( crosshair_rows == row.m_crosshair_rows && indicator_rows == row.m_indicator_rows )
					continue;

				std::printf( "%s: %s %s\n", row.m_style, crosshair_rows.c_str( ), indicator_rows.c_str( ) );
				passed = false;
			}

			return passed;
		}

		// the crosshair's size is found by its section, and by the name it had.
		bool test_crosshair_size_found( ) {
			Config config;
			config.add( { "feature_crosshair", "client", "Crosshair", "Crosshair", "", setting_type_t::toggle, 1.0, 0.0, 0.0,
			              nullptr } );
			config.add( { "feature_crosshair_pixels", "client", "Crosshair", "Size", "", setting_type_t::integer, 21.0, 0.0,
			              256.0, nullptr } );
			SettingsModel model{ config };
			model.rebuild( );

			const search_page_t page{ "HUD & crosshair", 0, list_source( model ) };
			SettingsSearch      search;

			for( const char* query : { "crosshair size", "size of the game's crosshair" } ) {
				search.run( query, &page, 1 );
				if( search_outline( search ) == "0:HUD & crosshair|1:Crosshair|2:Size|" )
					continue;

				std::printf( "\n  %s: %s\n", query, search_outline( search ).c_str( ) );
				return false;
			}

			return true;
		}

		// the layout places every one of them itself, and names no row that is gone.
		bool test_layout_is_whole( ) {
			all_rows_t all;
			if( !all.install( ) )
				return false;

			names_t                 placed;
			std::size_t             count{ };
			const layout_section_t* sections = layout_sections( count );
			for( std::size_t index = 0; index < count; ++index ) {
				if( layout_pages[ sections[ index ].m_page ].m_hidden )
					continue;

				for( const layout_row_t& row : sections[ index ] )
					placed.emplace_back( row.m_name );
			}

			names_t expected = rows_to_show( all );
			std::sort( expected.begin( ), expected.end( ) );
			std::sort( placed.begin( ), placed.end( ) );

			print_missing( "not in the layout", expected, placed );
			print_missing( "in the layout, but no row", placed, expected );

			return placed == expected;
		}

		// a coop chamber in Practice mode while hosting and in a takeover: the panel shows each of its rows once, in
		// its own order.
		bool test_panel_rows( ) {
			all_rows_t all;
			if( !all.install( ) )
				return false;

			const session_where_t where{ true, true, true, true, true };

			names_t expected;
			for( const session_row_t& row : session_rows ) {
				if( std::strcmp( row.m_name, route_rows_name ) != 0 && session_shows( row.m_when, where ) )
					expected.emplace_back( row.m_name );
			}

			SettingsModel panel( all.m_config, true );
			panel.set_where( where );
			names_t shown;
			if( panel.show_page( session_page_id ) )
				add_rows( all.m_config, panel, shown );

			for( std::size_t index = 0; index < expected.size( ) && index < shown.size( ); ++index ) {
				if( shown[ index ] != expected[ index ] )
					std::printf( "\n  row %zu is %s, not %s\n", index, shown[ index ].c_str( ),
					             expected[ index ].c_str( ) );
			}

			return shown == expected;
		}

		// what the search finds of the rows that are on another screen, by name.
		struct found_elsewhere_t {
			names_t m_names;
			bool    m_said{ true };  // each says where it is

			void add( const search_entry_t& entry ) {
				m_names.emplace_back(
				    std::string{ entry.m_keywords }.substr( 0, std::strcspn( entry.m_keywords, " " ) ) );
				m_said = m_said && entry.m_description && entry.m_description[ 0 ];
			}
		};

		// a row that left Settings' own pages is on the panel or one the Full game screen sets, and the search still
		// finds it and says where it is.
		bool test_rows_elsewhere( ) {
			all_rows_t all;
			if( !all.install( ) )
				return false;

			found_elsewhere_t found;
			SettingsModel     list( all.m_config );
			for( std::size_t page = 0; page < layout_page_count; ++page )
				list.elsewhere_entries( page, member_callback< &found_elsewhere_t::add >, &found );

			names_t                 expected;
			std::size_t             count{ };
			const layout_section_t* sections = layout_sections( count );
			for( std::size_t index = 0; index < count; ++index ) {
				if( !layout_pages[ sections[ index ].m_page ].m_hidden )
					continue;

				for( const layout_row_t& row : sections[ index ] ) {
					expected.emplace_back( row.m_name );
					if( sections[ index ].m_page == session_page && !find_session_row( row.m_name ) )
						return false;
				}
			}

			print_missing( "not found by the search", expected, found.m_names );
			return found.m_said && !expected.empty( ) && found.m_names == expected;
		}

		// a percent row shows its %, and takes a number typed with or without it.
		bool test_percent_row( ) {
			const setting_info_t scale{ "hud_scale", "client", "HUD", "HUD scale", "", setting_type_t::integer,
			                            100.0, 50.0, 200.0, nullptr };
			setting_info_t       lines = scale;
			lines.m_name               = "console_notify_lines";

			double     with{ };
			double     without{ };
			const bool typed = SettingsModel::typed( scale, "120%", with ) &&
			                   SettingsModel::typed( scale, "85", without ) && with == 120.0 && without == 85.0;

			return typed && SettingsModel::value_text( scale, 105.0 ) == "105%" &&
			       SettingsModel::value_text( lines, 105.0 ) == "105";
		}

		constexpr test_t tests[]{
		    { "settings percent row", test_percent_row },
		    { "settings every row on one page", test_every_row_once },
		    { "settings layout is whole", test_layout_is_whole },
		    { "settings panel rows in order", test_panel_rows },
		    { "settings rows of each crosshair style", test_rows_of_styles },
		    { "settings crosshair size is found", test_crosshair_size_found },
		    { "settings rows elsewhere are found", test_rows_elsewhere },
		};
	}

	template struct private_member_t< g_adjustments, &GameDisplay::m_adjustments >;
	template struct private_member_t< g_installed, &DisplayAdjustments::m_installed >;

	const add_tests_t add{ tests };
}
