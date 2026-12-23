#include "config.h"
#include "hud/crosshair.h"
#include "feature_table.h"
#include "game_options/cvar_rows.h"
#include "game_options/remembered_cvar.h"
#include "latency_rows.h"
#include "settings/feature_settings.h"
#include "settings/menu_sounds.h"
#include "settings/row_conditions.h"
#include "settings/row_places.h"
#include "settings/row_steps.h"
#include "settings/session_rows.h"
#include "settings/settings_model.h"
#include "settings/settings_layout.h"
#include "settings_test_support.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// a Settings row's menu: its values by place, its binds, and
// that Run mode and the run stamp stay what the client really runs.
namespace p2sr::tests {
	namespace {
		using namespace settings;

		// every condition kind, in every place it can hold or not.
		bool test_condition_kinds( ) {
			const condition_t single   = in_level( false, false, false, false, false );
			const condition_t host_cm  = in_level( true, true, false, true, false );
			const condition_t guest    = in_level( true, false, true, false, false );
			const condition_t split    = in_level( true, true, true, false, false );
			const condition_t practice = in_level( false, false, false, true, true );
			const condition_t menu     = possible_conditions( { false, false, false, false, false, false } );
			const condition_t menu_p   = possible_conditions( { false, false, false, false, false, true } );

			// single player has no colour; Practice mode is practice wherever it is played.
			const bool places =
			    single == ( only_in::single_player | only_in::fullgame ) &&
			    host_cm == ( only_in::coop | only_in::blue | only_in::challenge_mode ) &&
			    guest == ( only_in::coop | only_in::orange | only_in::fullgame ) &&
			    split == ( only_in::coop | only_in::blue | only_in::orange | only_in::fullgame ) &&
			    practice == ( only_in::single_player | only_in::practice ) &&
			    menu == ( only_in::players | only_in::colours | only_in::challenge_mode | only_in::fullgame ) &&
			    menu_p == ( only_in::players | only_in::colours | only_in::practice );

			// each kind alone.
			const bool kinds =
			    condition_holds( only_in::single_player, single ) &&
			    !condition_holds( only_in::single_player, host_cm ) && condition_holds( only_in::coop, guest ) &&
			    !condition_holds( only_in::coop, single ) && condition_holds( only_in::blue, host_cm ) &&
			    !condition_holds( only_in::blue, guest ) && !condition_holds( only_in::blue, single ) &&
			    condition_holds( only_in::orange, guest ) && !condition_holds( only_in::orange, host_cm ) &&
			    condition_holds( only_in::blue, split ) && condition_holds( only_in::orange, split ) &&
			    condition_holds( only_in::challenge_mode, host_cm ) &&
			    !condition_holds( only_in::challenge_mode, guest ) &&
			    !condition_holds( only_in::challenge_mode, practice ) && condition_holds( only_in::fullgame, single ) &&
			    !condition_holds( only_in::fullgame, host_cm ) && condition_holds( only_in::practice, practice ) &&
			    !condition_holds( only_in::practice, single );

			// alternatives inside a group, every group that has one, and anywhere.
			const bool groups = condition_holds( only_in::challenge_mode | only_in::practice, practice ) &&
			                    condition_holds( only_in::coop | only_in::orange, guest ) &&
			                    !condition_holds( only_in::coop | only_in::orange, host_cm ) &&
			                    !condition_holds( only_in::coop | only_in::fullgame, host_cm ) &&
			                    condition_holds( only_in::anywhere, single ) &&
			                    condition_holds( only_in::anywhere, practice );

			// at the menu only the mode is known.
			const bool at_menu = condition_holds( only_in::coop | only_in::orange, menu ) &&
			                     condition_holds( only_in::single_player, menu ) &&
			                     condition_holds( only_in::challenge_mode, menu ) &&
			                     !condition_holds( only_in::practice, menu ) &&
			                     condition_holds( only_in::practice, menu_p ) &&
			                     !condition_holds( only_in::fullgame, menu_p );

			return places && kinds && groups && at_menu;
		}

		// the tag and the stored words, and the one text that keeps them all.
		bool test_condition_text( ) {
			char tag[ 96 ];
			condition_tag( only_in::coop | only_in::orange, tag, sizeof( tag ) );
			bool ok = text_is( tag, "Coop \xC2\xB7 Orange" );
			condition_tag( only_in::challenge_mode | only_in::practice, tag, sizeof( tag ) );
			ok = ok && text_is( tag, "Challenge mode or practice" );
			condition_tag( only_in::anywhere, tag, sizeof( tag ) );
			ok = ok && text_is( tag, "" );

			// every combination comes back from its words.
			for( condition_t condition = 0; condition <= only_in::every; ++condition )
				ok = ok && parse_condition( condition_words( condition ).c_str( ) ) == condition;

			// the words for combined conditions.
			ok = ok && condition_words( only_in::coop | only_in::challenge_mode ) == "coop+cm" &&
			     parse_condition( "coop+nowhere+orange" ) == ( only_in::coop | only_in::orange ) &&
			     parse_condition( "anywhere" ) == only_in::anywhere && parse_condition( nullptr ) == only_in::anywhere;

			// a row's entry is replaced, added and taken out; a longer name
			// that starts the same is another row.
			std::string list = with_condition( "", "feature_hud", only_in::coop );
			ok               = ok && list == "feature_hud=coop";
			list             = with_condition( list.c_str( ), "feature_hud_x", only_in::practice );
			list             = with_condition( list.c_str( ), "feature_hud", only_in::blue | only_in::single_player );
			ok               = ok && list == "feature_hud_x=practice;feature_hud=single_player+blue" &&
			     find_condition( list.c_str( ), "feature_hud" ) == ( only_in::single_player | only_in::blue ) &&
			     find_condition( list.c_str( ), "feature_hud_x" ) == only_in::practice &&
			     find_condition( list.c_str( ), "feature_pb_ghost" ) == only_in::anywhere;
			list = with_condition( list.c_str( ), "feature_hud_x", only_in::anywhere );

			return ok && list == "feature_hud=single_player+blue";
		}

		// a hold beats an exception, an exception the row's own value; Run
		// mode applies after all of it.
		bool test_effective_values( ) {
			const exception_t coop{ { only_in::coop, {} }, 1.0 };
			const exception_t fast{ { only_in::challenge_mode, {} }, 250.0 };
			const bool        toggle = effective_value( feature_t::pb_ghost, 0, nullptr, hold_t::none ) == 0 &&
			                    effective_value( feature_t::pb_ghost, 0, &coop, hold_t::none ) == 1;
			const bool number = effective_value( feature_t::partner_view_fps, 500, &fast, hold_t::none ) == 250 &&
			                    effective_value( feature_t::partner_view_fps, 500, nullptr, hold_t::none ) == 500;
			const bool held = effective_value( feature_t::pb_ghost, 0, nullptr, hold_t::on ) == 1 &&
			                  effective_value( feature_t::pb_ghost, 1, &coop, hold_t::off ) == 0;

			// held on, a practice-only row is still off in Run mode.
			const int  noclip = effective_value( feature_t::noclip, 0, nullptr, hold_t::on );
			const bool run    = noclip == 1 && !feature_active( feature_t::noclip, noclip, true, run_mode_t::run ) &&
			                 feature_active( feature_t::noclip, noclip, true, run_mode_t::practice );

			return toggle && number && held && run;
		}

		// the places the resolution checks share.
		struct sample_places_t {
			const place_t cm{ only_in::challenge_mode, {} };
			const place_t intro{ only_in::anywhere, { "sp_a1_intro3", "SP_A1_INTRO4" } };
			const place_t both{ only_in::practice, { "sp_a1_intro3" } };

			// exceptions that overlap on sp_a1_intro3.
			const std::vector< exception_t > list{ { { only_in::single_player, {} }, 1.0 },
			                                       { { only_in::fullgame, {} }, 2.0 },
			                                       { intro, 3.0 },
			                                       { { only_in::anywhere, { "sp_a1_intro3" } }, 4.0 } };
		};

		// where each place holds, the menu included.
		bool places_hold( const sample_places_t& samples ) {
			const here_t single{ in_level( false, false, false, false, false ), "sp_a1_intro3" };
			const here_t coop_cm{ in_level( true, true, false, true, false ), "mp_coop_doors" };
			const here_t menu{ possible_conditions( { false, false, false, false, false, false } ), "" };

			const auto& [ cm, intro, both, list ] = samples;

			// places over modes and maps.
			bool ok = !place_holds( cm, single ) && place_holds( cm, coop_cm ) && place_holds( intro, single ) &&
			          !place_holds( intro, coop_cm ) && !place_holds( both, single ) &&
			          place_holds( intro, { single.m_possible, "Sp_A1_Intro4" } ) && !place_holds( place_t{ }, single );

			// at the menu the player is in no place yet.
			ok = ok && !place_holds( intro, menu ) && !place_holds( cm, menu ) && !holding( { { cm, 1.0 } }, menu );

			return ok;
		}

		// which exception wins where several hold.
		bool places_overlap( const sample_places_t& samples ) {
			bool         ok = true;
			const here_t single{ in_level( false, false, false, false, false ), "sp_a1_intro3" };
			const here_t coop_cm{ in_level( true, true, false, true, false ), "mp_coop_doors" };
			const auto& [ cm, intro, both, list ] = samples;

			// a place with maps beats one without, whatever the order; then the first wins.
			const exception_t* here = holding( list, single );
			ok = here && here->m_value == 3.0 && holding( list, { single.m_possible, "sp_a2_bts6" } )->m_value == 1.0 &&
			     !holding( list, coop_cm );

			return ok;
		}

		// the one text the config keeps them all in.
		bool places_text_kept( const sample_places_t& samples ) {
			bool ok                               = true;
			const auto& [ cm, intro, both, list ] = samples;

			// the text: written, read back the same; junk and empty places are dropped, 8 at most.
			std::vector< row_places_t > rows = with_places( { }, "feature_hud", list );
			rows = with_places( rows, "console_height", one_place( only_in::coop | only_in::orange, 60.0 ) );
			const std::string text = places_text( rows );
			ok = ok && text_is( text.c_str( ), "feature_hud=single_player:1|fullgame:2|@sp_a1_intro3,SP_A1_INTRO4:3|@"
			                                   "sp_a1_intro3:4;console_height=coop+orange:60" );
			const std::vector< row_places_t > read = parse_places( text.c_str( ) );
			ok = ok && read.size( ) == 2 && places_text( read ) == text && find_places( read, "console_height" ) &&
			     !find_places( read, "feature_pb_ghost" );
			ok = ok && parse_places( "x=:1|cm:|bad;=cm:1;y=@:2" ).empty( ) &&
			     with_places( rows, "feature_hud", { } ).size( ) == 1;
			std::string many = "z=";

			// more exceptions than the limit are cut off.
			for( int index = 0; index < 10; ++index )
				many += std::string{ index ? "|" : "" } + "cm:" + std::to_string( index );

			ok = ok && parse_places( many.c_str( ) ).front( ).m_exceptions.size( ) == max_exceptions;

			return ok;
		}

		// one place as the file writes it, and as a row names it.
		bool place_words( const sample_places_t& samples ) {
			bool ok                               = true;
			const auto& [ cm, intro, both, list ] = samples;

			// a place as the settings file writes it beside the value, and back.
			ok = ok && text_is( place_text( both ).c_str( ), "practice sp_a1_intro3" ) &&
			     text_is( place_text( { only_in::coop | only_in::orange, {} } ).c_str( ), "coop orange" ) &&
			     text_is( place_text( intro ).c_str( ), "sp_a1_intro3 SP_A1_INTRO4" );
			const place_t parsed = parse_place( " coop  mp_coop_doors orange " );
			ok = ok && parsed.m_where == ( only_in::coop | only_in::orange ) && parsed.m_maps.size( ) == 1 &&
			     parsed.m_maps[ 0 ] == "mp_coop_doors" && parse_place( "" ).empty( );

			// the names a row's menu and tag show.
			ok = ok && text_is( place_label( cm ).c_str( ), "Challenge mode" ) &&
			     text_is( place_label( cm, true ).c_str( ), "CM" ) &&
			     text_is( place_label( { only_in::coop | only_in::orange, {} } ).c_str( ), "Coop \xC2\xB7 Orange" ) &&
			     text_is( place_label( intro ).c_str( ), "2 maps" ) &&
			     text_is( place_label( both ).c_str( ), "Practice \xC2\xB7 Portal Gun" ) &&
			     text_is( place_label( { only_in::anywhere, { "my_map" } } ).c_str( ), "my_map" );

			return ok;
		}

		// where an exception holds, the overlap rule (maps first, then the
		// list's order), and the text the config keeps.
		bool test_place_resolution( ) {
			const sample_places_t samples;

			return places_hold( samples ) && places_overlap( samples ) && places_text_kept( samples ) &&
			       place_words( samples );
		}

		bool stamp_is( const fake_client_t& client, feature_t which, const char* expected ) {
			return text_is( client.stamp( which ).c_str( ), expected );
		}

		// an exception follows the player in and out, on a switch and on a number.
		bool places_follow( fake_client_t& client, Config& config, FeatureSettings& rows ) {
			bool       ok    = true;
			const auto ghost = config.find( "feature_pb_ghost" );
			const auto rate  = config.find( "feature_partner_view_fps" );

			// on in coop: off in single player, on in coop, and back.
			setting_variant_t variant{ };
			ok = ok && rows.set_places( ghost, one_place( only_in::coop, 1.0 ) ) && rows.places( ghost ).size( ) == 1 &&
			     config.variant_count( ghost ) == 1 && config.variant( ghost, 0, variant ) &&
			     text_is( variant.m_place, "coop" ) && variant.m_value == 1.0;
			rows.set_context( in_level( false, false, false, false, false ), "sp_a1_intro3" );
			char note[ 160 ]{ };
			ok = ok && client.value( feature_t::pb_ghost ) == 0 &&
			     stamp_is( client, feature_t::pb_ghost, "0 off allowed" ) &&
			     !FeatureSettings::row_state( &rows, ghost, note, sizeof( note ) ) && note[ 0 ] == '\0';
			const int applied = client.m_applied;
			ok = ok && rows.set_context( in_level( false, false, false, false, false ), "sp_a1_intro3" ).empty( );
			ok = ok && client.m_applied == applied;

			// entering coop reports the ghost row as changed by the client itself.
			const auto coop = rows.set_context( in_level( true, false, true, false, false ), "mp_coop_doors" );
			ok              = ok && coop.size( ) == 1 && coop[ 0 ].m_setting == ghost && coop[ 0 ].m_place &&
			     rows.acting( ghost ) == 1.0;
			ok = ok && client.value( feature_t::pb_ghost ) == 1 && !config.toggle( ghost ) &&
			     stamp_is( client, feature_t::pb_ghost, "1 active allowed" ) &&
			     !FeatureSettings::row_state( &rows, ghost, note, sizeof( note ) ) && text_is( note, "Coop here: On" );

			// a number on one map, and back to its own value on the next.
			ok = ok && rows.set_places( rate, one_place( only_in::anywhere, 250.0, { "mp_coop_doors" } ) ) &&
			     client.value( feature_t::partner_view_fps ) == 250;
			const auto race = rows.set_context( in_level( true, false, true, false, false ), "mp_coop_race_2" );
			ok              = ok && race.size( ) == 1 && race[ 0 ].m_setting == rate && !race[ 0 ].m_place &&
			     rows.acting( rate ) == 500.0;
			ok = ok && client.value( feature_t::partner_view_fps ) == 500 && client.value( feature_t::pb_ghost ) == 1;

			// set elsewhere (p2sr_feature): the row's own value is saved, the exception still counts.
			ok = ok && rows.set( feature_t::pb_ghost, 0 ) && client.value( feature_t::pb_ghost ) == 1 &&
			     config.saved( ghost ) == 0.0;

			// none again: the entry goes and the row is its own.
			ok = ok && rows.set_places( ghost, { } ) && client.value( feature_t::pb_ghost ) == 0 &&
			     config.variant_count( ghost ) == 0 && config.variant( rate, 0, variant ) &&
			     text_is( variant.m_place, "mp_coop_doors" ) && variant.m_value == 250.0;

			return ok;
		}

		// exception values are kept in range, and rows that can have none refuse them.
		bool places_checked( Config& config, FeatureSettings& rows ) {
			bool       ok    = true;
			const auto ghost = config.find( "feature_pb_ghost" );
			const auto rate  = config.find( "feature_partner_view_fps" );

			// values are kept as the row keeps them: a switch's 0 or 1, a number in its range.
			ok = ok && rows.set_places( rate, one_place( only_in::coop, 1e9 ) ) &&
			     rows.places( rate )[ 0 ].m_value == feature_info( feature_t::partner_view_fps ).m_maximum &&
			     rows.set_places( ghost, one_place( only_in::coop, 7.0 ) ) && rows.places( ghost )[ 0 ].m_value == 1.0;

			// a row that can't have one: newer_dxvk, settings that aren't rows, too many.
			ok = ok && !rows.set_places( config.find( "feature_newer_dxvk" ), one_place( only_in::coop, 1.0 ) ) &&
			     !rows.set_places( invalid_setting, one_place( only_in::coop, 1.0 ) ) &&
			     !rows.set_places( ghost, std::vector< exception_t >( max_exceptions + 1,
			                                                          exception_t{ { only_in::coop, {} }, 1.0 } ) );

			return ok;
		}

		// a row's exceptions follow where the player is, say so on the row,
		// and the stamp records what the client runs.
		bool test_row_places( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok   = rows.install( config, client.sources( ) );
			const auto      rate = config.find( "feature_partner_view_fps" );
			ok                   = ok && config.set_integer( rate, 500 ) && client.value( feature_t::pb_ghost ) == 0;

			// follow the player, then refuse what can't be kept.
			ok = ok && places_follow( client, config, rows ) && places_checked( config, rows );
			rows.remove( );

			return ok;
		}

		// "Only in" kept from before: the row's value moves to an
		// exception there, the row's own goes off (a number to its default).
		bool test_only_in_conversion( ) {
			TempFolder folder{ "only_in_conversion" };
			write_file(
			    folder.file( "config.ini" ),
			    "version = 2\nsettings.only_in = "
			    "\"feature_pb_ghost=coop+orange;feature_partner_view_fps=cm;feature_hud=practice;late_row=coop\"\n"
			    "feature_pb_ghost = 1\nfeature_partner_view_fps = 500\nfeature_hud = 0\nlate_row = 1\n" );
			fake_client_t     client;
			Config            config;
			FeatureSettings   rows;
			bool              ok   = config.load( folder.path( ) ) && rows.install( config, client.sources( ) );
			const auto        rate = config.find( "feature_partner_view_fps" );
			const auto        only = config.find( FeatureSettings::conditions_setting );
			setting_variant_t variant{ };
			ok = ok && config.variant( config.find( "feature_pb_ghost" ), 0, variant ) &&
			     text_is( variant.m_place, "coop orange" ) && variant.m_value == 1.0 &&
			     config.variant( rate, 0, variant ) && text_is( variant.m_place, "cm" ) && variant.m_value == 500.0 &&
			     config.saved( config.find( "feature_pb_ghost" ) ) == 0.0 &&
			     config.saved( rate ) == feature_info( feature_t::partner_view_fps ).m_default &&
			     rows.places( config.find( "feature_hud" ) ).empty( );

			// a row added later converts when it comes; then nothing is left.
			ok              = ok && text_is( config.text( only ), "late_row=coop" );
			const auto late = config.add( { "late_row", "client", "Interface", "Late", "Added after the features.",
			                                setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			rows.rows_added( );
			ok = ok && text_is( config.text( only ), "" ) && !config.saved( late ) &&
			     rows.places( late ).size( ) == 1 && rows.places( late )[ 0 ].m_place.m_where == only_in::coop;
			rows.set_context( in_level( true, false, true, true, false ), "mp_coop_doors" );
			ok = ok && client.value( feature_t::pb_ghost ) == 1 && client.value( feature_t::partner_view_fps ) == 500 &&
			     config.toggle( late );
			rows.remove( );

			return ok;
		}

		// an older file's settings.by_place moves once into each row's
		// values by place, written as "@" lines; the next start reads those,
		// and the emptied old settings are in no file.
		bool test_by_place_migration( ) {
			TempFolder folder{ "by_place_migration" };
			write_file( folder.file( "config.ini" ), "version = 2\nsettings.by_place = "
			                                         "\"feature_pb_ghost=coop+orange:1|@mp_coop_doors:0;feature_"
			                                         "partner_view_fps=cm:250;mod_row=coop:1\"\n" );
			fake_client_t client;
			bool          ok{ };
			{
				Config          config;
				FeatureSettings rows;
				ok               = config.load( folder.path( ) ) && rows.install( config, client.sources( ) );
				const auto ghost = config.find( "feature_pb_ghost" );
				ok = ok && rows.places( ghost ).size( ) == 2 && rows.places( ghost )[ 1 ].m_place.m_maps.size( ) == 1 &&
				     rows.places( config.find( "feature_partner_view_fps" ) ).size( ) == 1 &&
				     text_is( config.text( config.find( FeatureSettings::places_setting ) ), "mod_row=coop:1" );

				// the mod's row converts when it comes, and nothing is left.
				config.add( { "mod_row", "client", "Interface", "Mod row", "Added after the features.",
				              setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
				rows.rows_added( );
				ok = ok && rows.places( config.find( "mod_row" ) ).size( ) == 1 &&
				     text_is( config.text( config.find( FeatureSettings::places_setting ) ), "" );
				rows.remove( );
				config.save( );
			}

			// on disk each place is an "@" line, and no old setting is left.
			const std::string written = read_text( folder.file( "settings.ini" ) );
			ok = ok && written.find( "feature_pb_ghost @ coop orange = on" ) != std::string::npos &&
			     written.find( "feature_pb_ghost @ mp_coop_doors = off" ) != std::string::npos &&
			     written.find( "feature_partner_view_fps @ cm = 250" ) != std::string::npos &&
			     written.find( "settings." ) == std::string::npos;

			// a second start reads the "@" lines and changes nothing.
			Config          config;
			FeatureSettings rows;
			ok = ok && config.load( folder.path( ) ) && rows.install( config, client.sources( ) ) &&
			     text_is( config.text( config.find( FeatureSettings::places_setting ) ), "" ) &&
			     text_is( config.text( config.find( FeatureSettings::conditions_setting ) ), "" ) &&
			     rows.places( config.find( "feature_pb_ghost" ) ).size( ) == 2 && !config.save( );
			rows.set_context( in_level( true, false, true, true, false ), "mp_coop_race_2" );
			ok = ok && client.value( feature_t::partner_view_fps ) == 250;
			rows.remove( );

			return ok;
		}

		// a mod's row that isn't loaded at the migration keeps its old value
		// by place across starts, and gets it once the mod is back.
		bool test_by_place_waits_for_mod( ) {
			TempFolder folder{ "by_place_waits_for_mod" };
			write_file( folder.file( "config.ini" ),
			            "version = 2\nsettings.by_place = \"feature_pb_ghost=coop:1;mod_row=coop:1\"\n" );
			fake_client_t client;
			bool          ok{ };
			{
				Config          config;
				FeatureSettings rows;
				ok = config.load( folder.path( ) ) && rows.install( config, client.sources( ) ) && config.save( );
				rows.remove( );
			}

			{
				// a start without the mod: the line stays.
				Config          config;
				FeatureSettings rows;
				ok = ok && config.load( folder.path( ) ) && rows.install( config, client.sources( ) ) &&
				     text_is( config.text( config.find( FeatureSettings::places_setting ) ), "mod_row=coop:1" ) &&
				     !config.save( );
				rows.remove( );
			}

			// the mod is back: its row gets the value, and nothing is left.
			Config          config;
			FeatureSettings rows;
			ok             = ok && config.load( folder.path( ) ) && rows.install( config, client.sources( ) );
			const auto mod = config.add( { "mod_row", "client", "Interface", "Mod row", "Added after the features.",
			                               setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			rows.rows_added( );
			ok = ok && rows.places( mod ).size( ) == 1 &&
			     text_is( config.text( config.find( FeatureSettings::places_setting ) ), "" );
			rows.remove( );

			return ok;
		}

		// Run mode wins over a hold, and the stamp says what really ran.
		bool test_run_mode_precedence( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok   = rows.install( config, client.sources( ) );
			const auto      view = config.find( "feature_trigger_view" );
			ok                   = ok && config.set_toggle( view, false ) && rows.hold( view, hold_t::on ) &&
			     client.value( feature_t::trigger_view ) == 1 &&
			     stamp_is( client, feature_t::trigger_view, "1 off practice_only" );
			client.m_mode = run_mode_t::practice;
			ok            = ok && stamp_is( client, feature_t::trigger_view, "1 active practice_only" );

			// an exception doesn't turn it on in Run mode either.
			client.m_mode = run_mode_t::run;
			ok = ok && rows.hold( view, hold_t::none ) && rows.set_places( view, one_place( only_in::practice, 1.0 ) );
			rows.set_context( in_level( false, false, false, false, true ), "sp_a1_intro3" );
			ok = ok && client.value( feature_t::trigger_view ) == 1 &&
			     stamp_is( client, feature_t::trigger_view, "1 off practice_only" );
			rows.remove( );

			return ok;
		}

		// hold on, hold off and their release; a level's end lets go of all.
		bool test_hold_binds( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok    = rows.install( config, client.sources( ) );
			const auto      ghost = config.find( "feature_pb_ghost" );
			const auto      hud   = config.find( "feature_hud" );
			ok                    = ok && !config.toggle( ghost ) && config.toggle( hud );

			// a held bind stands over the saved value.
			ok = ok && rows.hold( ghost, hold_t::on ) && client.value( feature_t::pb_ghost ) == 1 &&
			     !config.toggle( ghost ) && rows.hold( ghost, hold_t::none ) &&
			     client.value( feature_t::pb_ghost ) == 0;
			ok = ok && rows.hold( hud, hold_t::off ) && client.value( feature_t::hud ) == 0 && config.toggle( hud ) &&
			     rows.hold( hud, hold_t::none ) && client.value( feature_t::hud ) == 1;

			// held on where its exception doesn't hold: the hold wins.
			ok = ok && rows.set_places( ghost, one_place( only_in::coop, 1.0 ) );
			rows.set_context( in_level( false, false, false, false, false ), "sp_a1_intro3" );
			ok = ok && client.value( feature_t::pb_ghost ) == 0 && rows.hold( ghost, hold_t::on ) &&
			     client.value( feature_t::pb_ghost ) == 1 && rows.hold( hud, hold_t::off );
			rows.release_holds( );
			ok = ok && client.value( feature_t::pb_ghost ) == 0 && client.value( feature_t::hud ) == 1;

			// a number row has no hold.
			ok = ok && !rows.hold( config.find( "feature_partner_view_fps" ), hold_t::on ) &&
			     !rows.hold( invalid_setting, hold_t::on );
			rows.remove( );

			return ok;
		}

		// the crosshair size row's - and + move one pixel, and the
		// crosshair thickness half a pixel; other number rows by their own
		// policy.
		bool test_row_steps( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok = rows.install( config, client.sources( ) );
			SettingsModel   model( config );
			const auto      size  = config.find( "feature_crosshair_pixels" );
			const auto      rate  = config.find( "feature_partner_view_fps" );
			const auto      value = [ & ]( setting_id_t setting ) { return config.saved( setting ); };
			ok                    = ok && value( size ) == 21.0 && model.step( size, 1.0 ) && value( size ) == 22.0 &&
			     model.step( size, -1.0 ) && model.step( size, -1.0 ) && value( size ) == 20.0;
			ok = ok && row_steps( "crosshair_line_thickness" ).m_rule == step_rule_t::fixed &&
			     row_steps( "crosshair_line_thickness" ).m_size == 0.5;

			// a rate row walks the frame rates, its range's ends
			// included; a row not named steps automatically, by its value's size.
			ok = ok && row_steps( "feature_partner_view_fps" ).m_values == frame_rates &&
			     model.set_value( rate, "120" ) && model.step( rate, 1.0 ) && value( rate ) == 144.0 &&
			     model.set_value( rate, "0" ) && model.step( rate, 1.0 ) && value( rate ) == 30.0 &&
			     model.step( rate, -1.0 ) && value( rate ) == 0.0 && model.set_value( rate, "500" ) &&
			     model.step( rate, 1.0 ) && value( rate ) == 1000.0 &&
			     row_steps( "feature_frame_queue_depth" ).m_rule == step_rule_t::automatic &&
			     row_steps( nullptr ).m_rule == step_rule_t::automatic;

			// the table names rows by their settings' own names.
			const auto named = []( const char* row ) { return row_steps( row ).m_rule != step_rule_t::automatic; };
			ok               = ok && named( crosshair::size_setting ) && named( crosshair::gap_setting ) &&
			     named( crosshair::thickness_setting ) && named( game_options::CvarRows::slow_speed_setting ) &&
			     named( MenuSounds::volume_setting ) && named( game_options::remembered_fov.m_setting ) &&
			     named( game_options::remembered_viewmodel_fov.m_setting ) &&
			     named( game_options::remembered_fps_max.m_setting ) &&
			     named( game_options::remembered_fps_max.m_cvar ) && named( game_options::remembered_fov.m_cvar );

			// a row not in the table, from 0 to 1000, steps by its value's size.
			const auto loading = config.add(
			    { "test_rate", "client", "Test", "Rate", "", setting_type_t::integer, 0.0, 0.0, 1000.0, nullptr } );
			ok = ok && model.set_value( loading, "4" ) && model.step( loading, 1.0 ) && value( loading ) == 5.0 &&
			     model.set_value( loading, "10" ) && model.step( loading, -1.0 ) && value( loading ) == 9.0 &&
			     model.step( loading, 1.0 ) && model.step( loading, 1.0 ) && value( loading ) == 20.0;
			rows.remove( );

			return ok;
		}

		// the one row with the focus ring; invalid_setting for none.
		setting_id_t ringed( const SettingsModel& model ) {
			setting_id_t found = invalid_setting;

			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( model.rows( )[ index ].m_focused )
					found = found == invalid_setting ? static_cast< setting_id_t >( model.rows( )[ index ].m_id )
					                                 : invalid_setting - 1;
			}

			return found;
		}

		// the keyboard: Up and Down between rows, kept across
		// rebuilds; the mouse hides the ring, the next key shows it first.
		bool test_keyboard_rows( ) {
			Config             config;
			const setting_id_t first  = config.add( { "kb_first", "client", "Timer", "First", "A toggle.",
			                                          setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			const setting_id_t second = config.add( { "kb_second", "client", "Timer", "Second", "A number.",
			                                          setting_type_t::integer, 3.0, 0.0, 9.0, nullptr } );
			const setting_id_t third  = config.add( { "kb_third", "client", "Timer", "Third", "Another toggle.",
			                                          setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			config.add( { "kb_other", "client", "HUD", "Other", "Elsewhere.", setting_type_t::toggle, 0.0, 0.0, 0.0,
			              nullptr } );
			SettingsModel model( config );
			model.rebuild( );

			// nothing focused, then the first row; the ends hold.
			const bool start = model.focused( ) == invalid_setting && ringed( model ) == invalid_setting &&
			                   model.move_focus( 1 ) && ringed( model ) == first && model.showing_focus( ) &&
			                   !model.move_focus( -1 ) && model.focused( ) == first;
			const bool down = model.move_focus( 1 ) && ringed( model ) == second && model.move_focus( 1 ) &&
			                  ringed( model ) == third && !model.move_focus( 1 ) && model.focus_edge( -1 ) &&
			                  ringed( model ) == first && model.focus_edge( 1 ) && ringed( model ) == third;

			// an edit rebuilds the rows: the ring stays on its setting.
			const bool kept = model.toggle( third ) && ringed( model ) == third;

			// the mouse takes the row without the ring; a key shows it before it moves.
			model.set_focus( second, false );
			const bool mouse = ringed( model ) == invalid_setting && model.focused( ) == second &&
			                   model.move_focus( 1 ) && ringed( model ) == second && model.move_focus( 1 ) &&
			                   ringed( model ) == third;

			// another page: the focused row isn't there, so a key starts at its first.
			const bool other = model.select_page( 1 ) && ringed( model ) == invalid_setting && model.move_focus( 1 ) &&
			                   ringed( model ) == config.find( "kb_other" );

			// a section's first row (Page Down), on a page of two sections.
			config.add( { "kb_menu", "client", "Menu", "Menu row", "On General.", setting_type_t::toggle, 0.0, 0.0, 0.0,
			              nullptr } );
			config.add( { "kb_console", "client", "Console", "Console row", "On General too.", setting_type_t::toggle,
			              0.0, 0.0, 0.0, nullptr } );
			model.rebuild( );
			const bool section = model.select_page( 2 ) && model.focus_section( 1 ) &&
			                     ringed( model ) == config.find( "kb_console" ) && model.move_focus( -1 ) &&
			                     ringed( model ) == config.find( "kb_menu" ) && !model.focus_section( 2 );

			return start && down && kept && mouse && other && section;
		}

		// the list keeps its rows across pages: a shorter page blanks
		// the rest (row_kind_t::none), a longer one lists more.
		bool test_listed_rows( ) {
			Config config;
			config.add(
			    { "pool_a", "client", "Timer", "A", "A toggle.", setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			config.add(
			    { "pool_b", "client", "Timer", "B", "A toggle.", setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			config.add(
			    { "pool_c", "client", "HUD", "C", "A toggle.", setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			SettingsModel model( config );
			model.rebuild( );

			// on Timer every listed row is shown.
			const std::size_t timer = *model.row_count( );
			const bool        first = timer > 0 && *model.listed_count( ) == timer;

			// HUD has fewer rows: the list stays as long, the rest blank.
			bool blank = model.select_page( 1 ) && *model.row_count( ) < timer && *model.listed_count( ) == timer;

			// the rows listed but not shown.
			for( std::size_t index = *model.row_count( ); index < *model.listed_count( ); ++index ) {
				const row_t& row = model.rows( )[ index ];
				blank = blank && row.m_kind == static_cast< std::int32_t >( row_kind_t::none ) && row.m_id == -1 &&
				        row.m_index == static_cast< std::int32_t >( index );
			}

			// back on Timer, every listed row is one of its own again.
			bool back = model.select_page( 0 ) && *model.row_count( ) == timer && *model.listed_count( ) == timer;

			// and none of them is blank.
			for( std::size_t index = 0; index < timer; ++index )
				back = back && model.rows( )[ index ].m_kind != static_cast< std::int32_t >( row_kind_t::none );

			return first && blank && back;
		}

		// Reset shows only on a changed row, Reset section on a heading over
		// one, and resets every unlocked row under it.
		bool test_reset_when_changed( ) {
			Config             config;
			const setting_id_t on = config.add(
			    { "rc_on", "client", "Timer", "On", "A toggle.", setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			const setting_id_t number = config.add( { "rc_number", "client", "Timer", "Number", "A number.",
			                                          setting_type_t::decimal, 0.5, 0.0, 2.0, nullptr } );
			const setting_id_t locked = config.add( { "rc_locked", "client", "Timer", "Locked", "Locked.",
			                                          setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			const setting_id_t text   = config.add(
                { "rc_text", "client", "Timer", "Text", "Text.", setting_type_t::text, 0.0, 0.0, 0.0, "run" } );
			SettingsModel       model( config );
			static setting_id_t locked_id;
			locked_id = locked;
			model.set_row_state( []( void*, setting_id_t setting, char*, std::size_t ) { return setting == locked_id; },
			                     nullptr );
			model.rebuild( );

			// nothing is marked changed at the defaults.
			const auto heading = [ & ] { return model.rows( )[ 0 ]; };
			const bool clean   = !heading( ).m_changed && !row_for( model, on )->m_changed &&
			                   !row_for( model, number )->m_changed && !row_for( model, text )->m_changed &&
			                   !model.reset_section( 0 ) && !model.reset_section( 1 );

			// an edit shows both; a locked row never does.
			const bool edited = model.toggle( on ) && model.set_value( number, "1.25" ) &&
			                    model.set_value( text, "mine" ) && config.set_toggle( locked, true );
			model.rebuild( );
			const bool shown = edited && heading( ).m_changed && row_for( model, on )->m_changed &&
			                   row_for( model, number )->m_changed && row_for( model, text )->m_changed &&
			                   !row_for( model, locked )->m_changed && model.changed_from_default( locked );

			// the section goes back to its defaults, the locked row stays.
			const bool reset = model.reset_section( 0 ) && config.toggle( on ) && config.decimal( number ) == 0.5f &&
			                   std::strcmp( config.text( text ), "run" ) == 0 && config.toggle( locked ) &&
			                   !heading( ).m_changed && !model.reset_section( 0 );

			return clean && shown && reset;
		}

		// the client's other settings and their sections.
		struct client_setting_t {
			const char* m_name;
			const char* m_section;
		};

		constexpr client_setting_t others[]{
		    { "timer_compare", "Timer" },
		    { "auto_restart_margin", "Challenge mode" },
		    { "fullgame_category", "Fullgame" },
		    { "fullgame_chapter_splits", "Fullgame" },
		    { "fullgame_experimental", "Fullgame" },
		    { "fullgame_start", "Fullgame" },
		    { "fullgame_chapter_betsrighter", "Fullgame" },
		    { "fullgame_chapter_fly", "Fullgame" },
		    { "bookmark_slot", "Practice" },
		    { "savestate_slot", "Practice" },
		    { "practice_timescale", "Practice" },
		    { "guest_bookmarks", "Practice" },
		    { "guest_savestates", "Practice" },
		    { "split_loop_start", "Practice" },
		    { "split_loop_end", "Practice" },
		    { "ehm_slot", "Practice" },
		    { "ehm_serial", "Practice" },
		    { "recorded_partner_robot", "Practice" },
		    { "recorded_partner_timing", "Practice" },
		    { "trigger_view_every_trigger", "Triggers" },
		    { "triggers_base_updates", "Triggers" },
		    { "crosshair_style", "Crosshair" },
		    { "crosshair_size", "Crosshair" },
		    { "crosshair_colour", "Crosshair" },
		    { "quickhud_style", "Crosshair" },
		    { "crosshair_scaling", "Crosshair" },
		    { "demos_keep", "Demos" },
		    { "demo_commands_block", "Demos" },
		    { "demo_commands_blocked", "Demos" },
		    { "leaderboard_old_fallback", "Leaderboards" },
		    { "leaderboard_demo_cache_mb", "Leaderboards" },
		    { "menu_cycle_pictures", "Menu" },
		    { "console_height", "Console" },
		    { "console_developer", "Console" },
		    { "console_notify_lines", "Console" },
		    { "chat_line_seconds", "Chat" },
		    { "update_check", "Updates" },
		    { "update_prereleases", "Updates" },
		    { "update_install", "Updates" },
		    // a section the layout doesn't know yet, and settings kept off the list.
		    { "brand_new", "Something new" },
		    { "leaderboards.steam_id", "Leaderboards" },
		    { "audio.menu_sounds", "Audio" },
		};

		// adds the client's other settings, and a mod's.
		bool add_other_settings( Config& config ) {
			bool ok = true;
			for( const client_setting_t& other : others )
				ok = ok && config.add( { other.m_name, "client", other.m_section, other.m_name, "",
				                         setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } ) != invalid_setting;

			ok = ok && config.add( { "zeta_enabled", "zeta", "Display", "Show zeta", "A mod setting.",
			                         setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } ) != invalid_setting;

			return ok;
		}

		// every setting the pages have to show.
		std::vector< std::string > settings_to_list( const Config& config ) {
			std::vector< std::string > before;

			// every listed setting, but hidden rows and those that follow a switch.
			for( setting_id_t setting = 0; setting < config.count( ); ++setting ) {
				// a row under a switch shows only while the switch is as it wants, which the defaults don't give.
				const session_row_t* under = find_session_row( config.info( setting )->m_name );

				if( SettingsModel::listed( *config.info( setting ) ) && !hidden_row( config.info( setting )->m_name ) &&
				    !( under && under->m_follows ) )
					before.emplace_back( config.info( setting )->m_name );
			}

			return before;
		}

		// each settings page's sections into tree and its settings into after.
		bool collect_list_pages( Config& config, std::vector< std::string >& after, std::string& tree ) {
			bool          ok = true;
			SettingsModel model( config );
			model.rebuild( );

			// each page's sections and settings.
			for( std::size_t page = 0; page < model.page_count( ); ++page ) {
				ok = ok && model.select_page( page );
				tree += std::string( model.pages( )[ page ].m_label ) + ":";

				for( std::size_t row = 0; row < *model.row_count( ); ++row ) {
					const row_t& shown = model.rows( )[ row ];
					if( shown.m_anchor >= 0 )
						tree += std::string( " " ) + shown.m_label;

					if( shown.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) )
						after.emplace_back( config.info( static_cast< setting_id_t >( shown.m_id ) )->m_name );
				}

				tree += "|";
			}

			return ok;
		}

		// the same for the game's own pages; the session panel's shared rows go to shortcuts.
		bool collect_game_pages( Config& config, std::vector< std::string >& after,
		                         std::vector< std::string >& shortcuts, std::string& tree ) {
			SettingsModel game( config, true );

			// then the game's own pages: the session panel's shared rows are counted apart.
			for( std::size_t layout = 0; layout < layout_page_count; ++layout ) {
				if( !layout_pages[ layout ].m_game || !game.show_page( layout_pages[ layout ].m_id ) )
					continue;

				tree += std::string( layout_pages[ layout ].m_label ) + ":";

				for( std::size_t row = 0; row < *game.row_count( ); ++row ) {
					const row_t& shown = game.rows( )[ row ];
					if( shown.m_anchor >= 0 )
						tree += std::string( " " ) + shown.m_label;

					if( shown.m_kind != static_cast< std::int32_t >( row_kind_t::setting ) )
						continue;

					const char*          name      = config.info( static_cast< setting_id_t >( shown.m_id ) )->m_name;
					const session_row_t* panel_row = find_session_row( name );
					( layout == session_page && panel_row && panel_row->m_shared ? shortcuts : after )
					    .emplace_back( name );
				}

				tree += "|";
			}

			return true;
		}

		// the regrouping shows the same rows as before: every listed setting of the client's (each feature
		// row and the settings the features add, by name and section) is on exactly one page.
		bool test_regroup_keeps_rows( ) {
			fake_client_t              client;
			FeatureSettings::sources_t sources = client.sources( );
			sources.m_set_performance          = []( void*, bool ) {};
			Config          config;
			FeatureSettings rows;
			bool            ok = rows.install( config, sources ) && add_other_settings( config );

			// before: the rows the old page listed. after: what every page lists now.
			std::vector< std::string > before = settings_to_list( config );
			std::vector< std::string > after;
			std::vector< std::string > shortcuts;
			std::string                tree;
			ok = ok && collect_list_pages( config, after, tree ) &&
			     collect_game_pages( config, after, shortcuts, tree );

			// the shared rows, in the panel's order: Auto-restart margin only while auto-restart is on.
			ok = ok &&
			     shortcuts == std::vector< std::string >{ "timer_compare", "feature_pb_ghost", "feature_auto_restart",
			                                              "feature_auto_demos", "feature_viewsnaps" };
			std::sort( before.begin( ), before.end( ) );
			std::sort( after.begin( ), after.end( ) );
			const bool same = !before.empty( ) && before == after &&
			                  std::adjacent_find( after.begin( ), after.end( ) ) == after.end( ) &&
			                  std::find( after.begin( ), after.end( ), "leaderboards.steam_id" ) == after.end( );

			// the whole tree as expected.
			const bool shape = tree == "Timer & splits: Timer Custom splits Challenge mode Fullgame|"
			                           "HUD & crosshair: HUD Crosshair|"
			                           "Demos & boards: Demos Leaderboards|"
			                           "Performance: Frame rate & latency Rendering Input Loading Fixes|"
			                           "General: Menu Console Chat Updates Something new|"
			                           "Viewsnaps: Viewsnaps|"
			                           "Mods: zeta|"
			                           "Video: Portal gun|"
			                           "Audio: Volume|"
			                           "Session settings: Run Practice tools Savestates & bookmarks Segment loops "
			                           "Recorded partner Coop Trigger tools EHM|";
			if( !shape )
				std::printf( "\n  tree: %s\n", tree.c_str( ) );
			rows.remove( );
			return ok && same && shape;
		}

		bool test_trigger_section_label( ) {
			Config     config;
			const auto other = config.add( { "tl_triggers", "client", "Triggers", "Split triggers", "Splits.",
			                                 setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			config.add( { "feature_trigger_view", "client", "Triggers", "Show triggers", "", setting_type_t::toggle,
			              0.0, 0.0, 1.0, nullptr } );
			SettingsModel model( config, true );
			model.show_page( session_page_id );

			return *model.section_count( ) == 1 && text_is( model.sections( )[ 0 ].m_label, "Trigger tools" ) &&
			       text_is( model.rows( )[ 0 ].m_label, "Trigger tools" ) && *model.row_count( ) == 2 &&
			       text_is( shown_section( *config.info( other ) ), "Trigger tools" );
		}

		// the Performance and Fixes rows read for players: no engine
		// names, whole in the row, and Unavailable said once.
		bool test_player_descriptions( ) {
			fake_client_t              client;
			FeatureSettings::sources_t sources = client.sources( );
			sources.m_available                = []( void*, feature_t which ) {
                return which != feature_t::shadow_depth_reuse && which != feature_t::shadow_depth_fps;
			};

			// a reason worded for developers, for the two unavailable rows.
			sources.m_reason = []( void*, feature_t ) { return "optional shadow-depth reuse unavailable"; };
			Config          config;
			FeatureSettings rows;
			bool            ok = rows.install( config, sources );

			// none of which may reach the player.
			const char* const internal[]{ "fps_max",  "O(",       "+remote_view",    "mat_queue", "VGUI",
			                              "re-probe", "occluder", "projected-light", "buckets" };

			// no Performance or Fixes description is cut off or names engine internals.
			for( std::size_t index = 0; index < feature_count; ++index ) {
				const feature_group_t group = feature_table[ index ].m_group;
				const setting_id_t    id =
				    config.find( ( std::string( "feature_" ) + feature_table[ index ].m_name ).c_str( ) );

				const setting_info_t* info = config.info( id );
				if( !info || ( group != feature_group_t::performance && std::strcmp( info->m_section, "Fixes" ) != 0 ) )
					continue;

				ok = ok && std::strlen( info->m_description ) < sizeof( row_t::m_description );

				for( const char* word : internal ) {
					if( std::strstr( info->m_description, word ) ) {
						std::printf( "\n  %s says %s\n", feature_table[ index ].m_name, word );
						ok = false;
					}
				}
			}

			// the rows as Settings shows them.
			SettingsModel model( config );
			model.set_row_state( &FeatureSettings::row_state, &rows );
			const setting_id_t refresh = config.find( "feature_shadow_depth_fps" );
			model.rebuild( );
			model.reveal( refresh );
			const row_t* row = row_for( model, refresh );
			ok = ok && row && row->m_locked && text_is( row->m_note, "Unavailable: optional shadow-depth reuse" );

			// a group's row works while any of its rows does: one
			// missing member leaves it free, and the member has no row.
			const setting_id_t group = config.find( "performance_rendering" );
			model.reveal( group );
			const row_t* faster = row_for( model, group );

			return ok && faster && !faster->m_locked && !faster->m_note[ 0 ] &&
			       !row_for( model, config.find( "feature_shadow_depth_reuse" ) );
		}

		bool latency_row_shown( const Config& config, const char* name ) {
			const setting_info_t* info = config.info( config.find( name ) );
			return info && SettingsModel::listed( *info );
		}

		// before the GPU is known both are offered, both Off. both switch live: their help names no restart.
		bool latency_before_gpu( ) {
			Config      config;
			LatencyRows rows;
			bool        ok = rows.add( config ) && latency_row_shown( config, LatencyRows::reflex_setting ) &&
			          latency_row_shown( config, LatencyRows::anti_lag_setting ) &&
			          rows.chosen( config ) == latency_path_t::client && !rows.boost( config );

			for( const char* name : { LatencyRows::reflex_setting, LatencyRows::anti_lag_setting } ) {
				const setting_info_t* info = config.info( config.find( name ) );
				ok                         = ok && info && !std::strstr( info->m_description, "next start" );
			}

			return ok;
		}

		// NVIDIA: Reflex only, Off / On / On + Boost.
		bool latency_on_nvidia( ) {
			Config      config;
			LatencyRows rows;
			bool        ok = rows.add( config );
			rows.offer( latency_path_t::reflex );
			SettingsModel      model( config );
			const setting_id_t reflex = config.find( LatencyRows::reflex_setting );
			ok                        = ok && latency_row_shown( config, LatencyRows::reflex_setting ) &&
			     !latency_row_shown( config, LatencyRows::anti_lag_setting ) && model.choice_count( reflex ) == 3 &&
			     text_is( model.choice_label( reflex, 2 ), "On + Boost" ) &&
			     rows.chosen( config ) == latency_path_t::client;
			ok = ok && config.set_text( reflex, "on" ) && rows.chosen( config ) == latency_path_t::reflex &&
			     !rows.boost( config );
			ok = ok && config.set_text( reflex, "boost" ) && rows.chosen( config ) == latency_path_t::reflex &&
			     rows.boost( config );
			ok = ok && !config.set_text( config.find( LatencyRows::anti_lag_setting ), "on" );

			return ok;
		}

		// AMD: Anti-Lag 2 only, Off / On; a Reflex saved on another GPU reads Off.
		bool latency_on_amd( ) {
			Config      config;
			LatencyRows rows;
			bool ok = rows.add( config ) && config.set_text( config.find( LatencyRows::reflex_setting ), "boost" ) &&
			          config.set_text( config.find( LatencyRows::anti_lag_setting ), "on" );
			rows.offer( latency_path_t::anti_lag );
			SettingsModel model( config );
			ok = ok && !latency_row_shown( config, LatencyRows::reflex_setting ) &&
			     latency_row_shown( config, LatencyRows::anti_lag_setting ) &&
			     model.choice_count( config.find( LatencyRows::anti_lag_setting ) ) == 2 &&
			     rows.chosen( config ) == latency_path_t::anti_lag && !rows.boost( config );

			return ok;
		}

		// Intel, or a driver without either: no row, the client's pacing.
		bool latency_without_either( ) {
			Config      config;
			LatencyRows rows;
			bool        ok = rows.add( config ) && config.set_text( config.find( LatencyRows::reflex_setting ), "on" );
			rows.offer( latency_path_t::client );
			ok = ok && !latency_row_shown( config, LatencyRows::reflex_setting ) &&
			     !latency_row_shown( config, LatencyRows::anti_lag_setting ) &&
			     rows.chosen( config ) == latency_path_t::client;

			return ok;
		}

		// Reflex and Anti-Lag 2 sit with the Video page's frame cap and default to Off. once the GPU is
		// known only its vendor's row is listed, and a row that isn't listed reads Off.
		bool test_latency_rows( ) {
			// the latency rows sit on Video.
			return section_page( LatencyRows::section ) == video_page && latency_before_gpu( ) &&
			       latency_on_nvidia( ) && latency_on_amd( ) && latency_without_either( );
		}

		// settings.ini follows the Settings screen: a [section] per page in its order, mods after.
		// a remembered value has no row and goes to state.ini.
		bool test_settings_file_order( ) {
			TempFolder folder{ "settings_file_order" };
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				config.set_file_order( &file_place, nullptr );

				setting_info_t remembered{ "menu.last_chamber",
				                           "client",
				                           "Menu",
				                           "Last chamber",
				                           "The chamber the menu opened last.",
				                           setting_type_t::text,
				                           0.0,
				                           0.0,
				                           0.0,
				                           "" };
				remembered.m_store       = setting_store_t::state;
				const setting_id_t timer = config.add( { "timer_shown", "client", "Timer", "Timer", "Shows the timer.",
				                                         setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );
				const setting_id_t cross =
				    config.add( { "crosshair_size", "client", "Crosshair", "Size", "The crosshair's size.",
				                  setting_type_t::integer, 4.0, 1.0, 9.0, nullptr } );
				const setting_id_t fov =
				    config.add( { "game_options.fov", "client", "Display", "Field of view", "The game's field of view.",
				                  setting_type_t::integer, 90.0, 75.0, 120.0, nullptr } );
				const setting_id_t mod =
				    config.add( { "mod.speedometer.size", "speedometer", "HUD", "Size", "How big it is.",
				                  setting_type_t::integer, 1.0, 1.0, 5.0, nullptr } );

				const setting_id_t memory = config.add( remembered );
				if( SettingsModel::listed( *config.info( memory ) ) ||
				    !SettingsModel::listed( *config.info( timer ) ) || !config.set_toggle( timer, false ) ||
				    !config.set_integer( cross, 6 ) || !config.set_integer( fov, 100 ) ||
				    !config.set_integer( mod, 3 ) || !config.set_text( memory, "sp_a2_bts1" ) || !config.save( ) )
					return false;
			}

			// what was written.
			const std::string text   = read_text( folder.file( "settings.ini" ) );
			const std::size_t video  = text.find( "\n[video]\n# --- Display ---\n" );
			const std::size_t hud    = text.find( "\n[hud]\n# --- Crosshair ---\n" );
			const std::size_t timers = text.find( "\n[timer]\n# --- Timer ---\n" );
			const std::size_t mods   = text.find( "\n[mod.speedometer]\n# --- HUD ---\n" );

			return video != std::string::npos && hud != std::string::npos && timers != std::string::npos &&
			       mods != std::string::npos && video < hud && hud < timers && timers < mods &&
			       text.find( "last_chamber" ) == std::string::npos &&
			       read_text( folder.file( "state.ini" ) ).find( "[menu]\nlast_chamber = \"sp_a2_bts1\"\n" ) !=
			           std::string::npos;
		}

		constexpr test_t tests[]{
		    { "settings latency rows per GPU", test_latency_rows },
		    { "settings row condition kinds", test_condition_kinds },
		    { "settings row condition text", test_condition_text },
		    { "settings row effective values", test_effective_values },
		    { "settings row places resolve", test_place_resolution },
		    { "settings row places follow the context", test_row_places },
		    { "settings row only in converts to places", test_only_in_conversion },
		    { "settings by place moves into values by place once", test_by_place_migration },
		    { "a missing mod's old value by place waits for the mod", test_by_place_waits_for_mod },
		    { "settings row run mode precedence and stamp", test_run_mode_precedence },
		    { "settings row hold binds", test_hold_binds },
		    { "settings row steps", test_row_steps },
		    { "settings keyboard rows", test_keyboard_rows },
		    { "settings file order", test_settings_file_order },
		    { "settings listed rows", test_listed_rows },
		    { "settings reset only when changed", test_reset_when_changed },
		    { "settings trigger section label", test_trigger_section_label },
		    { "settings regroup keeps every row", test_regroup_keeps_rows },
		    { "settings player descriptions", test_player_descriptions },
		};
	}

	test_table_t settings_tests( ) noexcept {
		return make_table( tests );
	}
}
