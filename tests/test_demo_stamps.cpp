#include "blake3.h"
#include "boards/board_runs.h"
#include "bridge/loaded_save.h"
#include "bridge/save_redirect.h"
#include "config.h"
#include "custom_actions/custom_actions.h"
#include "demo_files/demo_carried.h"
#include "demo_files/demo_entities.h"
#include "demo_files/demo_lag.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_reader.h"
#include "demo_files/demo_runner.h"
#include "demo_files/demo_signals.h"
#include "demo_files/demo_usercmds.h"
#include "demo_support.h"
#include "demos/demo_commands.h"
#include "demos/demo_signature.h"
#include "demos/demo_stamps.h"
#include "demos/demo_start.h"
#include "demos/demo_timing.h"
#include "demos/demo_values.h"
#include "demos/demos.h"
#include "demos/stamp_summary.h"
#include "demos/watched_run.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "hud/hud.h"
#include "mod_instance.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "os.h"
#include "practice/practice_rows.h"
#include "png_test_support.h"
#include "private_member.h"
#include "run/rules.h"
#include "run/run_mode.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"
#include "version.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <type_traits>
#include <vector>

namespace p2sr::tests {
	namespace {
		// -- what the client's parts have, which no player gave them here --

		// a loaded mod, as far as a demo tells of it.
		struct given_mod_t {
			mods::mod_status_t   m_status{ };
			mods::mod_manifest_t m_manifest;
			std::string          m_library;  // a native one's
			std::string          m_element;  // the id of its HUD element that shows; empty for none
		};

		void give_mods( mods::ModLoader& loader, const std::vector< given_mod_t >& given );

		// the loader keeps each in a type of its own.
		template < auto list >
		struct mod_list_t {
			friend void give_mods( mods::ModLoader& loader, const std::vector< given_mod_t >& given ) {
				auto& loaded     = loader.*list;
				using instance_t = typename std::decay_t< decltype( loaded ) >::value_type::element_type;
				loaded.clear( );

				for( const given_mod_t& mod : given ) {
					instance_t& instance    = *loaded.emplace_back( std::make_unique< instance_t >( ) );
					instance.m_status       = mod.m_status;
					instance.m_manifest     = mod.m_manifest;
					instance.m_library_path = mod.m_library;

					if( !mod.m_element.empty( ) )
						instance.m_hud.push_back( mod.m_element );
				}
			}
		};

		template struct mod_list_t< &mods::ModLoader::m_mods >;

		void opened_as( LoadedSave& save, const std::string& file, const std::string& name );

		// the game opened this file as the save of that name.
		template < auto opened >
		struct opened_save_t {
			friend void opened_as( LoadedSave& save, const std::string& file, const std::string& name ) {
				save.opened( file.c_str( ) );
				( save.*opened ).m_path = name;
			}
		};

		template struct opened_save_t< &LoadedSave::m_opened >;

		std::atomic_bool FeatureBase::* g_feature_on{ };
		double fullgame::Timer::* g_paused_seconds{ };
		run_mode::game_setup_t run_mode::RunMode::* g_setup{ };
		std::vector< modpacks::mount_t > modpacks::Modpacks::* g_mounted{ };
		std::vector< custom_actions::ready_action_t > custom_actions::CustomActions::* g_ready{ };
	}

	template struct private_member_t< g_feature_on, &FeatureBase::m_on >;
	template struct private_member_t< g_paused_seconds, &fullgame::Timer::m_wakeup_paused_seconds >;
	template struct private_member_t< g_setup, &run_mode::RunMode::m_game >;
	template struct private_member_t< g_mounted, &modpacks::Modpacks::m_mounted >;
	template struct private_member_t< g_ready, &custom_actions::CustomActions::m_ready >;

	namespace {
		// -- a recording's whole life --

		std::string g_stamp_mod_library;  // a library loaded in the test, as a native mod's

		// stops at the first loaded library with a file to hash (not the test itself, not Linux's vDSO).
		bool find_mod_library( const os::module_info_t& module, void* ) {
			std::error_code error;

			if( demos::fold_path( module.m_path ) != demos::fold_path( os::executable_path( ) ) &&
			    std::filesystem::is_regular_file( std::filesystem::u8path( module.m_path ), error ) )
				g_stamp_mod_library = module.m_path;

			return g_stamp_mod_library.empty( );
		}

		// one stamped recording across two files: what is set up, and what each check leaves for the next.
		struct stamped_run_t : stamp_rig_t {
			// what the timer counted for the pauses on Wakeup.
			void set_paused_ticks( std::int32_t ticks ) {
				const double seconds = static_cast< double >( ticks ) * static_cast< double >( default_interval_per_tick );

				m_client.get< fullgame::Timer >( ).*g_paused_seconds = seconds;
			}

			std::string m_first{ m_folder.file( "demo.dem" ) };
			std::string m_second{ m_folder.file( "demo_2.dem" ) };
		};

		// the stamps install with a native mod, and take its name once.
		bool stamps_install( stamped_run_t& run ) {
			demos::DemoStamps& stamps = run.m_stamps;

			// a library the test process has loaded stands in for a native mod's.
			g_stamp_mod_library.clear( );
			os::for_each_module( &find_mod_library, nullptr );

			given_mod_t mod;
			mod.m_status.m_id     = "ghost";
			mod.m_status.m_loaded = true;
			mod.m_status.m_native = true;
			mod.m_library         = g_stamp_mod_library;
			give_mods( run.m_client.get< mods::ModLoader >( ), { mod } );

			// install with the mod, test mode on and 100 timed pause ticks.
			( run.m_client.get< run_mode::RunMode >( ).*g_setup ).m_test_mode = true;
			run.set_paused_ticks( 100 );

			// noclip is switched on, which only Practice mode lets it be.
			const auto noclip                             = static_cast< std::size_t >( practice::Noclip::which( ) );
			run.m_client.client( ).features( )[ noclip ]  = 1;
			run.m_client.client( ).available( )[ noclip ] = true;
			const bool installed                          = run.start( ) && run.m_recorder.m_files.m_ready && !g_stamp_mod_library.empty( );

			// names: one per library, never SAR's or the client's, in any case.
			const char* library = g_stamp_mod_library.c_str( );
			const bool  named   = !stamps.register_name( library, "SAR", 1 ) &&
			                   !stamps.register_name( library, "p2sr", 1 ) && !stamps.register_name( library, "", 1 ) &&
			                   stamps.register_name( library, "Ghost", 2 ) &&
			                   !stamps.register_name( library, "Other", 1 ) &&
			                   !stamps.register_name( "elsewhere.dll", "ghost", 1 ) &&
			                   !stamps.write( library, "x", 1 ) && !stamps.recording( );
			stamps.set_start_listener(
			    []( void* context ) {
				    static_cast< demos::DemoStamps* >( context )->write( g_stamp_mod_library.c_str( ), "start", 5 );
			    },
			    &stamps );

			if( !( installed && named ) )
				std::printf( "  installed=%d named=%d\n", installed, named );

			return installed && named;
		}

		// the first file opens with the record and snapshot, then takes each change.
		bool stamps_record( stamped_run_t& run ) {
			demos::DemoStamps& stamps = run.m_stamps;
			FakeRecorder&      sink   = run.m_recorder;
			Events&            events = run.m_events;
			game_state_t&      state  = run.m_state;

			// the timer starts before the recording takes data: its entry waits.
			copy_text( state.m_map, "sp_a1_intro3" );
			events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 100 } );
			const bool waited = sink.m_writes == 0;

			// the file opens, and has all of it at once (stamps_start).
			sink.m_tick = 2;
			sink.open( );
			const bool snapshot = stamps.recording( ) && sink.m_listener && sink.m_writes > 0;

			// a frame that changes nothing writes nothing. the first one says how frames are counted.
			sink.m_tick = 3;
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const std::size_t before = sink.m_writes;
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			const bool quiet = sink.m_writes == before;

			// changes: a variable, practice mode, a split, a pause.
			sink.m_tick = 20;
			sink.set_variable( "sv_cheats", "1" );
			run.m_client.client( ).apply_mode( run_mode_t::practice );
			events.dispatch( frame_event_t{ 2, 0.016f, &state } );
			events.dispatch( timer_split_event_t{ timer_kind_t::challenge_mode, "Door", 0, 30, 30, true } );

			// an ordinary pause the timer adds nothing for is untimed;
			// one on Wakeup for which it adds 45 ticks says so, apart from
			// how long it lasted.
			sink.m_tick    = 25;
			state.m_paused = true;
			events.dispatch( frame_event_t{ 3, 0.016f, &state } );
			g_stamp_clock += 500;
			state.m_paused = false;
			events.dispatch( frame_event_t{ 4, 0.5f, &state } );
			sink.m_tick    = 30;
			state.m_paused = true;
			events.dispatch( frame_event_t{ 5, 0.016f, &state } );
			g_stamp_clock += 1000;
			run.set_paused_ticks( 145 );
			state.m_paused = false;
			events.dispatch( frame_event_t{ 6, 1.0f, &state } );

			if( !( waited && snapshot && quiet ) )
				std::printf( "  waited=%d snapshot=%d (%u) quiet=%d\n", waited, snapshot,
				             static_cast< unsigned >( sink.m_writes ), quiet );

			return waited && snapshot && quiet;
		}

		// a level change closes the first file and opens the second, which ends at the finish.
		bool stamps_change_level( stamped_run_t& run ) {
			demos::DemoStamps& stamps  = run.m_stamps;
			FakeRecorder&      sink    = run.m_recorder;
			Events&            events  = run.m_events;
			const char*        library = g_stamp_mod_library.c_str( );
			const std::string& first   = run.m_first;
			const std::string& second  = run.m_second;

			// the level ends, and the old file stops taking data (its tick below 0). the engine closes it and it is
			// signed; what comes before the next one takes data waits for it.
			sink.m_tick = 40;
			sink.end_file( true );
			sink.m_takes                    = false;
			const std::size_t closed_writes = sink.m_writes;
			events.dispatch( timer_split_event_t{ timer_kind_t::challenge_mode, "Hall", 1, 40, 10, true } );
			sink.close( first, true );
			const bool queued = stamps.recording( ) && stamps.write( library, "between", 7 ) &&
			                    sink.m_writes == closed_writes;

			// the next level's file, stopped by the challenge mode timer.
			sink.m_tick  = 2;
			sink.m_takes = true;
			sink.open( );
			sink.m_tick = 10;
			events.dispatch( cm_timer_stop_event_t{ 150, 50, true } );
			sink.close( second, false );
			const std::size_t after_stop = sink.m_writes;
			events.dispatch( timer_finish_event_t{ timer_kind_t::challenge_mode, 50, default_interval_per_tick, 50.0 / 60.0 } );
			const bool stopped = !stamps.recording( ) && sink.m_writes == after_stop && !sink.m_listener;
			run.flush( );

			if( !( queued && stopped ) )
				std::printf( "  queued=%d stopped=%d\n", queued, stopped );

			return queued && stopped;
		}

		// does the file's record hold the client, the mod, the game's engine and nothing named besides?
		bool record_listed( const demos::stamp::report_t& report, const blake3_digest_t& exe_hash ) {
			namespace stamp = demos::stamp;

			if( report.m_records.size( ) != 1 || report.m_records[ 0 ].m_entries.size( ) < 2 )
				return false;

			const std::vector< stamp::plugin_entry_t >& entries = report.m_records[ 0 ].m_entries;
			const std::string                           engine  = std::string{ "bin/" } + sdk::module_files::engine;
			std::size_t                                 engines{ };

			// past the client and the mod there are only the game's engine and what the test's own folder loaded (the bundled
			// DXVK, when a build has it): unnamed, the client's.
			for( std::size_t index = 2; index < entries.size( ); ++index ) {
				const stamp::plugin_entry_t& entry = entries[ index ];

				if( entry.m_kind == stamp::kind_first_party && entry.m_file == engine )
					++engines;
				else if( entry.m_kind != stamp::kind_registered || !entry.m_name.empty( ) )
					return false;
			}

			return engines == 1 && entries[ 0 ].m_name == stamp::client_name && entries[ 0 ].m_hash == exe_hash &&
			       entries[ 1 ].m_name == "Ghost" && report.m_summary == entries;
		}

		// how many of these the file starts with.
		std::size_t at_start( const demos::stamp::report_t& report, demos::stamp::message_t type ) {
			std::size_t count{ };

			for( const demos::stamp::entry_t& entry : report.m_entries )
				count += entry.m_type == type && !entry.m_change && !entry.m_before ? 1 : 0;

			return count;
		}

		// what each file starts with, once: when and by which client, its state with a row per feature, the variables, the
		// modpacks, the content mods and their HUD elements (none), and what it says of the game's files and scripts.
		bool stamps_start( const demos::stamp::report_t& report ) {
			namespace stamp = demos::stamp;
			bool whole      = at_start( report, stamp::message_feature ) == feature_count( );

			for( const stamp::message_t once : { stamp::message_timestamp, stamp::message_client, stamp::message_mode,
			                                     stamp::message_run_status, stamp::message_badge, stamp::message_test_mode,
			                                     stamp::message_modpacks, stamp::message_content_mods,
			                                     stamp::message_content_hud, stamp::message_script_watch } ) {
				if( at_start( report, once ) == 1 )
					continue;

				std::printf( "  message %u: %zu at the start\n", static_cast< unsigned >( once ), at_start( report, once ) );
				whole = false;
			}

			return whole && at_start( report, stamp::message_variable ) == 2;
		}

		// the first file: signed, listed, its pauses timed or not, and what the card says.
		bool stamps_first_file( const demos::stamp::report_t& first_report, const blake3_digest_t& exe_hash ) {
			namespace stamp = demos::stamp;

			// the pauses, as entries and as the report's line.
			std::vector< std::string > paused;

			for( const stamp::entry_t& entry : first_report.m_entries ) {
				if( entry.m_type == stamp::message_pause )
					paused.push_back( entry.m_value );
			}

			std::vector< std::string > lines;
			demos::print_report( first_report, &collect_line, &lines );
			const bool timed = paused.size( ) == 2 && paused[ 0 ] == "30 ticks paused, untimed" &&
			                   paused[ 1 ] == "60 ticks paused, timed: 45 ticks counted" &&
			                   std::find( lines.begin( ), lines.end( ),
			                              "pauses: 2, 1 timed, 45 ticks the timer counted for them" ) != lines.end( );

			// the entries, and what the card says.
			const auto* test_mode = stamp::find( first_report, stamp::message_test_mode );
			const auto* resume    = stamp::find( first_report, stamp::message_timer );
			const bool  entries   = stamp::valid( first_report ) && stamps_start( first_report ) &&
			                     record_listed( first_report, exe_hash ) &&
			                     first_report.m_plugin_data.size( ) == 1 && test_mode && test_mode->m_value == "on" &&
			                     resume && resume->m_value == "resume 2023-11-14 22:13:21.500 UTC 60" && timed;

			demos::stamp_summary_t summary{ };
			demos::summarize( first_report, summary, default_interval_per_tick );
			const bool summarized =
			    text_is( summary.m_client,
			             ( std::string{ version( ) } + " \xC2\xB7 Practice mode \xC2\xB7 Practice only" ).c_str( ) ) &&
			    text_is( summary.m_plugins,
			             ( std::to_string( first_report.m_summary.size( ) ) + " recorded" ).c_str( ) ) &&
			    text_is( summary.m_settings, "2 at the start \xC2\xB7 4 changes" );

			if( !( entries && summarized ) )
				std::printf( "  first: entries=%d summarized=%d (%s | %s | %s) %s\n", entries, summarized,
				             summary.m_client, summary.m_plugins, summary.m_settings,
				             first_report.m_problems.empty( ) ? "" : first_report.m_problems[ 0 ].c_str( ) );

			return entries && summarized;
		}

		// the second file: its own record, the timer's entries and the mode it was in.
		bool stamps_second_file( const demos::stamp::report_t& second_report, const blake3_digest_t& exe_hash ) {
			namespace stamp = demos::stamp;

			// count the timer, pause and result entries.
			std::size_t timers{ }, pauses{ }, results{ };

			for( const stamp::entry_t& entry : second_report.m_entries ) {
				timers += entry.m_type == stamp::message_timer ? 1 : 0;
				pauses += entry.m_type == stamp::message_pause ? 1 : 0;
				results += entry.m_type == stamp::message_speedrun &&
				                   entry.m_value == "Door 30, Hall 10, finish 10; total 50 ticks"
				               ? 1
				               : 0;
			}

			const auto* mode_now = stamp::find( second_report, stamp::message_mode );
			const bool  entries  = stamp::valid( second_report ) && stamps_start( second_report ) &&
			                     record_listed( second_report, exe_hash ) &&
			                     second_report.m_plugin_data.size( ) == 2 &&
			                     second_report.m_plugin_data[ 0 ].m_version == 2 && timers == 2 && pauses == 0 &&
			                     results == 1 && mode_now && mode_now->m_value == "practice";

			if( !entries )
				std::printf( "  second: entries=%d, %u %u %u %s\n", entries, static_cast< unsigned >( timers ),
				             static_cast< unsigned >( pauses ), static_cast< unsigned >( results ),
				             second_report.m_problems.empty( ) ? "" : second_report.m_problems[ 0 ].c_str( ) );

			return entries;
		}

		// a recording's whole life: the snapshot, changes, a level change and two signed files.
		bool test_stamps( ) {
			namespace stamp = demos::stamp;
			stamped_run_t run;

			// install, record the first file and change level.
			if( !stamps_install( run ) || !stamps_record( run ) || !stamps_change_level( run ) )
				return false;

			// read back: both files signed and following the format, each with
			// its own record and snapshot, the mod's data under its name.
			stamp::report_t    first_report, second_report;
			const std::string& first  = run.m_first;
			const std::string& second = run.m_second;

			const bool read = stamp::read_file( first, first_report ) && stamp::read_file( second, second_report ) &&
			                  stamp::valid( first_report ) && stamp::valid( second_report );
			blake3_digest_t exe_hash{ };
			file_blake3( os::executable_path( ), exe_hash );

			const bool files = stamps_first_file( first_report, exe_hash ) &&
			                   stamps_second_file( second_report, exe_hash );

			// removing lets go of the recorder's files.
			run.m_client.stop( );
			const bool removed = !run.m_recorder.m_files.m_ready;

			if( !( read && files && removed ) )
				std::printf( "  read=%d files=%d removed=%d\n", read, files, removed );

			return read && files && removed;
		}

		// what the demo says of a finished run of 100 splits, 10 ticks each and 5 more to the finish.
		std::string long_run_result( const std::string& split_name ) {
			namespace stamp = demos::stamp;
			stamp_rig_t       rig;
			Events&           events = rig.m_events;
			FakeRecorder&     sink   = rig.m_recorder;
			const std::string file   = rig.m_folder.file( "demo.dem" );

			if( !rig.start( ) )
				return { };

			// the whole run in one recording.
			sink.m_tick = 2;
			sink.open( );
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 100 } );

			for( std::int32_t split = 0; split < 100; ++split )
				events.dispatch( timer_split_event_t{ timer_kind_t::fullgame, split_name.c_str( ), split,
				                                      10 * ( split + 1 ), 10, false } );

			events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 1005, default_interval_per_tick, 1005.0 / 60.0 } );
			sink.close( file, false );
			rig.flush( );

			// its result, read back.
			stamp::report_t report;
			stamp::read_file( file, report );
			const stamp::entry_t* result = stamp::find( report, stamp::message_speedrun );

			return result ? result->m_value : "";
		}

		// the same with this name on every split.
		std::string every_split( const std::string& split_name ) {
			std::string expected;

			for( int split = 0; split < 100; ++split )
				expected += split_name + " 10, ";

			return expected + "finish 5; total 1005 ticks";
		}

		// a run's result lists every split, over several messages when their names don't fit one.
		bool test_long_run_stamps( ) {
			for( const std::string& name : { std::string{ "Map" }, std::string( 40, 'x' ) } ) {
				const std::string listed = long_run_result( name );

				if( listed != every_split( name ) ) {
					std::printf( "  %s\n", listed.c_str( ) );
					return false;
				}
			}

			return true;
		}

		// the console command prints what a demo would record.
		bool settings_printed( Client& client, const std::string& first_hash ) {
			std::string printed;
			demos::print_settings( client, &append_line, &printed );

			const bool listed = printed.find( "crosshair_style = picture:cross\n" ) != std::string::npos &&
			                    printed.find( "crosshair_size = 6\n" ) != std::string::npos &&
			                    printed.find( "picture crosshair_style = cross.png " + first_hash ) != std::string::npos &&
			                    printed.find( crosshair::settings_version_setting ) == std::string::npos;

			if( !listed )
				std::printf( "  listed=%d\n%s", listed, printed.c_str( ) );

			return listed;
		}

		// does the file hold every setting at its start, and each change at its tick?
		bool settings_recorded( const std::string& path, const std::string& first_hash,
		                        const std::string& second_hash ) {
			namespace stamp = demos::stamp;

			// read the file and sort its entries into starts and changes.
			stamp::report_t report;
			const bool      read = stamp::read_file( path, report ) && stamp::valid( report );
			std::size_t     start{ }, changes{ };
			bool            size_change{ }, picture_start{ }, picture_change{ };

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type != stamp::message_setting && entry.m_type != stamp::message_picture )
					continue;

				start += entry.m_change ? 0 : 1;
				changes += entry.m_change ? 1 : 0;
				size_change    = size_change || ( entry.m_change && entry.m_tick == 20 &&
                                               entry.m_name == "crosshair_size" && entry.m_value == "9.5" );
				picture_start  = picture_start || ( !entry.m_change && entry.m_type == stamp::message_picture &&
                                                   entry.m_value == "cross.png " + first_hash );
				picture_change = picture_change ||
				                 ( entry.m_change && entry.m_tick == 25 && entry.m_type == stamp::message_picture &&
				                   entry.m_value == "other.PNG " + second_hash );
			}

			// the 11 options and the one picture, then the two options that changed and the new picture.
			const bool recorded = read && start == 12 && changes == 3 && size_change && picture_start && picture_change;

			if( !recorded )
				std::printf( "  recorded=%d (%d, %u %u %d %d %d)\n", recorded, read, static_cast< unsigned >( start ),
				             static_cast< unsigned >( changes ), size_change, picture_start, picture_change );

			return recorded;
		}

		// editing a recorded value ("9.5" to "8.5") fails the signature.
		bool edit_refused( const std::string& path ) {
			namespace stamp = demos::stamp;

			std::string       bytes = read_text( path );
			const std::size_t at    = bytes.find( std::string( "crosshair_size\0"
			                                                      "9",
			                                                   16 ) );
			stamp::report_t   edited;
			bool              refused{ };

			if( at != std::string::npos ) {
				bytes[ at + 15 ] = '8';
				write_file( path, bytes );
				refused = stamp::read_file( path, edited ) && edited.m_signed == stamp::signed_t::invalid;
			}

			if( !refused )
				std::printf( "  refused=%d\n", refused );

			return refused;
		}

		// the client settings outside the console go into every demo file, at the start and on change, a
		// picture with its file's BLAKE3; the console command prints the same; editing one breaks the signature.
		bool test_setting_stamps( ) {
			crosshair_stamps_t rig;
			FakeRecorder&      sink           = rig.m_recorder;
			Config&            config         = rig.m_client.config( );
			const std::string  first_picture  = rig.m_folder.file( "crosshairs/cross.png" );
			const std::string  second_picture = rig.m_folder.file( "crosshairs/other.PNG" );
			put_file( first_picture, solid_png( 2, 2, 0xFFFFFFFFu ) );
			put_file( second_picture, solid_png( 2, 2, 0xFF00FF00u ) );

			const bool installed = rig.start( );
			config.set_text( config.find( crosshair::style_setting ), "picture:cross" );

			// before any demo, the command prints what one would record.
			blake3_digest_t first_hash{ }, second_hash{ };
			file_blake3( first_picture, first_hash );
			file_blake3( second_picture, second_hash );
			const bool listed = settings_printed( rig.m_client.client( ), blake3_hex( first_hash ) );

			// a file starts: every setting; changes at their ticks, the
			// unrecorded one nothing.
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick          = 20;
			const bool sized     = config.set_decimal( config.find( crosshair::size_setting ), 9.5f );
			const bool versioned = config.set_integer( config.find( crosshair::settings_version_setting ), 9 );
			sink.m_tick          = 25;
			config.set_text( config.find( crosshair::style_setting ), "picture:other" );
			const std::string path = rig.m_folder.file( "demo.dem" );
			sink.m_tick            = 30;
			sink.close( path, false );
			rig.flush( );

			const bool recorded = settings_recorded( path, blake3_hex( first_hash ), blake3_hex( second_hash ) );
			const bool refused  = edit_refused( path );

			return installed && listed && sized && versioned && recorded && refused;
		}

		// the client's own name for the save of the start that is chosen.
		std::string save_name( const TestClient& client ) {
			return Client::run_saves_folder( ) + "/" + client.get< fullgame::Timer >( ).start_choice( ).m_save + ".sav";
		}

		// the game loads a level from this file, as that save. loaded: it got there.
		void load_save( const TestClient& client, const std::string& file, bool loaded = true ) {
			LoadedSave& save = SaveRedirect::loaded_save( );
			opened_as( save, file, save_name( client ) );
			save.level_loaded( loaded );
		}

		// how many entries of the file say the expected save at this tick; -1 when it doesn't verify.
		int saves_at( const std::string& path, const std::string& expected, std::int32_t tick ) {
			namespace stamp = demos::stamp;
			stamp::report_t report;

			if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
				return -1;

			int found{ };

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_run_save && entry.m_value == expected && entry.m_tick == tick )
					++found;
			}

			return found;
		}

		// what a demo says of the save with this hash that the chosen start has.
		std::string save_text( const TestClient& client, const std::string& hash ) {
			const fullgame::start_choice_t& start = client.get< fullgame::Timer >( ).start_choice( );

			return std::string{ start.m_id } + ", " + std::to_string( start.m_ticks ) + " ticks, " + start.m_save + ".sav " +
			       hash;
		}

		// a run's demo names its save with this hash, as the reader prints it.
		bool demo_has_save( stamp_rig_t& rig, const std::string& path, const std::string& hash ) {
			FakeRecorder& sink = rig.m_recorder;

			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 10;
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 10 } );
			sink.m_tick = 30;
			sink.close( path, false );
			rig.flush( );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 500 } );

			return saves_at( path, save_text( rig.m_client, hash ), 10 ) == 1;
		}

		// a load that was given up isn't the save of the new game after it, whose start looks the same. one that worked is.
		bool test_run_save_given_up( ) {
			bool passed = true;

			for( const char* start : { "vault", "container_ride" } ) {
				stamp_rig_t       rig;
				const std::string file = rig.m_folder.file( "run.sav" );

				if( !rig.start( ) || !rig.m_client.get< fullgame::Timer >( ).set_start_choice( start ) )
					return false;

				write_file( file, "save A" );
				load_save( rig.m_client, file, false );
				const bool none = demo_has_save( rig, rig.m_folder.file( "new.dem" ), "unreadable" );

				write_file( file, "save B" );
				load_save( rig.m_client, file );
				blake3_digest_t second{ };
				file_blake3( file, second );
				const bool loaded = demo_has_save( rig, rig.m_folder.file( "loaded.dem" ), blake3_hex( second ) );

				if( !none || !loaded )
					std::printf( "  %s: none=%d loaded=%d\n", start, none, loaded );

				passed = passed && none && loaded;
			}

			return passed;
		}

		// a fullgame run from a save records the start, its ticks and the save's BLAKE3 in each file;
		// challenge mode and ended runs don't.
		bool test_run_save_stamps( ) {
			stamp_rig_t   rig;
			Events&       events = rig.m_events;
			FakeRecorder& sink   = rig.m_recorder;

			// the save the level was loaded from.
			const bool        installed = rig.start( ) && rig.m_client.get< fullgame::Timer >( ).set_start_choice( "vault" );
			const std::string file      = rig.m_folder.file( "run.sav" );
			write_file( file, "the run's save" );
			load_save( rig.m_client, file );
			blake3_digest_t save_hash{ };
			file_blake3( file, save_hash );

			// a challenge mode run in the first file, then a fullgame run.
			sink.m_tick = 2;
			sink.open( );
			events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 5 } );
			events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 3 } );
			sink.m_tick = 10;
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 10 } );

			// another load's hash changes nothing for the run that goes.
			write_file( file, "another save" );
			load_save( rig.m_client, file );

			// the run goes on into a second file and is reset there; a third follows.
			const std::string first  = rig.m_folder.file( "01.dem" );
			const std::string second = rig.m_folder.file( "02.dem" );
			const std::string third  = rig.m_folder.file( "03.dem" );
			sink.m_tick              = 30;
			sink.close( first, true );
			sink.m_tick = 2;
			sink.open( );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 5 } );
			sink.m_tick = 20;
			events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 500 } );
			sink.close( second, true );
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 20;
			sink.close( third, false );
			rig.flush( );

			// the first two files name the save, the third doesn't.
			const std::string expected = save_text( rig.m_client, blake3_hex( save_hash ) );
			const int         in_first = saves_at( first, expected, 10 ), in_second = saves_at( second, expected, 2 );
			const int         in_third = saves_at( third, expected, 2 );
			const bool        passed   = installed && in_first == 1 && in_second == 1 && in_third == 0;

			if( !passed )
				std::printf( "  installed=%d first=%d second=%d third=%d\n", installed, in_first, in_second, in_third );

			return passed;
		}

		// a level change that holds this many variable changes while no file takes data.
		void change_level( Events& events, FakeRecorder& sink, const char* map, int changes, const std::string& closing ) {
			sink.m_tick = 40;
			sink.close( closing, true );
			sink.m_takes = false;

			for( int index = 0; index < changes; ++index )
				sink.set_variable( "sv_cheats", std::to_string( index ).c_str( ) );
			events.dispatch( map_loaded_event_t{ map } );
			sink.m_tick  = 2;
			sink.m_takes = true;
			sink.open( );
		}

		// the file's dropped-messages entry as "tick value"; "none" without one.
		std::string dropped_entry( const std::string& path ) {
			namespace stamp = demos::stamp;
			stamp::report_t report;

			if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
				return std::string{ "unreadable" };

			const stamp::entry_t* entry = stamp::find( report, stamp::message_dropped );
			return entry ? std::to_string( entry->m_tick ) + " " + entry->m_value : std::string{ "none" };
		}

		// a level change keeps 256 waiting messages of a kind and counts the rest; a change with room drops nothing.
		bool test_dropped_stamps( ) {
			stamp_rig_t       rig;
			Events&           events    = rig.m_events;
			FakeRecorder&     sink      = rig.m_recorder;
			const TempFolder& folder    = rig.m_folder;
			const bool        installed = rig.start( );

			// three levels: too many changes before the second, few before the third.
			const std::string first = folder.file( "01.dem" ), second = folder.file( "02.dem" ),
			                  third = folder.file( "03.dem" );

			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			sink.m_tick = 2;
			sink.open( );
			change_level( events, sink, "sp_a1_intro2", 264, first );
			change_level( events, sink, "sp_a1_intro3", 256, second );
			sink.m_tick = 20;
			sink.close( third, false );
			rig.flush( );

			// only the second file says messages were dropped.
			const std::string in_first = dropped_entry( first ), in_second = dropped_entry( second ),
			                  in_third = dropped_entry( third );

			const std::string moment = "2023-11-14 22:13:20.000 UTC, tick 0 of sp_a1_intro1";
			const bool        passed = installed && in_first == "none" &&
			                    in_second == "2 8 change messages, sp_a1_intro1 to sp_a1_intro1 (no room, " + moment +
			                                     " to " + moment + ")" &&
			                    in_third == "none";
			if( !passed )
				std::printf( "  installed=%d first=%s second=%s third=%s\n", installed, in_first.c_str( ),
				             in_second.c_str( ), in_third.c_str( ) );

			return passed;
		}

		// a mounted modpack whose manifest's hash is all one byte.
		demos::stamp::modpack_t test_modpack( const std::string& name, std::uint8_t fill ) {
			demos::stamp::modpack_t made{ name, {} };
			made.m_manifest.fill( fill );

			return made;
		}

		// the engine has these packs mounted from now on, the first one on top.
		void mount( stamp_rig_t& rig, const std::vector< demos::stamp::modpack_t >& packs ) {
			std::vector< modpacks::mount_t > mounted;

			for( const demos::stamp::modpack_t& pack : packs ) {
				modpacks::mount_t& mount = mounted.emplace_back( );
				mount.m_pack             = pack.m_name;
				mount.m_manifest_hash    = blake3_hex( pack.m_manifest );
			}

			rig.m_client.get< modpacks::Modpacks >( ).*g_mounted = mounted;
		}

		// the name of one of the 30 packs with the longest names.
		std::string long_pack_name( int index ) {
			return std::string( 46, 'm' ) + std::to_string( 10 + index );
		}

		// records a file over which the mounted packs change three times.
		void record_modpacks( stamp_rig_t& rig, const std::string& path ) {
			demos::DemoStamps& stamps = rig.m_stamps;
			FakeRecorder&      sink   = rig.m_recorder;

			// before a recording, a change writes nothing.
			stamps.modpacks_changed( );
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 10;
			stamps.modpacks_changed( );  // nothing changed
			sink.m_tick = 20;
			mount( rig, { test_modpack( "second", 0x22 ), test_modpack( "first", 0x11 ) } );
			stamps.modpacks_changed( );

			// more than one message holds: 30 of the longest names.
			sink.m_tick = 25;
			std::vector< demos::stamp::modpack_t > many;

			for( int index = 0; index < 30; ++index )
				many.push_back( test_modpack( long_pack_name( index ), static_cast< std::uint8_t >( index ) ) );

			mount( rig, many );
			stamps.modpacks_changed( );

			// then none, and the file closes.
			sink.m_tick = 28;
			mount( rig, { } );
			stamps.modpacks_changed( );
			sink.m_tick = 30;
			sink.close( path, false );
		}

		// does the report list the start and each of the three changes whole?
		bool modpack_lists_read( const demos::stamp::report_t& report, bool read ) {
			namespace stamp = demos::stamp;

			std::vector< const stamp::entry_t* > lists;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_modpacks )
					lists.push_back( &entry );
			}

			const std::string first_hash  = blake3_hex( test_modpack( "", 0x11 ).m_manifest );
			const std::string second_hash = blake3_hex( test_modpack( "", 0x22 ).m_manifest );
			std::string       long_list;

			for( int index = 0; index < 30; ++index )
				long_list += ( index ? "; " : "" ) + long_pack_name( index ) + " " +
				             blake3_hex( test_modpack( "", static_cast< std::uint8_t >( index ) ).m_manifest );

			const bool recorded = read && lists.size( ) == 4 && !lists[ 0 ]->m_change &&
			                      lists[ 0 ]->m_value == "first " + first_hash && lists[ 1 ]->m_tick == 20 &&
			                      lists[ 1 ]->m_change &&
			                      lists[ 1 ]->m_value == "second " + second_hash + "; first " + first_hash &&
			                      lists[ 2 ]->m_tick == 25 && lists[ 2 ]->m_value == long_list &&
			                      lists[ 3 ]->m_tick == 28 && lists[ 3 ]->m_value == "none";

			if( !recorded )
				std::printf( "  read=%d lists=%u\n", read, static_cast< unsigned >( lists.size( ) ) );

			return recorded;
		}

		// the mounted modpacks and their manifests' hashes go into every demo at the start and on change;
		// a long list reads back whole, none reads "none".
		bool test_modpack_stamps( ) {
			namespace stamp = demos::stamp;
			stamp_rig_t rig;
			mount( rig, { test_modpack( "first", 0x11 ) } );
			const bool installed = rig.start( );

			// record the changes.
			const std::string path = rig.m_folder.file( "demo.dem" );
			record_modpacks( rig, path );
			rig.flush( );

			// read the lists back.
			stamp::report_t report;
			const bool      read     = stamp::read_file( path, report ) && stamp::valid( report );
			const bool      recorded = modpack_lists_read( report, read );

			// the report prints a line per modpack.
			const std::string first_hash = blake3_hex( test_modpack( "", 0x11 ).m_manifest );
			std::string       printed;
			demos::print_report( report, &append_line, &printed );
			const bool lines = printed.find( "start, tick 2: modpack first " + first_hash + "\n" ) !=
			                       std::string::npos &&
			                   printed.find( "change at tick 20: modpack second " ) != std::string::npos &&
			                   printed.find( "change at tick 28: modpacks none\n" ) != std::string::npos;

			// none mounted at the start reads "none".
			const std::vector< stamp::MessageWriter > empty = stamp::modpacks( { } );
			const bool                                none  = empty.size( ) == 1 && empty[ 0 ].ok( );

			const bool passed = installed && recorded && lines && none;

			if( !passed )
				std::printf( "  installed=%d lines=%d none=%d\n%s", installed, lines, none, printed.c_str( ) );

			return passed;
		}

		// a loaded content mod whose files have this hash; empty when they couldn't be read.
		given_mod_t content_mod( const char* id, const std::string& hash, bool approved ) {
			given_mod_t mod;
			mod.m_status.m_id           = id;
			mod.m_status.m_loaded       = true;
			mod.m_status.m_content_hash = hash;
			mod.m_status.m_approved     = approved;

			return mod;
		}

		// an approved mod whose HUD element is there, and one that couldn't be read.
		void give_content( stamp_rig_t& rig, const std::string& hash, float across ) {
			given_mod_t theme               = content_mod( "theme", hash, true );
			theme.m_manifest.m_id           = "theme";
			theme.m_manifest.m_hud_elements = { { "timer", "timer.rml", "Timer", across, 0.03f } };
			theme.m_element                 = "theme_timer";

			give_mods( rig.m_client.get< mods::ModLoader >( ), { theme, content_mod( "broken", "", false ) } );
		}

		// the values of the report's entries of one type, a line each, after the tick a change was at.
		std::string values_of( const demos::stamp::report_t& report, demos::stamp::message_t type ) {
			std::string values;

			for( const demos::stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type != type )
					continue;

				values += entry.m_change ? std::to_string( entry.m_tick ) + ": " : "";
				values += entry.m_value + "\n";
			}

			return values;
		}

		// the content mods, with their hashes, and their HUD elements go into every demo at the start, and the elements
		// again when they change; "none" is said, and a demo without the message says it isn't recorded.
		bool test_content_stamps( ) {
			namespace stamp = demos::stamp;
			blake3_digest_t hash{ };
			hash.fill( 0x5a );

			stamp_rig_t        rig;
			demos::DemoStamps& stamps = rig.m_stamps;
			FakeRecorder&      sink   = rig.m_recorder;
			hud::Hud&          hud_on = rig.m_client.get< hud::Hud >( );
			give_content( rig, blake3_hex( hash ), 0.42f );
			const bool installed = rig.start( );
			hud_on.*g_feature_on = true;

			// the element moves, the same is told again, and the HUD goes off.
			stamps.content_hud_changed( );  // not recording: nothing
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 10;
			give_content( rig, blake3_hex( hash ), 0.9f );
			stamps.content_hud_changed( );
			stamps.content_hud_changed( );
			sink.m_tick          = 20;
			hud_on.*g_feature_on = false;
			stamps.content_hud_changed( );
			const std::string path = rig.m_folder.file( "demo.dem" );
			sink.m_tick            = 30;
			sink.close( path, false );
			rig.flush( );

			// read them back.
			stamp::report_t   report;
			const bool        read = stamp::read_file( path, report ) && stamp::valid( report );
			const std::string mods = values_of( report, stamp::message_content_mods );
			const std::string hud  = values_of( report, stamp::message_content_hud );

			const bool same = mods == "theme approved " + blake3_hex( hash ) + "; broken not approved unreadable\n" &&
			                  hud == "theme_timer top_left at 0.4200 0.0300\n"
			                         "10: theme_timer top_left at 0.9000 0.0300\n20: none\n";

			// the report has a line for each, and says when a demo has none of it.
			std::string printed, old;
			demos::print_report( report, &append_line, &printed );
			report.m_entries.erase( std::remove_if( report.m_entries.begin( ), report.m_entries.end( ),
			                                        []( const stamp::entry_t& entry ) {
				                                        return entry.m_type == stamp::message_content_mods;
			                                        } ),
			                        report.m_entries.end( ) );
			demos::print_report( report, &append_line, &old );
			const bool lines = printed.find( "start, tick 2: content mod broken not approved unreadable\n" ) !=
			                       std::string::npos &&
			                   printed.find( "change at tick 20: content HUD none\n" ) != std::string::npos &&
			                   printed.find( "content mods: not recorded" ) == std::string::npos &&
			                   old.find( "content mods: not recorded\n" ) != std::string::npos;

			if( !( installed && read && same && lines ) )
				std::printf( "  installed=%d read=%d lines=%d\n%s%s%s", installed, read, lines, mods.c_str( ),
				             hud.c_str( ), printed.c_str( ) );

			return installed && read && same && lines;
		}

		// a key's press or release and the Action commands it ran; a
		// verifier sees each one that ran more than one flagged.
		bool test_input_stamps( ) {
			namespace stamp = demos::stamp;
			stamp_rig_t        rig;
			FakeRecorder&      sink      = rig.m_recorder;
			demos::DemoStamps& stamps    = rig.m_stamps;
			const bool         installed = rig.start( );

			// two keys pressed on one tick and released on another.
			stamps.input( true, "SPACE", "+jump; +use" );  // not recording: nothing
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 10;
			stamps.input( true, "SPACE", "+jump; +use" );
			stamps.input( true, "w", "+forward" );  // another key on the same tick
			sink.m_tick = 12;
			stamps.input( false, "SPACE", "-jump; +use; -use" );
			stamps.input( false, "w", "-forward" );
			const std::string path = rig.m_folder.file( "demo.dem" );
			sink.m_tick            = 20;
			sink.close( path, false );
			rig.flush( );

			// each press and release reads back, with its commands.
			stamp::report_t                      report;
			const bool                           read = stamp::read_file( path, report ) && stamp::valid( report );
			std::vector< const stamp::entry_t* > keys;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_input )
					keys.push_back( &entry );
			}

			const bool recorded = read && keys.size( ) == 4 && keys[ 0 ]->m_tick == 10 &&
			                      keys[ 0 ]->m_name == "press SPACE" && keys[ 0 ]->m_value == "+jump; +use" &&
			                      keys[ 1 ]->m_tick == 10 && keys[ 1 ]->m_name == "press w" &&
			                      keys[ 2 ]->m_name == "release SPACE" && keys[ 3 ]->m_value == "-forward";

			// more than one Action command is flagged, and the report prints both.
			const std::vector< std::string > flags   = stamp::input_flags( report );
			const bool                       flagged = flags.size( ) == 2 &&
			                     flags[ 0 ] == "tick 10: press SPACE ran 2 Action commands: +jump; +use" &&
			                     flags[ 1 ] == "tick 12: release SPACE ran 3 Action commands: -jump; +use; -use";
			std::string printed;
			demos::print_report( report, &append_line, &printed );
			const bool lines = printed.find( "tick 10: press w ran +forward\n" ) != std::string::npos &&
			                   printed.find( "flag: tick 10: press SPACE ran 2 Action commands" ) != std::string::npos;

			// the rules' Action commands, without case; Remote View and zoom aren't.
			const bool actions = run_mode::action_command( "+jump" ) && run_mode::action_command( "-USE 65" ) &&
			                     run_mode::action_command( "load quick" ) &&
			                     run_mode::action_command( "-mouse_menu" ) &&
			                     !run_mode::action_command( "+mouse_menu" ) &&
			                     !run_mode::action_command( "+remote_view" ) &&
			                     !run_mode::action_command( "-remote_view" ) && !run_mode::action_command( "+zoom" ) &&
			                     !run_mode::action_command( "+jumpy" ) && !run_mode::action_command( "" );

			if( !( installed && recorded && flagged && lines && actions ) )
				std::printf( "  installed=%d read=%d keys=%u flags=%u lines=%d actions=%d\n%s", installed, read,
				             static_cast< unsigned >( keys.size( ) ), static_cast< unsigned >( flags.size( ) ), lines,
				             actions, printed.c_str( ) );

			return installed && recorded && flagged && lines && actions;
		}

		// the values by place holding at a file's start, then each the
		// client starts or stops by itself, with what made it.
		bool test_place_stamps( ) {
			namespace stamp = demos::stamp;
			stamp_rig_t                rig;
			FakeRecorder&              sink   = rig.m_recorder;
			demos::DemoStamps&         stamps = rig.m_stamps;
			settings::FeatureSettings& rows   = rig.m_client.get< settings::FeatureSettings >( );

			// one value already holds by place.
			const bool         installed = rig.m_client.start< settings::FeatureSettings >( ) && rig.start( );
			const setting_id_t ghost     = rig.m_client.config( ).find( "feature_pb_ghost" );
			const bool         placed    = rows.set_places( ghost, { { { settings::only_in::coop, {} }, 1.0 } } );
			rows.set_context( settings::only_in::coop, "mp_coop_doors" );

			// one change before the recording, one during it.
			stamps.place_changed( { "fps_max", "300", "cm", "map x loaded" } );
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 40;
			stamps.place_changed( { "feature_partner_view_fps", "500", "", "level ended" } );
			const std::string path = rig.m_folder.file( "demo.dem" );
			sink.m_tick            = 50;
			sink.close( path, false );
			rig.flush( );

			// the one from before, the start's value and the change read back.
			stamp::report_t                      report;
			const bool                           read = stamp::read_file( path, report ) && stamp::valid( report );
			std::vector< const stamp::entry_t* > places;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_place )
					places.push_back( &entry );
			}

			const bool recorded = read && places.size( ) == 3 && places[ 0 ]->m_before &&
			                      places[ 0 ]->m_value == "300 (cm holds; map x loaded)" && !places[ 1 ]->m_change &&
			                      places[ 1 ]->m_name == "feature_pb_ghost" &&
			                      places[ 1 ]->m_value == "1 (coop holds; holding at the start)" &&
			                      places[ 2 ]->m_tick == 40 && places[ 2 ]->m_change &&
			                      places[ 2 ]->m_value == "500 (own value; level ended)";

			// and the report prints a line for each.
			std::string printed;
			demos::print_report( report, &append_line, &printed );
			const bool lines =
			    printed.find( "start, tick 2: by place: feature_pb_ghost = 1 (coop holds; holding at the start)\n" ) !=
			        std::string::npos &&
			    printed.find( "change at tick 40: automatic by place: feature_partner_view_fps = 500 (own value; level "
			                  "ended)\n" ) != std::string::npos;

			if( !( installed && placed && recorded && lines ) )
				std::printf( "  installed=%d read=%d places=%u lines=%d\n%s", installed, read,
				             static_cast< unsigned >( places.size( ) ), lines, printed.c_str( ) );

			return installed && placed && recorded && lines;
		}

		// the custom actions in the start of a demo whose player has these.
		std::vector< std::string > ready_in_a_demo( const std::vector< custom_actions::action_t >& actions ) {
			namespace stamp = demos::stamp;
			stamp_rig_t   rig;
			FakeRecorder& sink = rig.m_recorder;
			rig.start( );
			rig.m_client.get< custom_actions::CustomActions >( ).*g_ready =
			    custom_actions::ready_actions( actions, { settings::only_in::single_player, "" } );

			// a recording in which the player presses nothing.
			sink.open( );
			const std::string path = rig.m_folder.file( "demo.dem" );
			sink.close( path, false );
			rig.flush( );

			stamp::report_t            report;
			std::vector< std::string > found;

			if( !stamp::read_file( path, report ) )
				return { "unread" };

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_custom_action )
					found.push_back( entry.m_name + " " + entry.m_value );
			}

			return found;
		}

		// a demo's start has every custom action that could run, before the player pressed anything, and none for a player
		// without one. as many as there can be are all there.
		bool test_ready_action_stamps( ) {
			custom_actions::action_t duck;
			duck.m_id    = 1;
			duck.m_name  = "PLACEHOLDER";
			duck.m_steps = { { custom_actions::step_kind_t::game_action, "+duck", "" } };

			const std::vector< std::string > one = ready_in_a_demo( { duck } );

			std::vector< custom_actions::action_t > most( custom_actions::CustomActions::max_actions, duck );
			for( std::size_t index = 0; index < most.size( ); ++index )
				most[ index ].m_id = static_cast< std::uint32_t >( index + 1 );

			const std::size_t none = ready_in_a_demo( { } ).size( );
			const std::size_t all  = ready_in_a_demo( most ).size( );

			const bool passed = none == 0 && all == most.size( ) && one.size( ) == 1 &&
			                    one[ 0 ] == "custom action 1 can run; press, anywhere: +duck";

			if( !passed )
				std::printf( "\n  none=%zu all=%zu one=%s\n", none, all, one.empty( ) ? "" : one[ 0 ].c_str( ) );

			return passed;
		}

		constexpr test_t tests[]{
		    { "demos stamps", test_stamps },
		    { "demos long run stamps", test_long_run_stamps },
		    { "demos run save stamps", test_run_save_stamps },
		    { "demos run save given up", test_run_save_given_up },
		    { "demos dropped stamps", test_dropped_stamps },
		    { "demos setting stamps", test_setting_stamps },
		    { "demos modpack stamps", test_modpack_stamps },
		    { "demos content stamps", test_content_stamps },
		    { "demos input stamps", test_input_stamps },
		    { "demos place stamps", test_place_stamps },
		    { "demos ready action stamps", test_ready_action_stamps },
		};
	}

	// demo stamp tests go here, in this file only.
	const add_tests_t add{ tests };
}
