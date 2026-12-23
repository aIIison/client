#include "config.h"
#include "hud/crosshair.h"
#include "demos/demo_stamps.h"
#include "feature_table.h"
#include "game_options/cvar_rows.h"
#include "game_options/remembered_cvar.h"
#include "latency_rows.h"
#include "screen_input.h"
#include "settings/feature_settings.h"
#include "settings/menu_sounds.h"
#include "settings/row_conditions.h"
#include "settings/place_editor.h"
#include "settings/row_menu.h"
#include "settings/row_places.h"
#include "settings/row_steps.h"
#include "settings/session_panel.h"
#include "settings/session_rows.h"
#include "settings/setting_binds.h"
#include "settings/value_bind.h"
#include "settings/settings_model.h"
#include "settings/settings_layout.h"
#include "settings/settings_screen.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "run/timer.h"
#include "ui.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// a Settings row's menu: its values by place, its binds, and
// that Run mode and the run stamp stay what the client really runs.
namespace p2sr::tests {
	namespace {
		using namespace settings;

		// where the player is, in a level.
		condition_t in_level( bool coop, bool blue, bool orange, bool challenge_mode, bool practice ) {
			return possible_conditions( { true, coop, blue, orange, challenge_mode, practice } );
		}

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

		// one exception: a place and the row's value there.
		std::vector< exception_t > one_place( condition_t where, double value, std::vector< std::string > maps = { } ) {
			return { exception_t{ { where, std::move( maps ) }, value } };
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

		// the client FeatureSettings feeds: each row's value, and its state as
		// the run stamp records it (client_engine.cpp's stamp state).
		struct fake_client_t {
			std::array< int, feature_count > m_values{ };
			run_mode_t                       m_mode{ run_mode_t::run };
			int                              m_applied{ };
			const char*                      m_locked{ "" };  // the tool row that can't be used here

			static void apply( void* context, feature_t which, int value, bool ) {
				auto& client                                           = *static_cast< fake_client_t* >( context );
				client.m_values[ static_cast< std::size_t >( which ) ] = value;
				++client.m_applied;
			}

			static const char* locked( void* context, const char* setting ) {
				const auto& client = *static_cast< fake_client_t* >( context );

				return std::strcmp( setting, client.m_locked ) == 0 ? "Not here" : nullptr;
			}

			// sources that record what the rows apply.
			FeatureSettings::sources_t sources( ) {
				FeatureSettings::sources_t sources{ };
				sources.m_context   = this;
				sources.m_apply     = apply;
				sources.m_available = []( void*, feature_t ) { return true; };
				sources.m_mode      = []( void* context ) { return static_cast< fake_client_t* >( context )->m_mode; };
				sources.m_locked    = locked;

				return sources;
			}

			int value( feature_t which ) const {
				return m_values[ static_cast< std::size_t >( which ) ];
			}

			// "<value> <active|off> <run status>", as the stamp writes the row.
			std::string stamp( feature_t which ) const {
				const demos::stamp_feature_t row{ value( which ), true,
				                                  feature_active( which, value( which ), true, m_mode ) };
				char                         text[ 64 ];
				demos::feature_text( text, sizeof( text ), which, row );

				return text;
			}
		};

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

		// the row a setting shows in, in the list as it is now.
		const row_t* row_for( const SettingsModel& model, setting_id_t setting ) {
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const row_t& row = model.rows( )[ index ];
				if( row.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) &&
				    static_cast< setting_id_t >( row.m_id ) == setting )
					return &row;
			}

			return nullptr;
		}

		// a tool a row switches, or runs buttons of.
		struct fake_tool_t {
			bool                        m_on{ };
			std::vector< std::int32_t > m_actions;
		};

		bool tool_on( void* context ) {
			return static_cast< fake_tool_t* >( context )->m_on;
		}

		void tool_flip( void* context, std::int32_t ) {
			auto& tool = *static_cast< fake_tool_t* >( context );
			tool.m_on  = !tool.m_on;
		}

		void tool_run( void* context, std::int32_t action ) {
			static_cast< fake_tool_t* >( context )->m_actions.push_back( action );
		}

		// an undo there is only sometimes, with a note.
		struct fake_undo_t {
			bool        m_shown{ };
			std::string m_note;
			int         m_presses{ };
		};

		bool undo_shown( void* context ) {
			return static_cast< fake_undo_t* >( context )->m_shown;
		}

		const char* undo_note( void* context ) {
			return static_cast< fake_undo_t* >( context )->m_note.c_str( );
		}

		void undo_press( void* context, std::int32_t ) {
			++static_cast< fake_undo_t* >( context )->m_presses;
		}

		// Import counts one, its Undo ten.
		void import_press( void* context, std::int32_t action ) {
			static_cast< fake_undo_t* >( context )->m_presses += action == 1 ? 10 : 1;
		}

		// a tool row switches its tool and shows its state; buttons run by index.
		bool tool_switch_rows( Config& config, SettingsModel& model, fake_tool_t& tool ) {
			const auto toggle = config.add(
			    { "tool_thing", "client", "Practice", "Thing", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const auto slot = config.add( { "thing_slot", "client", "Practice", "Thing slot", "",
			                                setting_type_t::integer, 1.0, 1.0, 9.0, nullptr } );

			// two tool rows: one with a switch, one with buttons only.
			row_tool_t thing{ "tool_thing", tool_on, tool_flip, &tool };
			row_tool_t buttons{ "thing_slot", nullptr, tool_run, &tool, { "save", "export" }, { "Save", "Load" } };
			bool       ok = model.set_row_tool( thing ) && model.set_row_tool( buttons ) && model.set_row_tool( thing );

			// a tool row shows its tool's state.
			ok = ok && row_for( model, toggle ) && row_for( model, toggle )->m_tool &&
			     !row_for( model, toggle )->m_on && !row_for( model, toggle )->m_menu;
			ok = ok && model.toggle( toggle ) && tool.m_on && row_for( model, toggle )->m_on &&
			     !row_for( model, toggle )->m_changed && config.saved( toggle ) == 0.0 && !config.toggle( toggle );

			// the tool changed on its own (its bind): the row says so once rebuilt.
			tool.m_on = false;
			ok        = ok && model.tools_changed( );
			model.rebuild( );
			ok = ok && !model.tools_changed( ) && !row_for( model, toggle )->m_on;

			// buttons: their index; none past the ones given, and the toggle's 0 only for a toggle.
			ok = ok && row_for( model, slot )->m_actions == 2 &&
			     std::strcmp( row_for( model, slot )->m_action_tip0, "Save" ) == 0 && model.act( slot, 1 ) &&
			     model.act( slot, 0 ) && !model.act( slot, 2 ) && tool.m_actions == std::vector< std::int32_t >{ 1, 0 };

			// a setting without a tool has no actions.
			ok = ok && !model.act( config.find( "feature_pb_ghost" ), 0 );

			return ok;
		}

		// a text button with no switch: listed only while shown,
		// with its note; Enter (toggle) presses it and the value stays.
		bool tool_button_row( Config& config, SettingsModel& model, fake_undo_t& undo ) {
			const auto undo_row = config.add(
			    { "tool_undo", "client", "Practice", "Undo", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			row_tool_t text{ "tool_undo" };
			text.m_context     = &undo;
			text.m_labels[ 0 ] = "Undo";
			text.m_shown       = undo_shown;
			text.m_note        = undo_note;
			text.m_act         = undo_press;
			bool ok            = model.set_row_tool( text ) && !row_for( model, undo_row );
			undo.m_shown       = true;
			undo.m_note        = "Imported today";
			ok                 = ok && model.tools_changed( );
			model.rebuild( );
			ok = ok && row_for( model, undo_row ) && row_for( model, undo_row )->m_type == -1 &&
			     std::strcmp( row_for( model, undo_row )->m_action_label0, "Undo" ) == 0 &&
			     std::strcmp( row_for( model, undo_row )->m_note, "Imported today" ) == 0 &&
			     model.buttons_only( undo_row ) && !model.tools_changed( );
			ok = ok && model.toggle( undo_row ) && undo.m_presses == 1 && config.saved( undo_row ) == 0.0 &&
			     model.act( undo_row, 0 ) && undo.m_presses == 2 && !model.act( undo_row, 1 );
			undo.m_shown = false;
			ok           = ok && model.tools_changed( );
			model.rebuild( );
			ok = ok && !row_for( model, undo_row );

			return ok;
		}

		// an import's row: Import… always, Undo only while there
		// is an import; the row is rebuilt when that changes.
		bool tool_import_row( Config& config, SettingsModel& model, fake_undo_t& undo ) {
			const auto import_row = config.add(
			    { "tool_import", "client", "Practice", "Import", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			row_tool_t imports{ "tool_import" };
			imports.m_context     = &undo;
			imports.m_labels[ 0 ] = "Import…";
			imports.m_labels[ 1 ] = "Undo";
			imports.m_act         = import_press;

			// the second button, Undo, shows only while there is an import.
			imports.m_second_shown = undo_shown;
			undo.m_presses         = 0;
			bool ok                = model.set_row_tool( imports ) && row_for( model, import_row ) &&
			          row_for( model, import_row )->m_actions == 1 &&
			          std::strcmp( row_for( model, import_row )->m_action_label1, "Undo" ) == 0 &&
			          !model.act( import_row, 1 ) && model.act( import_row, 0 ) && undo.m_presses == 1;
			undo.m_shown = true;
			ok           = ok && model.tools_changed( );
			model.rebuild( );
			ok = ok && !model.tools_changed( ) && row_for( model, import_row )->m_actions == 2 &&
			     model.act( import_row, 1 ) && undo.m_presses == 11;

			return ok;
		}

		// a tool row shows its tool's state, not its setting's, and
		// switching it runs the tool; a row's buttons run their action. Tool
		// toggles have no Reset or menu.
		bool test_tool_rows( ) {
			fake_tool_t   tool;
			fake_undo_t   undo;
			Config        config;
			SettingsModel model( config );

			return tool_switch_rows( config, model, tool ) && tool_button_row( config, model, undo ) &&
			       tool_import_row( config, model, undo );
		}

		// a practice-only feature's tool row and tuning lock in Run
		// mode with their values kept; each Settings section holding some
		// gets a note, and Practice unlocks them.
		bool test_practice_only_rows( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok   = rows.install( config, client.sources( ) );
			const auto timescale = config.add( { "practice_timescale", "client", "Practice", "Practice timescale", "",
			                                     setting_type_t::decimal, 0.5, 0.1, 10.0, nullptr } );
			const auto noclip    = config.add(
                { "tool_noclip", "client", "Practice", "Noclip", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const auto wait  = config.add( { "recorded_partner_timing", "client", "Practice", "Partner timing", "",
			                                 setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const auto plain = config.add( { "plain_number", "client", "Interface", "A number", "",
			                                 setting_type_t::integer, 1.0, 0.0, 9.0, nullptr } );
			rows.rows_added( );
			SettingsModel model( config );
			model.set_row_state( &FeatureSettings::row_state, &rows );
			model.set_heading_state( &FeatureSettings::heading_state, &rows );

			// each tuning setting belongs to its feature.
			ok = ok && FeatureSettings::owner_of( "practice_timescale" ) == feature_t::timescale &&
			     FeatureSettings::owner_of( "plain_number" ) == feature_t::count;
			ok = ok && model.locked( timescale ) && model.locked( noclip ) && model.locked( wait ) &&
			     !model.locked( plain );
			ok = ok && !model.step( timescale, 1.0 ) && config.decimal( timescale ) == 0.5 && !model.toggle( noclip ) &&
			     model.step( plain, 1.0 );

			// every practice-only row is on the Session settings panel now,
			// which hides them in Run mode: no Settings section gets the note.
			const char* sections[ FeatureSettings::max_practice_sections ]{ };
			ok = ok && rows.practice_sections( sections, FeatureSettings::max_practice_sections ) == 0;
			char note[ 160 ]{ };
			FeatureSettings::heading_state( &rows, "Recorded partner", note, sizeof( note ) );
			ok = ok && note[ 0 ] == '\0';

			// in Practice mode the rows open up.
			client.m_mode = run_mode_t::practice;
			model.rebuild( );
			char none[ 160 ]{ };
			FeatureSettings::heading_state( &rows, "Recorded partner", none, sizeof( none ) );
			ok = ok && !model.locked( timescale ) && !model.locked( wait ) && model.step( timescale, 1.0 ) &&
			     config.decimal( timescale ) > 0.5 && none[ 0 ] == '\0';

			// a tool that can't be used where the player is (the recorded
			// partner out of challenge mode): its row alone is locked and says why.
			client.m_locked = "tool_noclip";
			ok              = ok && FeatureSettings::row_state( &rows, noclip, note, sizeof( note ) ) &&
			     text_is( note, "Not here" ) && !model.toggle( noclip ) && !model.locked( wait );
			client.m_locked = "";
			ok              = ok && !model.locked( noclip );
			rows.remove( );

			return ok;
		}

		// the tag of a setting's row, once shown; "(no row)" without one that has a menu.
		std::string row_tag( SettingsModel& model, setting_id_t setting ) {
			model.reveal( setting );

			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const row_t& row = model.rows( )[ index ];
				if( row.m_id == static_cast< std::int32_t >( setting ) && row.m_menu )
					return row.m_tag;
			}

			return "(no row)";
		}

		// a toggle bind switches the row as a click does, and is refused
		// where a click is (a practice-only row in Run mode).
		bool test_toggle_bind( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok = rows.install( config, client.sources( ) );
			SettingsModel   model( config );
			model.set_row_state( &FeatureSettings::row_state, &rows );
			model.set_row_menu( &FeatureSettings::row_menu, &rows );
			const auto ghost   = config.find( "feature_pb_ghost" );
			const auto funnel  = config.find( "feature_funnel_into_portals" );
			const auto rate    = config.find( "feature_partner_view_fps" );
			const auto restart = config.find( "feature_auto_restart" );
			const auto plain =
			    config.add( { "plain_switch", "client", "Interface", "A switch", "A setting that isn't a feature row.",
			                  setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );

			// what a row offers to bind, and toggling it.
			ok = ok && ( model.offers( ghost ) & row_offer::toggle_bind ) && model.toggle( ghost ) &&
			     client.value( feature_t::pb_ghost ) == 1 && model.toggle( ghost ) &&
			     client.value( feature_t::pb_ghost ) == 0;
			ok = ok && !model.toggle( funnel ) && config.toggle( funnel );
			ok = ok && model.offers( rate ) == ( row_offer::places | row_offer::value_bind ) &&
			     model.offers( plain ) == ( row_offer::places | row_offer::toggle_bind | row_offer::hold_binds ) &&
			     model.toggle( plain ) && config.toggle( plain ) &&
			     model.offers( config.find( "feature_newer_dxvk" ) ) == 0 &&
			     model.offers( config.find( FeatureSettings::places_setting ) ) == 0;

			// the row shows its first place, then how many more.
			ok = ok && rows.set_places( restart, one_place( only_in::coop | only_in::orange, 1.0 ) ) &&
			     text_is( row_tag( model, restart ).c_str( ), "Coop \xC2\xB7 Orange: On" );
			ok = ok &&
			     rows.set_places( rate, { exception_t{ { only_in::challenge_mode, {} }, 60.0 },
			                              exception_t{ { only_in::coop, {} }, 30.0 },
			                              exception_t{ { only_in::practice, {} }, 20.0 } } ) &&
			     text_is( row_tag( model, rate ).c_str( ), "CM: 60 \xC2\xB7 +2" ) && rows.set_places( rate, { } ) &&
			     text_is( row_tag( model, rate ).c_str( ), "" );
			rows.remove( );

			return ok;
		}

		// a row that isn't a feature's: its exceptions and holds change
		// what the config returns, never the saved value the screen shows.
		bool test_plain_rows( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok = rows.install( config, client.sources( ) );
			SettingsModel   model( config );
			model.set_row_state( &FeatureSettings::row_state, &rows );
			model.set_row_menu( &FeatureSettings::row_menu, &rows );
			rows.set_context( in_level( false, false, false, false, false ), "sp_a1_intro3" );

			// added after the context was known, as the features' settings are.
			const auto plain =
			    config.add( { "plain_switch", "client", "Interface", "A switch", "A setting that isn't a feature row.",
			                  setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			const auto rate =
			    config.add( { "plain_rate", "client", "Interface", "A number", "A number that isn't a feature row.",
			                  setting_type_t::integer, 5.0, 0.0, 10.0, nullptr } );
			const auto keep =
			    config.add( { "demos_keep", "client", "Demos", "Demos to keep", "How many demos are kept.",
			                  setting_type_t::integer, 100.0, 0.0, 1000.0, nullptr } );
			rows.rows_added( );
			ok = ok && rows.set_places( plain, one_place( only_in::coop, 1.0 ) ) && !config.toggle( plain );

			// a click changes the row's own value only.
			ok = ok && model.toggle( plain ) && config.saved( plain ) == 1.0 && config.toggle( plain ) &&
			     model.toggle( plain ) && config.saved( plain ) == 0.0 && !config.toggle( plain );

			// a number on two maps; it steps its own value, the exception stays.
			ok = ok && config.set_integer( rate, 8 ) &&
			     rows.set_places( rate, one_place( only_in::anywhere, 3.0, { "sp_a1_intro3", "sp_a1_intro4" } ) ) &&
			     config.integer( rate ) == 3 && model.step( rate, 1 ) && config.saved( rate ) == 9.0 &&
			     config.integer( rate ) == 3 && !rows.hold( rate, hold_t::on );
			char note[ 160 ]{ };
			ok = ok && !FeatureSettings::row_state( &rows, rate, note, sizeof( note ) ) &&
			     text_is( note, "2 maps here: 3" );

			// a hold wins over the exception until it is let go.
			rows.set_context( in_level( true, true, false, true, false ), "mp_coop_doors" );
			ok = ok && config.toggle( plain ) && config.integer( rate ) == 9 && rows.hold( plain, hold_t::off ) &&
			     !config.toggle( plain );
			rows.release_holds( );
			ok = ok && config.toggle( plain ) && config.overridden( plain );
			rows.set_context( in_level( false, false, false, false, false ), "sp_a2_bts6" );
			ok = ok && !config.toggle( plain ) && !config.overridden( plain ) && !config.overridden( rate );

			// the number of demos kept never reads as another: it would delete demos.
			ok = ok && model.offers( keep ) == 0 && !rows.set_places( keep, one_place( only_in::coop, 5.0 ) );
			rows.remove( );

			return ok;
		}

		// a locked section's rows keep their place while held: no map's value comes or goes there,
		// the other rows follow, and letting go applies where the player is then and reports what changed.
		bool test_section_places_held( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok   = rows.install( config, client.sources( ) );
			const auto      size = config.add(
                { "test_size", "client", "Crosshair", "Size", "", setting_type_t::integer, 6.0, 0.0, 64.0, nullptr } );
			const auto scale = config.find( "feature_crosshair_pixels" );
			const auto ghost = config.find( "feature_pb_ghost" );
			rows.rows_added( );
			ok = ok && rows.set_places( size, one_place( only_in::anywhere, 18.0, { "sp_a1_wakeup" } ) ) &&
			     rows.set_places( scale, one_place( only_in::anywhere, 48.0, { "sp_a1_intro1" } ) ) &&
			     rows.set_places( ghost, one_place( only_in::anywhere, 1.0, { "sp_a1_wakeup" } ) );

			// holding needs a locked section.
			rows.set_context( in_level( false, false, false, false, false ), "sp_a1_intro1" );
			rows.hold_section_places( );
			ok = ok && !rows.section_places_held( ) && config.integer( size ) == 6 &&
			     client.value( feature_t::crosshair_pixels ) == 48;

			// the attempt's transition: the Crosshair rows keep the first map's.
			rows.lock_section( "Crosshair", "locked" );
			rows.hold_section_places( );
			const auto menu   = rows.set_context( possible_conditions( { } ), "" );
			const auto wakeup = rows.set_context( in_level( false, false, false, false, false ), "sp_a1_wakeup" );
			ok                = ok && rows.section_places_held( ) && menu.empty( ) && wakeup.size( ) == 1 &&
			     wakeup[ 0 ].m_setting == ghost && client.value( feature_t::pb_ghost ) == 1 &&
			     config.integer( size ) == 6 && rows.acting( size ) == 6.0 && !rows.holding_here( size ) &&
			     client.value( feature_t::crosshair_pixels ) == 48 && rows.acting( scale ) == 48.0 &&
			     rows.holding_here( scale ) && rows.holding_here( scale )->m_value == 48.0;

			// let go: Wakeup's size comes and the first map's scale goes.
			const auto released = rows.release_section_places( );
			ok = ok && !rows.section_places_held( ) && released.size( ) == 2 && config.integer( size ) == 18 &&
			     client.value( feature_t::crosshair_pixels ) == 21 && rows.release_section_places( ).empty( );
			rows.lock_section( nullptr, nullptr );
			rows.remove( );

			return ok;
		}

		// exceptions are saved with the settings and come back at the next start.
		bool test_places_saved( ) {
			TempFolder folder{ "row_places" };
			{
				fake_client_t   client;
				Config          config;
				FeatureSettings rows;

				if( !config.load( folder.path( ) ) || !rows.install( config, client.sources( ) ) ||
				    !rows.set_places(
				        config.find( "feature_pb_ghost" ),
				        one_place( only_in::challenge_mode | only_in::practice, 1.0, { "sp_a1_intro3" } ) ) )
					return false;

				rows.remove( );

				// the Client's save, at its next save point.
				config.save( );
			}

			// the next start: at the menu no map is loaded, so the row is its own.
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok    = config.load( folder.path( ) ) && rows.install( config, client.sources( ) );
			const auto      ghost = config.find( "feature_pb_ghost" );
			ok                    = ok && rows.places( ghost ).size( ) == 1 &&
			     rows.places( ghost )[ 0 ].m_place.m_maps == std::vector< std::string >{ "sp_a1_intro3" } &&
			     client.value( feature_t::pb_ghost ) == 0;
			rows.set_context( in_level( false, false, false, false, true ), "sp_a1_intro3" );
			ok = ok && client.value( feature_t::pb_ghost ) == 1;
			rows.remove( );

			return ok;
		}

		// is the menu's entry at index labelled so?
		bool menu_label_is( const RowMenu& menu, std::size_t index, const char* label ) {
			return index < menu.count( ) && text_is( menu.items( )[ index ].m_label, label );
		}

		// what row 7 has: its offers, condition and binds, as the menu sets them.
		struct menu_row_t {
			std::uint32_t m_offers{ row_offer::conditions | row_offer::toggle_bind | row_offer::hold_binds };
			condition_t   m_condition{ only_in::anywhere };
			setting_id_t  m_bound_setting{ invalid_setting };
			std::uint32_t m_bound_kinds{ };
			int           m_binds{ };
		};

		std::uint32_t kind_bit( bind_kind_t kind ) {
			return 1u << static_cast< std::uint32_t >( kind );
		}

		// row 8 has only a toggle bind, any other row nothing.
		std::uint32_t menu_offers( void* context, setting_id_t setting ) {
			if( setting == 7 )
				return static_cast< menu_row_t* >( context )->m_offers;

			return setting == 8 ? row_offer::toggle_bind : 0u;
		}

		condition_t menu_condition( void* context, setting_id_t ) {
			return static_cast< menu_row_t* >( context )->m_condition;
		}

		bool menu_set_condition( void* context, setting_id_t, condition_t condition ) {
			static_cast< menu_row_t* >( context )->m_condition = condition;
			return true;
		}

		void menu_bind( void* context, setting_id_t setting, bind_kind_t kind ) {
			auto& row           = *static_cast< menu_row_t* >( context );
			row.m_bound_setting = setting;
			row.m_bound_kinds |= kind_bit( kind );
			++row.m_binds;
		}

		bool menu_bound( void* context, setting_id_t setting, bind_kind_t kind, char* keys, std::size_t size ) {
			const auto& row = *static_cast< menu_row_t* >( context );
			if( row.m_bound_setting != setting || !( row.m_bound_kinds & kind_bit( kind ) ) )
				return false;

			copy_text( keys, size, "F5" );
			return true;
		}

		bool menu_unbind( void* context, setting_id_t setting, bind_kind_t kind ) {
			auto& row = *static_cast< menu_row_t* >( context );
			if( row.m_bound_setting != setting || !( row.m_bound_kinds & kind_bit( kind ) ) )
				return false;

			row.m_bound_kinds &= ~kind_bit( kind );
			return true;
		}

		// a row menu source that records what the menu asks.
		RowMenu::source_t menu_source( menu_row_t& row ) {
			RowMenu::source_t source{ };
			source.m_context       = &row;
			source.m_offers        = menu_offers;
			source.m_condition     = menu_condition;
			source.m_set_condition = menu_set_condition;
			source.m_bind          = menu_bind;
			source.m_bound         = menu_bound;
			source.m_unbind        = menu_unbind;

			return source;
		}

		// a right press opens the menu, and conditions tick on and off in it.
		bool menu_conditions( RowMenu& menu, menu_row_t& row ) {
			// a left press opens nothing; a right press opens: two headings,
			// Anywhere, seven places and three binds; Anywhere ticked and first.
			menu.press( 7, 0 );
			bool ok = !menu.showing( );
			menu.press( 7, 1 );
			ok = ok && menu.showing( ) && menu.owner( ) == 7 && menu.count( ) == 13 &&
			     menu_label_is( menu, 0, "Only in" ) && menu.items( )[ 0 ].m_heading &&
			     menu_label_is( menu, 1, "Anywhere" ) && menu.items( )[ 1 ].m_checked && menu.highlighted( ) == 1 &&
			     menu_label_is( menu, 3, "Coop" ) && menu_label_is( menu, 9, "Bind" ) &&
			     menu_label_is( menu, 10, "Toggle" ) && menu_label_is( menu, 12, "Off while held" ) &&
			     menu.items( )[ 1 ].m_highlighted;

			// Coop then Orange: both ticked, Anywhere not, the menu stays.
			menu.pick( 3 );
			menu.pick( 5 );
			ok = ok && menu.showing( ) && row.m_condition == ( only_in::coop | only_in::orange ) &&
			     menu.items( )[ 3 ].m_checked && menu.items( )[ 5 ].m_checked && !menu.items( )[ 1 ].m_checked &&
			     menu.highlighted( ) == 5;
			menu.pick( 3 );
			ok = ok && row.m_condition == only_in::orange;
			menu.pick( 1 );
			ok = ok && row.m_condition == only_in::anywhere && menu.items( )[ 1 ].m_checked;

			return ok;
		}

		// the keys move through it, and Enter picks a bind.
		bool menu_keys( RowMenu& menu, menu_row_t& row ) {
			bool ok = true;
			// the keys: Up stops at the first entry, Down skips the heading,
			// End goes to the last; a heading can't be hovered or picked.
			menu.captured( ui_key::home, -1, 0 );
			menu.captured( ui_key::up, -1, 0 );
			ok = ok && menu.highlighted( ) == 1;
			menu.hover( 8 );
			menu.captured( ui_key::down, -1, 0 );
			ok = ok && menu.highlighted( ) == 10;
			menu.hover( 9 );
			menu.pick( 9 );
			ok = ok && menu.highlighted( ) == 10 && menu.showing( );
			menu.captured( ui_key::end, -1, 0 );
			ok = ok && menu.highlighted( ) == 12;

			// Enter picks the bind: the menu closes and the bind's page opens.
			menu.captured( ui_key::enter, -1, 0 );
			ok = ok && !menu.showing( ) && row.m_binds == 1 && row.m_bound_setting == 7 &&
			     row.m_bound_kinds == ( 1u << static_cast< std::uint32_t >( bind_kind_t::hold_off ) );

			return ok;
		}

		// a bound row offers to take its binds off.
		bool menu_removes( RowMenu& menu, menu_row_t& row ) {
			bool ok = true;
			// the bound row offers to remove it in place: the key is named,
			// the menu stays open and the entry goes once it is removed.
			ok = ok && menu.open( 7 ) && menu.count( ) == 14 && menu_label_is( menu, 12, "Off while held (F5)" ) &&
			     menu_label_is( menu, 13, "Remove: Off while held on F5" );
			menu.pick( 13 );
			ok = ok && menu.showing( ) && menu.count( ) == 13 && row.m_bound_kinds == 0 && menu.highlighted( ) == 1;

			// two binds: one can go, or both at once.
			row.m_bound_setting = 7;
			row.m_bound_kinds   = ( 1u << static_cast< std::uint32_t >( bind_kind_t::toggle ) ) |
			                    ( 1u << static_cast< std::uint32_t >( bind_kind_t::hold_on ) );
			ok = ok && menu.open( 7 ) && menu.count( ) == 16 && menu_label_is( menu, 15, "Remove all binds" );
			menu.pick( 15 );
			ok = ok && menu.showing( ) && menu.count( ) == 13 && row.m_bound_kinds == 0;

			return ok;
		}

		// it closes, and a row offers only what it has.
		bool menu_closes( RowMenu& menu, menu_row_t& row ) {
			bool ok = true;
			// a press outside or Escape closes; the wheel does nothing.
			ok = ok && menu.open( 7 );
			menu.captured( 0, -1, 1 );
			ok = ok && menu.showing( );
			menu.captured( 0, 0, 0 );
			ok = ok && !menu.showing( ) && menu.open( 7 );
			menu.captured( ui_key::escape, -1, 0 );
			ok = ok && !menu.showing( );

			// a plain row has only its toggle bind; a row without offers no menu.
			ok = ok && menu.open( 8 ) && menu.count( ) == 2 && menu_label_is( menu, 0, "Bind" ) &&
			     menu_label_is( menu, 1, "Toggle" ) && menu.highlighted( ) == 1;
			menu.captured( ui_key::space, -1, 0 );
			ok = ok && row.m_binds == 2 && row.m_bound_setting == 8 &&
			     row.m_bound_kinds == ( 1u << static_cast< std::uint32_t >( bind_kind_t::toggle ) ) &&
			     !menu.open( 9 ) && !menu.showing( );

			return ok;
		}

		// the menu: its entries, the keys, a condition picked and a bind.
		bool test_row_menu( ) {
			menu_row_t row;
			RowMenu    menu;
			menu.set_source( menu_source( row ) );

			return menu_conditions( menu, row ) && menu_keys( menu, row ) && menu_removes( menu, row ) &&
			       menu_closes( menu, row );
		}

		// the binds' commands, and telling them from other binds.
		bool test_bind_commands( ) {
			bind_kind_t kind{ };
			std::string setting;
			const bool  made =
			    setting_bind( bind_kind_t::toggle, "feature_hud" ) == "p2sr_setting_toggle feature_hud" &&
			    setting_bind( bind_kind_t::hold_on, "feature_pb_ghost" ) == "+p2sr_setting_on feature_pb_ghost" &&
			    setting_bind( bind_kind_t::hold_off, "ghost.opacity" ) == "+p2sr_setting_off ghost.opacity";
			const bool parsed = parse_setting_bind( " +p2sr_setting_off  feature_hud ", kind, setting ) &&
			                    kind == bind_kind_t::hold_off && setting == "feature_hud" &&
			                    parse_setting_bind( "p2sr_setting_toggle a.b_c", kind, setting ) &&
			                    kind == bind_kind_t::toggle && setting == "a.b_c" &&
			                    !parse_setting_bind( "-p2sr_setting_on feature_hud", kind, setting ) &&
			                    !parse_setting_bind( "+p2sr_setting_on", kind, setting ) &&
			                    !parse_setting_bind( "+p2sr_setting_on a b", kind, setting ) &&
			                    !parse_setting_bind( "+p2sr_setting_onx a", kind, setting ) &&
			                    !parse_setting_bind( "+jump", kind, setting );

			return made && parsed && std::strcmp( bind_kind_label( bind_kind_t::hold_on ), "On while held" ) == 0;
		}

		// a number's binds: worded as a toggle row's, each kind's
		// command and back, and what a press and a release give the row.
		bool test_number_bind_kinds( ) {
			const value_pair_t pair{ "console_height", 40.0, 60.0 };
			bind_kind_t        kind{ };
			std::string        setting;
			bool               ok = std::strcmp( bind_kind_label( bind_kind_t::values ), "Toggle" ) == 0 &&
			          std::strcmp( bind_kind_label( bind_kind_t::hold_second ), "Second value while held" ) == 0 &&
			          std::strcmp( bind_kind_label( bind_kind_t::hold_first ), "First value while held" ) == 0 &&
			          number_bind( bind_kind_t::hold_first ) && !number_bind( bind_kind_t::hold_on );
			ok = ok &&
			     setting_bind( bind_kind_t::hold_second, value_pair( pair ).c_str( ) ) ==
			         "+p2sr_setting_second console_height 40 60" &&
			     setting_bind( bind_kind_t::hold_first, value_pair( pair ).c_str( ) ) ==
			         "+p2sr_setting_first console_height 40 60" &&
			     parse_setting_bind( "+p2sr_setting_second console_height 40 60", kind, setting ) &&
			     kind == bind_kind_t::hold_second && setting == "console_height 40 60" &&
			     parse_setting_bind( "+p2sr_setting_first console_height 40 60", kind, setting ) &&
			     kind == bind_kind_t::hold_first &&
			     !parse_setting_bind( "+p2sr_setting_first console_height", kind, setting ) &&
			     !parse_setting_bind( "-p2sr_setting_second console_height 40 60", kind, setting );

			// a bind saved before there were holds loads as the toggle.
			ok = ok && parse_setting_bind( "p2sr_setting_switch console_height 40 60", kind, setting ) &&
			     kind == bind_kind_t::values && setting == "console_height 40 60";

			// toggle: each press goes to the other value, a release does nothing.
			double value{ };
			ok = ok && press_value( bind_kind_t::values, pair, 40.0, true, value ) && value == 60.0 &&
			     press_value( bind_kind_t::values, pair, 60.0, true, value ) && value == 40.0 &&
			     !press_value( bind_kind_t::values, pair, 40.0, false, value );

			// second while held: 60 down, 40 up, wherever the row was.
			ok = ok && press_value( bind_kind_t::hold_second, pair, 40.0, true, value ) && value == 60.0 &&
			     press_value( bind_kind_t::hold_second, pair, 60.0, false, value ) && value == 40.0 &&
			     press_value( bind_kind_t::hold_second, pair, 50.0, true, value ) && value == 60.0;

			// first while held: 40 down, 60 up.
			ok = ok && press_value( bind_kind_t::hold_first, pair, 60.0, true, value ) && value == 40.0 &&
			     press_value( bind_kind_t::hold_first, pair, 40.0, false, value ) && value == 60.0;
			ok = ok && !press_value( bind_kind_t::hold_on, pair, 40.0, true, value );

			// as the Controls page names them.
			return ok && values_label( bind_kind_t::values, pair ) == "40 / 60" &&
			       values_label( bind_kind_t::hold_second, pair ) == "60 while held, else 40" &&
			       values_label( bind_kind_t::hold_first, pair ) == "40 while held, else 60";
		}

		// does the key's press or release leave the console height at expected?
		bool key_gives( SettingsScreen& screen, const Config& config, setting_id_t height, bind_kind_t kind,
		                bool pressed, double expected ) {
			return screen.press_value( kind, { "console_height", 40.0, 60.0 }, pressed ) &&
			       config.saved( height ) == expected;
		}

		// a Settings number row's keys: a toggle and both holds, down
		// and up, change the row as typing it does; a switch row takes none.
		bool test_number_row_keys( ) {
			fake_client_t   client;
			Config          config;
			Ui              ui;
			FeatureSettings rows;
			bool            ok = rows.install( config, client.sources( ) );
			SettingsScreen  screen( config, ui );
			screen.set_row_menu( &FeatureSettings::row_menu, &rows, { } );
			const auto height = config.add( { "console_height", "client", "Console", "Console height", "",
			                                  setting_type_t::integer, 45.0, 20.0, 90.0, nullptr } );
			// a value bind walks its values.
			ok = ok && key_gives( screen, config, height, bind_kind_t::values, true, 60.0 ) &&
			     key_gives( screen, config, height, bind_kind_t::values, false, 60.0 ) &&
			     key_gives( screen, config, height, bind_kind_t::values, true, 40.0 );
			ok = ok && key_gives( screen, config, height, bind_kind_t::hold_second, true, 60.0 ) &&
			     key_gives( screen, config, height, bind_kind_t::hold_second, false, 40.0 );
			ok = ok && key_gives( screen, config, height, bind_kind_t::hold_first, true, 40.0 ) &&
			     key_gives( screen, config, height, bind_kind_t::hold_first, false, 60.0 );
			ok = ok && !screen.press_value( bind_kind_t::hold_second, { "feature_pb_ghost", 0.0, 1.0 }, true ) &&
			     !screen.press_value( bind_kind_t::values, { "no_such_row", 0.0, 1.0 }, true );
			rows.remove( );

			return ok;
		}

		// what the menu's place entries read and open.
		struct place_menu_row_t {
			FeatureSettings* m_rows;
			Config*          m_config;
			setting_id_t     m_edited{ invalid_setting };
			std::int32_t     m_index{ -2 };
		};

		std::uint32_t place_offers( void* context, setting_id_t setting ) {
			return static_cast< place_menu_row_t* >( context )->m_rows->offers( setting );
		}

		bool place_words_of( void* context, setting_id_t setting, std::size_t index, char* label, std::size_t size ) {
			const auto& row = *static_cast< place_menu_row_t* >( context );

			return place_item( row.m_rows->places( setting ), *row.m_config->info( setting ), index, label, size );
		}

		void place_edit( void* context, setting_id_t setting, std::int32_t index ) {
			auto& row    = *static_cast< place_menu_row_t* >( context );
			row.m_edited = setting;
			row.m_index  = index;
		}

		// the menu lists each place, and a pick opens the editor on it.
		bool menu_lists_places( RowMenu& menu, place_menu_row_t& row, setting_id_t rate ) {
			bool ok = true;
			// open it from the row.
			menu.press( static_cast< std::int32_t >( rate ), 1 );
			ok = ok && menu.showing( ) && menu_label_is( menu, 0, "By place" ) && menu.items( )[ 0 ].m_heading &&
			     menu_label_is( menu, 1, "Challenge mode: 60" ) && menu_label_is( menu, 2, "Portal Gun: 30" ) &&
			     menu_label_is( menu, 3, "Add a place\xE2\x80\xA6" ) && menu_label_is( menu, 4, "Bind" );
			menu.pick( 2 );
			ok = ok && !menu.showing( ) && row.m_edited == rate && row.m_index == 1;
			menu.press( static_cast< std::int32_t >( rate ), 1 );
			menu.pick( 3 );
			ok = ok && row.m_index == -1;

			return ok;
		}

		// a full list offers no more.
		bool menu_full_list( RowMenu& menu, FeatureSettings& rows, setting_id_t rate ) {
			bool ok = true;
			ok      = ok && rows.set_places( rate, std::vector< exception_t >(
                                                  max_exceptions, exception_t{ { only_in::coop, {} }, 30.0 } ) );
			menu.press( static_cast< std::int32_t >( rate ), 1 );
			ok = ok && menu_label_is( menu, max_exceptions, "Coop: 30" ) &&
			     menu_label_is( menu, max_exceptions + 1, "Bind" );

			return ok;
		}

		// a row's menu lists its places by name and value, then Add a place;
		// either opens the place editor.
		bool test_place_menu( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok   = rows.install( config, client.sources( ) );
			const auto      rate = config.find( "feature_partner_view_fps" );

			// a rate with its own value by place.
			ok = ok && rows.set_places( rate, { exception_t{ { only_in::challenge_mode, {} }, 60.0 },
			                                    exception_t{ { only_in::anywhere, { "sp_a1_intro3" } }, 30.0 } } );

			// the menu over the rows' places.
			place_menu_row_t  row{ &rows, &config };
			RowMenu::source_t source{ };
			source.m_context    = &row;
			source.m_offers     = place_offers;
			source.m_place      = place_words_of;
			source.m_edit_place = place_edit;
			RowMenu menu;
			menu.set_source( source );

			// its entries, then a full list.
			ok = ok && menu_lists_places( menu, row, rate ) && menu_full_list( menu, rows, rate );
			menu.close( );
			rows.remove( );

			return ok;
		}

		// a switch's place: where it holds, its value and its maps.
		bool editor_switch_place( PlaceEditor& editor, FeatureSettings& rows, setting_id_t ghost ) {
			bool ok = true;
			// a new place for a switch starts on (the row is off), picked, and
			// is added once it names somewhere.
			ok = ok && editor.open( ghost, -1 ) && editor.showing( ) && editor.line_count( ) == 1 &&
			     editor.picked( ) == 0 && editor.lines( )[ 0 ].m_draft && editor.lines( )[ 0 ].m_on &&
			     rows.places( ghost ).empty( );
			editor.flip( 4 );
			editor.flip( 1 );
			ok = ok && rows.places( ghost ).size( ) == 1 &&
			     rows.places( ghost )[ 0 ].m_place.m_where == ( only_in::coop | only_in::challenge_mode ) &&
			     !editor.lines( )[ 0 ].m_draft;
			editor.toggle_value( 0 );
			ok = ok && rows.places( ghost )[ 0 ].m_value == 0.0;

			// maps from the search, by name; Any map clears them.
			editor.open_maps( );
			editor.search_maps( "portal gun" );

			// the search finds the one map; tick it.
			ok = ok && editor.map_count( ) == 1 && text_is( editor.maps( )[ 0 ].m_name, "Portal Gun" );
			if( ok )
				editor.toggle_map( static_cast< std::size_t >( editor.maps( )[ 0 ].m_index ) );

			// the place holds the map, and its box is ticked.
			ok = ok && rows.places( ghost )[ 0 ].m_place.m_maps == std::vector< std::string >{ "sp_a1_intro3" } &&
			     editor.maps( )[ 0 ].m_checked;
			editor.any_map( );
			ok = ok && rows.places( ghost )[ 0 ].m_place.m_maps.empty( );

			// a line that names nothing stays in the editor but not in the row's list.
			editor.flip( 1 );
			editor.flip( 4 );
			ok = ok && rows.places( ghost ).empty( ) && editor.line_count( ) == 1 && editor.lines( )[ 0 ].m_draft;
			editor.close( );
			ok = ok && !editor.showing( ) && editor.line_count( ) == 0;

			return ok;
		}

		// a number's places: typed, stepped, reordered and picked.
		bool editor_number_places( PlaceEditor& editor, FeatureSettings& rows, setting_id_t rate ) {
			bool ok = true;
			// a number starts at the row's value; typed and stepped as the row is.
			ok = ok && editor.open( rate, -1 ) && editor.lines( )[ 0 ].m_draft;
			editor.flip( 5 );
			editor.set_value( 0, "250" );
			editor.set_value( 0, "lots" );
			ok = ok && rows.places( rate ).size( ) == 1 && rows.places( rate )[ 0 ].m_value == 250.0;
			editor.step_value( 0, 1.0 );
			ok = ok && rows.places( rate )[ 0 ].m_value > 250.0;

			// the whole list shows: a second place added, then moved up before
			// the first; picking a line opens its place, again folds it.
			editor.add( );
			ok = ok && editor.line_count( ) == 2 && editor.picked( ) == 1;
			editor.flip( 6 );
			editor.move( 1, -1 );
			ok = ok && editor.picked( ) == 0 && rows.places( rate ).size( ) == 2 &&
			     rows.places( rate )[ 0 ].m_place.m_where == only_in::practice && editor.lines( )[ 0 ].m_first &&
			     editor.lines( )[ 1 ].m_last && text_is( editor.lines( )[ 1 ].m_place, "Full game" );
			editor.pick( 1 );
			ok = ok && editor.picked( ) == 1;
			editor.pick( 1 );
			ok = ok && editor.picked( ) == -1;

			return ok;
		}

		// opening on one place, removing it, and what opens nothing.
		bool editor_open_and_remove( PlaceEditor& editor, FeatureSettings& rows, setting_id_t rate ) {
			bool ok = true;
			// opened from the menu on one place: the whole list, that one picked.
			ok = ok && editor.open( rate, 1 ) && editor.line_count( ) == 2 && editor.picked( ) == 1;

			// Remove takes a line out; the editor stays open.
			editor.remove( 0 );
			ok = ok && editor.showing( ) && editor.line_count( ) == 1 && editor.picked( ) == 0 &&
			     rows.places( rate ).size( ) == 1 && rows.places( rate )[ 0 ].m_place.m_where == only_in::fullgame;

			// an index past the list, or a row with no value to set, opens nothing.
			ok = ok && !editor.open( rate, 5 ) && !editor.open( invalid_setting, -1 );

			return ok;
		}

		// the place editor: the row's whole list, each line's where, maps and
		// value going into the row's list as they change.
		bool test_place_editor( ) {
			fake_client_t   client;
			Config          config;
			FeatureSettings rows;
			bool            ok    = rows.install( config, client.sources( ) );
			const auto      ghost = config.find( "feature_pb_ghost" );
			const auto      rate  = config.find( "feature_partner_view_fps" );
			ok                    = ok && config.set_integer( rate, 500 );
			PlaceEditor           editor( config );
			PlaceEditor::source_t source{ };
			source.m_context = &rows;
			source.m_places  = []( void* context, setting_id_t setting ) {
                return static_cast< FeatureSettings* >( context )->places( setting );
			};

			// the editor saves places back to the rows.
			source.m_set_places = []( void* context, setting_id_t setting,
			                          const std::vector< exception_t >& exceptions ) {
				return static_cast< FeatureSettings* >( context )->set_places( setting, exceptions );
			};

			editor.set_source( source );

			// each kind of line in turn.
			ok = ok && editor_switch_place( editor, rows, ghost ) && editor_number_places( editor, rows, rate ) &&
			     editor_open_and_remove( editor, rows, rate );
			rows.remove( );

			return ok;
		}

		// Key & conditions has no button: a right press on a row opens
		// its menu, a left one doesn't, and a row without one gets none.
		bool test_row_right_click( ) {
			fake_client_t     client;
			Config            config;
			Ui                ui;
			FeatureSettings   rows;
			bool              ok = rows.install( config, client.sources( ) );
			SettingsScreen    screen( config, ui );
			RowMenu::source_t source{ };
			source.m_offers = []( void* context, setting_id_t setting ) {
				return static_cast< FeatureSettings* >( context )->offers( setting );
			};

			// the screen's row menu, offering what the rows offer.
			source.m_context = &rows;
			screen.set_row_menu( &FeatureSettings::row_menu, &rows, source );
			const auto ghost = config.find( "feature_pb_ghost" );
			const auto dxvk  = config.find( "feature_newer_dxvk" );

			// a left press opens nothing, nor does a row without a menu; a right press opens it.
			screen.press_row( ghost, 0 );
			ok = ok && !screen.menu( ).showing( );
			screen.press_row( dxvk, 1 );
			ok = ok && !screen.menu( ).showing( );
			screen.press_row( ghost, 1 );
			ok = ok && screen.menu( ).showing( ) && screen.menu( ).owner( ) == static_cast< std::int32_t >( ghost ) &&
			     screen.menu( ).count( ) > 0;
			rows.remove( );

			return ok;
		}

		// the command and back, and the switch between the two values.
		bool value_bind_command( ) {
			bind_kind_t  kind{ };
			std::string  setting;
			value_pair_t pair{ };
			bool         ok = setting_bind( bind_kind_t::values, value_pair( { "cl_fov", 90.0, 110.5 } ).c_str( ) ) ==
			              "p2sr_setting_switch cl_fov 90 110.5" &&
			          parse_setting_bind( "p2sr_setting_switch  cl_fov 90  110.5 ", kind, setting ) &&
			          kind == bind_kind_t::values && setting == "cl_fov 90 110.5" &&
			          parse_value_pair( setting, pair ) && pair.m_name == "cl_fov" && pair.m_first == 90.0 &&
			          pair.m_second == 110.5 && !parse_setting_bind( "p2sr_setting_switch cl_fov 90", kind, setting ) &&
			          !parse_setting_bind( "p2sr_setting_switch cl_fov 90 x", kind, setting ) &&
			          !parse_setting_bind( "p2sr_setting_switch cl_fov 90 100 110", kind, setting );

			// from one to the other and back; from anywhere else, to the further.
			ok = ok && other_value( pair, 90.0 ) == 110.5 && other_value( pair, 110.5 ) == 90.0 &&
			     other_value( pair, 60.0 ) == 110.5;

			return ok;
		}

		bool take_command( void* context, const char* command ) {
			*static_cast< std::string* >( context ) = command;
			return true;
		}

		// the bar takes two values in range, and what the key does with them.
		bool value_bind_bar( ) {
			bool ok = true;
			// what each bind kind takes.
			std::string taken;
			ValueBind   bar;
			bar.set_capture( take_command, &taken );

			// one value isn't enough, and neither is one out of the range.
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true } );
			bar.choose_key( );
			ok = ok && bar.showing( ) && taken.empty( );
			bar.set( 1, "200" );
			bar.choose_key( );
			ok = ok && bar.showing( ) && taken.empty( );
			bar.set( 1, "110" );
			bar.choose_key( );
			ok = ok && !bar.showing( ) && taken == "p2sr_setting_switch cl_fov 90 110";

			// what the key does: picked in the bar, or where the row's menu
			// opened it; a kind that isn't a number's is the toggle.
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true } );
			bar.pick( 1 );
			bar.set( 1, "110" );
			bar.choose_key( );
			ok = ok && taken == "+p2sr_setting_second cl_fov 90 110";
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true }, bind_kind_t::hold_first );
			bar.pick( 7 );
			bar.set( 1, "110" );
			bar.choose_key( );
			ok = ok && taken == "+p2sr_setting_first cl_fov 90 110";
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true }, bind_kind_t::hold_on );
			ok = ok && bar.kind( ) == bind_kind_t::values;
			bar.close( );

			// closed, it takes nothing.
			taken.clear( );
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true } );
			bar.close( );
			bar.set( 1, "110" );
			bar.choose_key( );

			ok = ok && taken.empty( );

			return ok;
		}

		// a key's two values: the command and back, the switch between
		// them, and the bar that takes them.
		bool test_value_binds( ) {
			return value_bind_command( ) && value_bind_bar( );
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
			                      practice.find( "Savestates & bookmarks:bookmark_slot,|" ) != std::string::npos &&
			                      practice.find( "guest_bookmarks" ) == std::string::npos &&
			                      hosting.find( "bookmark_slot,guest_bookmarks," ) != std::string::npos &&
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
		    { "settings row toggle bind", test_toggle_bind },
		    { "settings tool rows", test_tool_rows },
		    { "settings practice-only rows", test_practice_only_rows },
		    { "settings row steps", test_row_steps },
		    { "settings row plain rows", test_plain_rows },
		    { "settings section places held", test_section_places_held },
		    { "settings row places saved", test_places_saved },
		    { "settings row menu", test_row_menu },
		    { "settings row menu lists places", test_place_menu },
		    { "settings place editor", test_place_editor },
		    { "settings row bind commands", test_bind_commands },
		    { "settings row value binds", test_value_binds },
		    { "settings number bind kinds", test_number_bind_kinds },
		    { "settings number row keys", test_number_row_keys },
		    { "settings row right click", test_row_right_click },
		    { "settings keyboard rows", test_keyboard_rows },
		    { "settings file order", test_settings_file_order },
		    { "settings listed rows", test_listed_rows },
		    { "settings reset only when changed", test_reset_when_changed },
		    { "settings trigger section label", test_trigger_section_label },
		    { "settings session rows", test_session_rows },
		    { "settings session layout", test_session_layout },
		    { "settings session run section", test_session_run_section },
		    { "settings session panel", test_session_panel },
		    { "settings regroup keeps every row", test_regroup_keeps_rows },

		    { "settings player descriptions", test_player_descriptions },
		};
	}

	test_table_t settings_tests( ) noexcept {
		return make_table( tests );
	}
}
