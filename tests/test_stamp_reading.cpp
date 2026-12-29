#include "boards/board_runs.h"
#include "config.h"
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
#include "run/rules.h"
#include "settings/settings_model.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		demos::stamp::plugin_entry_t test_entry( demos::stamp::kind_t kind, const char* name, const std::string& file,
		                                         std::uint8_t fill ) {
			demos::stamp::plugin_entry_t entry{ kind, name, file, {} };
			entry.m_hash.fill( fill );

			return entry;
		}

		// what the test demo's record lists: the client, a native mod named
		// Ghost and one of the game's binaries.
		std::vector< demos::stamp::plugin_entry_t > test_record( ) {
			namespace stamp = demos::stamp;
			return { test_entry( stamp::kind_registered, stamp::client_name, "p2sr_core.dll", 0x11 ),
			         test_entry( stamp::kind_registered, "Ghost", "ghost.dll", 0x22 ),
			         test_entry( stamp::kind_first_party, "", "bin/engine.dll", 0x33 ) };
		}

		// a demo with the client's data up to its stop: the record and the
		// snapshot at tick 5, changes at 40 and 50, the radial menu's own
		// cursor at 45 and a native mod's message at 50.
		std::vector< std::uint8_t > plugin_demo( ) {
			namespace stamp                    = demos::stamp;
			std::vector< std::uint8_t > bytes  = demo_bytes( "sp_a1_intro3", 60 );
			const stamp::segment_t      segs[] = { { "Door", 30 }, { "finish", 20 } };
			add_packet( bytes, sdk::dem_packet, 1, { }, 4 );

			// the engine's own table of callback names, on callback -1.
			const char callbacks[] = "\x01\0\0\0RadialMenuMouseCallback";
			add_frame( bytes, sdk::dem_customdata, 0 );
			add_int( bytes, -1 );
			add_int( bytes, static_cast< std::int32_t >( sizeof( callbacks ) ) );
			bytes.insert( bytes.end( ), callbacks, callbacks + sizeof( callbacks ) );

			for( const stamp::MessageWriter& message : stamp::record( test_record( ) ) )
				add_message( bytes, 5, message );

			add_message( bytes, 5, stamp::timestamp( 1700000000 ) );
			add_message( bytes, 5, stamp::client( 0xc0ffee00u, "release", "test" ) );
			add_message( bytes, 5, stamp::text_message( stamp::message_mode, "run" ) );
			add_message( bytes, 5, stamp::variable( "sv_cheats", "0" ) );
			add_message( bytes, 5, stamp::file_checksum( 0x1234abcdu, "portal2/scripts/vscripts/a.nut" ) );
			add_message( bytes, 40, stamp::variable( "sv_cheats", "1" ) );
			add_message( bytes, 40, stamp::pause( 30, 0 ) );
			add_custom( bytes, 45, nullptr, 0 );
			add_message( bytes, 50,
			             stamp::text_message( stamp::message_timer, "finish 2023-11-14 22:13:20.000 UTC cm 50" ) );
			add_message( bytes, 50, stamp::speedrun( true, segs, 2 ).front( ) );
			stamp::MessageWriter ghost = stamp::plugin_data( "Ghost", 3 );
			ghost.bytes( "\x01\x02\x03", 3 );
			add_message( bytes, 50, ghost );
			add_frame( bytes, sdk::dem_stop, 60 );

			return bytes;
		}

		std::vector< std::uint8_t > sealed( std::vector< std::uint8_t >                        bytes,
		                                    const std::vector< demos::stamp::plugin_entry_t >& summary,
		                                    const demos::signature::signing_key_t&             key ) {
			const std::vector< std::uint8_t > tail = demos::stamp::seal( bytes.data( ), bytes.size( ), summary, key,
			                                                             0xc0ffee00u );
			bytes.insert( bytes.end( ), tail.begin( ), tail.end( ) );

			return bytes;
		}

		// a release key of the test's own, which test_keys( ) trusts.
		demos::signature::signing_key_t test_release_key( ) {
			demos::signature::signing_key_t key{ { }, demos::signature::key_kind_t::release };
			for( std::size_t index = 0; index < key.m_seed.size( ); ++index )
				key.m_seed[ index ] = static_cast< std::uint8_t >( index * 7 + 1 );

			return key;
		}

		demos::signature::trusted_keys_t test_keys( ) {
			namespace signature = demos::signature;
			return { signature::public_key( test_release_key( ).m_seed ), true,
			         signature::public_key( signature::development_seed( ) ) };
		}

		// is the message exactly these bytes?
		bool message_is( const demos::stamp::MessageWriter& message, const std::uint8_t* bytes, std::size_t size ) {
			return message.size( ) == size && std::memcmp( message.data( ), bytes, size ) == 0;
		}

		// do messages have the envelope and SAR's layouts, and refuse what doesn't fit?
		bool stamp_layouts( ) {
			namespace stamp = demos::stamp;

			// the envelope (0x15, the name, the format version), then the
			// client's type and SAR's layouts: little-endian fields and
			// terminated text.
			const auto         variable = stamp::variable( "a", "1" );
			const std::uint8_t variable_bytes[]{ 0x15, 4, 'P', '2', 'S', 'R', 1, 0x02, 'a', 0, '1', 0 };
			const auto         time = stamp::timestamp( 1700000000 );  // 2023-11-14 22:13:20
			const std::uint8_t time_bytes[]{ 0x15, 4, 'P', '2', 'S', 'R', 1, 0x0b, 0xe7, 0x07, 10, 14, 22, 13, 20 };
			const auto         sum = stamp::file_checksum( 0x01020304u, "x" );
			const std::uint8_t sum_bytes[]{ 0x15, 4, 'P', '2', 'S', 'R', 1, 0x0c, 4, 3, 2, 1, 'x', 0 };
			const auto         mod = stamp::plugin_data( "Ghost", 7 );
			const std::uint8_t mod_bytes[]{ 0x15, 5, 'G', 'h', 'o', 's', 't', 7 };

			const bool layouts = message_is( variable, variable_bytes, sizeof( variable_bytes ) ) &&
			                     message_is( time, time_bytes, sizeof( time_bytes ) ) &&
			                     message_is( sum, sum_bytes, sizeof( sum_bytes ) ) &&
			                     message_is( mod, mod_bytes, sizeof( mod_bytes ) );

			// a message that doesn't fit isn't written.
			const std::string long_value( stamp::max_message, 'x' );
			const bool        overflow = !stamp::variable( "a", long_value.c_str( ) ).ok( ) && variable.ok( );

			// names: 1 to 16 printable ASCII bytes.
			const bool names = stamp::valid_name( "P2SR" ) && stamp::valid_name( "0123456789abcdef" ) &&
			                   !stamp::valid_name( "" ) && !stamp::valid_name( "0123456789abcdefg" ) &&
			                   !stamp::valid_name( "a b" ) && !stamp::valid_name( "a\x7f" ) &&
			                   !stamp::valid_name( nullptr );

			if( !( layouts && overflow && names ) )
				std::printf( "  layouts=%d overflow=%d names=%d\n", layouts, overflow, names );

			return layouts && overflow && names;
		}

		// does a long record split into messages that read back as one?
		bool stamp_record_splits( ) {
			namespace stamp = demos::stamp;

			// a record too long for one message goes on in more, each within
			// the limit, the first a record and the rest its continuation.
			std::vector< stamp::plugin_entry_t > many;

			for( int index = 0; index < 60; ++index )
				many.push_back( test_entry( stamp::kind_first_party, "",
				                            "bin/" + std::string( 40, 'm' ) + std::to_string( index ) + ".dll",
				                            static_cast< std::uint8_t >( index ) ) );

			const std::vector< stamp::MessageWriter > split = stamp::record( many );
			bool                                      fits  = split.size( ) > 1;

			for( std::size_t index = 0; index < split.size( ); ++index )
				fits = fits && split[ index ].ok( ) && split[ index ].size( ) <= stamp::max_message &&
				       split[ index ].data( )[ 7 ] == ( index == 0 ? 0x00 : 0x01 );

			std::vector< std::uint8_t > demo = demo_bytes( "sp_a1_intro3", 10 );

			for( const stamp::MessageWriter& message : split )
				add_message( demo, 2, message );

			add_frame( demo, sdk::dem_stop, 10 );
			stamp::report_t report;
			stamp::read( demo.data( ), demo.size( ), report );
			const bool joined = report.m_records.size( ) == 1 && report.m_records[ 0 ].m_entries == many;

			if( !( fits && joined ) )
				std::printf( "  fits=%d (%u) joined=%d\n", fits, static_cast< unsigned >( split.size( ) ), joined );

			return fits && joined;
		}

		// message layouts, names, a record over several messages and the timer's text.
		bool test_stamp_messages( ) {
			namespace stamp = demos::stamp;

			if( !stamp_layouts( ) || !stamp_record_splits( ) )
				return false;

			char text[ 96 ]{ };
			stamp::timer_text( text, sizeof( text ), "split", 1700000000123, "cm 0 30 30 Door" );
			const bool timer = text_is( text, "split 2023-11-14 22:13:20.123 UTC cm 0 30 30 Door" );

			return timer;
		}

		// flips the case of the first letter of text where it is in bytes.
		void flip_text( std::vector< std::uint8_t >& bytes, const char* text ) {
			const auto found = std::search( bytes.begin( ), bytes.end( ), text, text + std::strlen( text ) );

			if( found != bytes.end( ) )
				*found ^= 0x20;
		}

		// does the demo, stamped and then changed, fail the format's checks?
		bool breaks_format( const std::vector< std::uint8_t >& bytes ) {
			demos::stamp::report_t broken;
			demos::stamp::read( bytes.data( ), bytes.size( ), broken, test_keys( ) );

			return !demos::stamp::valid( broken ) && !broken.m_problems.empty( );
		}

		// the plugin demo with one more message before its stop, sealed again.
		std::vector< std::uint8_t > with_message( std::int32_t tick, const std::uint8_t* bytes, std::size_t size,
		                                          std::int32_t callback ) {
			std::vector< std::uint8_t > edited = plugin_demo( );
			edited.resize( edited.size( ) - 6 );  // the stop
			add_custom( edited, tick, bytes, size, callback );
			add_frame( edited, sdk::dem_stop, 60 );

			return sealed( edited, test_record( ), test_release_key( ) );
		}

		// does everything the plugin demo holds read back from its sealed copy?
		bool sealed_entries_read( const demos::stamp::report_t& report, bool read ) {
			namespace stamp    = demos::stamp;
			const auto* cheats = stamp::find( report, stamp::message_variable, "sv_cheats" );

			const bool entries = read && stamp::valid( report ) && report.m_signed == stamp::signed_t::release &&
			                     report.m_client_crc == 0xc0ffee00u && report.m_summary == test_record( ) &&
			                     report.m_records.size( ) == 1 && report.m_records[ 0 ].m_tick == 5 &&
			                     report.m_entries.size( ) == 9 && report.m_legacy == 0 && cheats &&
			                     cheats->m_value == "1" && cheats->m_change && !report.m_entries[ 3 ].m_change &&
			                     report.m_entries[ 0 ].m_value == "2023-11-14 22:13:20 UTC" &&
			                     report.m_entries[ 1 ].m_value == "test (release build), binaries c0ffee00" &&
			                     report.m_entries[ 4 ].m_name == "portal2/scripts/vscripts/a.nut" &&
			                     report.m_entries[ 4 ].m_value == "1234abcd" &&
			                     report.m_entries.back( ).m_value == "Door 30, finish 20; total 50 ticks" &&
			                     report.m_plugin_data.size( ) == 1 && report.m_plugin_data[ 0 ].m_name == "Ghost" &&
			                     report.m_plugin_data[ 0 ].m_version == 3 &&
			                     report.m_plugin_data[ 0 ].m_data.size( ) == 3;
			if( !entries )
				std::printf( "  entries: %u, %u problems %s\n", static_cast< unsigned >( report.m_entries.size( ) ),
				             static_cast< unsigned >( report.m_problems.size( ) ),
				             report.m_problems.empty( ) ? "" : report.m_problems[ 0 ].c_str( ) );

			return entries;
		}

		// is a development signature told apart, and an untrusted release one refused?
		bool development_signatures( const std::vector< std::uint8_t >& release ) {
			namespace stamp                        = demos::stamp;
			namespace signature                    = demos::signature;
			const auto                        keys = test_keys( );
			const std::vector< std::uint8_t > demo = plugin_demo( );

			// a development key's signature is a development build's, under
			// the build's own keys too; a release one the keys don't trust isn't valid.
			const std::vector< std::uint8_t > development =
			    sealed( demo, test_record( ), { signature::development_seed( ), signature::key_kind_t::development } );
			stamp::report_t developed, developed_here, untrusted;
			stamp::read( development.data( ), development.size( ), developed, keys );
			stamp::read( development.data( ), development.size( ), developed_here );
			stamp::read( release.data( ), release.size( ), untrusted, { { }, false, keys.m_development } );
			const bool dev = developed.m_signed == stamp::signed_t::development &&
			                 developed_here.m_signed == stamp::signed_t::development && stamp::valid( developed ) &&
			                 untrusted.m_signed == stamp::signed_t::invalid && !stamp::valid( untrusted );

			if( !dev )
				std::printf( "  dev=%d\n", dev );

			return dev;
		}

		// does one changed byte anywhere fail the signature?
		bool every_byte_signed( const std::vector< std::uint8_t >& release ) {
			namespace stamp = demos::stamp;
			const auto keys = test_keys( );

			// flip one byte at a time, in the header, frames, block and signature.
			std::size_t passed = 0;

			for( std::size_t at = 0; at < release.size( ); ++at ) {
				std::vector< std::uint8_t > edited = release;
				edited[ at ] ^= 0x20;
				stamp::report_t changed;
				stamp::read( edited.data( ), edited.size( ), changed, keys );
				passed += changed.m_signed == stamp::signed_t::release || stamp::valid( changed ) ? 1 : 0;
			}

			if( passed != 0 )
				std::printf( "  passed=%u\n", static_cast< unsigned >( passed ) );

			return passed == 0;
		}

		// is each way of breaking the format reported, and nothing else?
		bool format_breaks_refused( const std::vector< std::uint8_t >& release ) {
			namespace stamp                        = demos::stamp;
			const auto                        keys = test_keys( );
			const std::vector< std::uint8_t > demo = plugin_demo( );

			// what breaks the format: bytes after the signature, a second or no signature, a record the summary
			// leaves out, data no record lists, SAR's older messages, another callback, data at a negative tick.
			std::vector< std::uint8_t > appended = release;
			appended.push_back( 0 );
			const std::vector< stamp::plugin_entry_t > record   = test_record( );
			stamp::MessageWriter                       stranger = stamp::plugin_data( "Stranger", 1 );
			stranger.byte( 9 );
			const auto         ours = stamp::variable( "a", "1" );
			const std::uint8_t legacy[]{ 0x02, 'a', 0, '1', 0 };
			const auto         sar_demo = with_message( 50, legacy, sizeof( legacy ), 0 );
			stamp::report_t    sar;
			stamp::read( sar_demo.data( ), sar_demo.size( ), sar, keys );
			const bool breaks = breaks_format( appended ) &&
			                    breaks_format( sealed( release, record, test_release_key( ) ) ) &&
			                    breaks_format( demo ) &&
			                    breaks_format( sealed( demo, { record[ 0 ], record[ 2 ] }, test_release_key( ) ) ) &&
			                    breaks_format( with_message( 50, stranger.data( ), stranger.size( ), 0 ) ) &&
			                    breaks_format( sar_demo ) && sar.m_legacy == 1 &&
			                    breaks_format( with_message( 50, ours.data( ), ours.size( ), 1 ) ) &&
			                    breaks_format( with_message( -1, ours.data( ), ours.size( ), 0 ) ) &&
			                    !breaks_format( with_message( 55, ours.data( ), ours.size( ), 0 ) );

			if( !breaks )
				std::printf( "  breaks=%d\n", breaks );

			return breaks;
		}

		// does sealing a file on disk sign it with the build's key, once?
		bool seals_a_file( const demos::stamp::report_t& report ) {
			namespace stamp                                   = demos::stamp;
			namespace signature                               = demos::signature;
			const std::vector< std::uint8_t >          demo   = plugin_demo( );
			const std::vector< stamp::plugin_entry_t > record = test_record( );

			// seal the file, try again, and read it back.
			const TempFolder  folder{ "stamps" };
			const std::string path = folder.file( "run.dem" );
			stamp::report_t   from_file;
			const auto        build_signed = signature::release_build( ) ? stamp::signed_t::release
			                                                             : stamp::signed_t::development;
			const bool        file         = write_file( path, std::string( demo.begin( ), demo.end( ) ) ) &&
			                  stamp::seal_file( path, record, 0xc0ffee00u ) &&
			                  !stamp::seal_file( path, record, 0xc0ffee00u ) && stamp::read_file( path, from_file ) &&
			                  stamp::valid( from_file ) && from_file.m_signed == build_signed &&
			                  from_file.m_entries.size( ) == report.m_entries.size( );

			if( !file )
				std::printf( "  file=%d\n", file );

			return file;
		}

		// do the card and p2sr_demo_verify say what each demo is?
		bool shows_stamps( const std::vector< std::uint8_t >& release, const demos::stamp::report_t& report ) {
			namespace stamp                        = demos::stamp;
			const auto                        keys = test_keys( );
			const std::vector< std::uint8_t > demo = plugin_demo( );
			const std::vector< std::uint8_t > development =
			    sealed( demo, test_record( ),
			            { demos::signature::development_seed( ), demos::signature::key_kind_t::development } );
			stamp::report_t developed;
			stamp::read( development.data( ), development.size( ), developed, keys );

			// summaries of a development, a release and an unsigned demo.
			demos::stamp_summary_t summary{ }, release_summary{ }, unsigned_summary{ };
			demos::summarize( developed, summary, default_interval_per_tick );
			demos::summarize( report, release_summary, default_interval_per_tick );
			stamp::report_t unsigned_report;
			stamp::read( demo.data( ), demo.size( ), unsigned_report, keys );
			demos::summarize( unsigned_report, unsigned_summary, default_interval_per_tick );

			// the lines for one edited after signing.
			std::vector< std::uint8_t > edited = release;
			flip_text( edited, "sv_cheats" );
			stamp::report_t edited_report;
			stamp::read( edited.data( ), edited.size( ), edited_report, keys );
			std::vector< std::string > lines;
			demos::print_report( edited_report, &collect_line, &lines );

			const bool shown =
			    text_is( summary.m_signature, "Development build" ) && summary.m_signed == 2 &&
			    text_is( release_summary.m_signature, "Valid (release build)" ) && release_summary.m_signed == 3 &&
			    release_summary.m_verdict == static_cast< std::int32_t >( demos::stamp_verdict_t::valid ) &&
			    text_is( release_summary.m_plugins, "3 recorded" ) &&
			    text_is( release_summary.m_client, "test \xC2\xB7 Run mode \xC2\xB7 Allowed" ) &&
			    text_is( release_summary.m_settings, "1 at the start \xC2\xB7 1 changes" ) &&
			    text_is( release_summary.m_files, "1 checked" ) &&
			    text_is( release_summary.m_timer, "Finished 0.83 \xC2\xB7 0 splits \xC2\xB7 1 pause" ) &&
			    unsigned_summary.m_verdict == static_cast< std::int32_t >( demos::stamp_verdict_t::modified ) &&
			    text_is( unsigned_summary.m_plugins, "Not signed" ) && !lines.empty( ) &&
			    lines[ 0 ] == "signature: invalid (edited after signing), client binaries c0ffee00" &&
			    text_is( demos::signature_text( stamp::signed_t::missing ), "Missing" );

			if( !shown )
				std::printf( "  shown=%d (%s | %s | %s)\n", shown, release_summary.m_client, release_summary.m_settings,
				             lines.empty( ) ? "" : lines[ 0 ].c_str( ) );

			return shown;
		}

		// a sealed demo reads back whole, any change to it shows, and each report says so.
		bool test_stamp_reading( ) {
			const std::vector< std::uint8_t > release = sealed( plugin_demo( ), test_record( ), test_release_key( ) );

			// read the sealed demo as a verifier does.
			demos::stamp::report_t report;
			const bool             read = demos::stamp::read( release.data( ), release.size( ), report, test_keys( ) );

			// everything is there, whoever signed, and no change gets past.
			return sealed_entries_read( report, read ) && development_signatures( release ) &&
			       every_byte_signed( release ) && format_breaks_refused( release ) && seals_a_file( report ) &&
			       shows_stamps( release, report );
		}

		// a library the client couldn't hash stays in the record and the
		// summary with a zero hash, its reason beside it; the signature holds
		// and the demo follows the format, and every report lists each one.
		bool test_stamp_missing_hashes( ) {
			namespace stamp                             = demos::stamp;
			std::vector< stamp::plugin_entry_t > record = test_record( );
			record[ 2 ].m_hash                          = { };
			record.push_back( test_entry( stamp::kind_registered, "", "dxvk/dxvk_d3d9.dll", 0 ) );

			// a demo with that record and why one hash is missing, sealed.
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro3", 20 );
			add_packet( bytes, sdk::dem_packet, 1, { }, 4 );

			for( const stamp::MessageWriter& message : stamp::record( record ) )
				add_message( bytes, 5, message );

			add_message( bytes, 5, stamp::hash_missing( "bin/engine.dll", "the file couldn't be read" ) );
			add_frame( bytes, sdk::dem_stop, 20 );
			const std::vector< std::uint8_t > demo = sealed( bytes, record, test_release_key( ) );

			// read it: valid, with both listed.
			stamp::report_t report;
			stamp::read( demo.data( ), demo.size( ), report, test_keys( ) );
			const std::vector< stamp::missing_hash_t > missing = stamp::missing_hashes( report );

			const bool read = stamp::valid( report ) && report.m_signed == stamp::signed_t::release &&
			                  missing.size( ) == 2 && missing[ 0 ].m_entry.m_file == "bin/engine.dll" &&
			                  missing[ 0 ].m_reason == "the file couldn't be read" &&
			                  missing[ 1 ].m_entry.m_file == "dxvk/dxvk_d3d9.dll" &&
			                  missing[ 1 ].m_reason == "no reason recorded" && stamp::hash_available( record[ 0 ] );

			// the card and the report say which.
			demos::stamp_summary_t summary{ };
			demos::summarize( report, summary, default_interval_per_tick );
			std::vector< std::string > lines;
			demos::print_report( report, &collect_line, &lines );
			const auto has = [ & ]( const char* line ) {
				return std::find( lines.begin( ), lines.end( ), line ) != lines.end( );
			};

			const bool shown = text_is( summary.m_plugins, "4 recorded \xC2\xB7 2 without a hash" ) &&
			                   has( "library verification: INCOMPLETE" ) &&
			                   has( "signed library: first-party bin/engine.dll hash unavailable" ) &&
			                   has( "hash unavailable: first-party bin/engine.dll: the file couldn't be read" ) &&
			                   has( "hash unavailable: registered dxvk/dxvk_d3d9.dll: no reason recorded" );

			// every hash there: complete.
			stamp::report_t whole;
			const auto      release = sealed( plugin_demo( ), test_record( ), test_release_key( ) );
			stamp::read( release.data( ), release.size( ), whole, test_keys( ) );
			lines.clear( );
			demos::print_report( whole, &collect_line, &lines );
			const bool complete = stamp::missing_hashes( whole ).empty( ) && has( "library verification: complete" );

			if( !( read && shown && complete ) )
				std::printf( "  read=%d (%u missing, %u problems) shown=%d (%s) complete=%d\n", read,
				             static_cast< unsigned >( missing.size( ) ),
				             static_cast< unsigned >( report.m_problems.size( ) ), shown, summary.m_plugins, complete );

			return read && shown && complete;
		}

		bool test_stamp_signature_keys( ) {
			namespace signature = demos::signature;

			// the build's release key, when it has one, is the committed one.
			// RFC 8032's second Ed25519 test: the keys openssl makes, which
			// docs/releasing.md has the maintainer make, are the same.
			signature::seed_t       rfc_seed{ };
			signature::public_key_t rfc_public{ };
			signature::signature_t  rfc_signature{ };
			const std::uint8_t      rfc_message = 0x72;

			const bool rfc = parse_hex( "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb", 64,
			                            rfc_seed.data( ), 32 ) &&
			                 parse_hex( "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", 64,
			                            rfc_public.data( ), 32 ) &&
			                 parse_hex( "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e1599"
			                            "6e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00",
			                            128, rfc_signature.data( ), 64 ) &&
			                 signature::public_key( rfc_seed ) == rfc_public &&
			                 signature::sign( rfc_seed, &rfc_message, 1 ) == rfc_signature;
			const bool matches = signature::release_key_matches( ) && rfc &&
			                     signature::release_build( ) ==
			                         ( signature::build_key( ).m_kind == signature::key_kind_t::release );

			if( !matches )
				std::printf( "  matches=%d rfc=%d\n", matches, rfc );

			return matches;
		}

		// which of the game's files a run records.
		bool run_files_picked( ) {
			const bool picked = demos::run_file( "C:/P2/portal2/scripts/vscripts/mapspawn.nut" ) &&
			                    demos::run_file( "C:/P2/portal2/scripts/talker/glados.txt" ) &&
			                    demos::run_file( "C:/P2/portal2/pak01_dir.vpk" ) &&
			                    demos::run_file( "C:/P2/portal2_dlc2/pak01_dir.vpk" ) &&
			                    demos::run_file( "C:/P2/update/pak01_dir.vpk" ) &&
			                    demos::run_file( "C:/P2/portal2_dlc3/pak01_dir.vpk" ) &&
			                    demos::run_file( "C:/P2/portal2_dlc3/pak01_000.vpk" );
			const bool left = !demos::run_file( "C:/P2/portal2/pak01_000.vpk" ) &&
			                  !demos::run_file( "C:/P2/portal2_dlc1/pak01_000.vpk" ) &&
			                  !demos::run_file( "C:/P2/portal2/maps/sp_a1_intro1.bsp" ) &&
			                  !demos::run_file( "C:/P2/portal2/cfg/config.cfg" );

			// found under the game folder's portal2* folders, relative to it, with '/'.
			const TempFolder folder{ "run_files" };
			std::error_code  error;
			fs::create_directories( fs::u8path( folder.file( "portal2/scripts/vscripts" ) ), error );
			fs::create_directories( fs::u8path( folder.file( "bin" ) ), error );
			const bool written = write_file( folder.file( "portal2/scripts/vscripts/a.nut" ), "x" ) &&
			                     write_file( folder.file( "portal2/pak01_dir.vpk" ), "x" ) &&
			                     write_file( folder.file( "bin/b.nut" ), "x" ) &&
			                     write_file( folder.file( "portal2/readme.txt" ), "x" );
			demos::file_list_t             files;
			std::vector< demos::unread_t > unread;
			demos::content_places_t        places;
			places.m_game_root = folder.path( );
			demos::list_folders( places, files, unread );

			const bool found = written && unread.empty( ) && files.size( ) == 2 && files.count( "portal2/pak01_dir.vpk" ) == 1 &&
			                   files.count( "portal2/scripts/vscripts/a.nut" ) == 1;

			if( !( picked && left && found ) )
				std::printf( "  picked=%d left=%d found=%d (%u)\n", picked, left, found,
				             static_cast< unsigned >( files.size( ) ) );

			return picked && left && found;
		}

		// where a loaded library goes in the record.
		bool libraries_classified( ) {
			namespace stamp = demos::stamp;
			demos::classify_t where;
			where.m_client_library                 = demos::fold_path( "C:\\P2SR\\p2sr_core.dll" );
			where.m_game_root                      = demos::fold_path( "C:/Games/Portal 2" );
			where.m_mods                           = { demos::fold_path( "C:/Users/a/P2SR/mods/ghost/ghost.dll" ) };
			where.m_names[ where.m_mods.front( ) ] = "Ghost";
			demos::stamp_module_t client{ }, mod{ }, game{ }, plugin{ }, other{ }, dxvk{ };
			const bool            classified =
			    demos::classify( where, "c:/p2sr/P2SR_core.dll", false, client ) &&
			    client.m_kind == stamp::kind_registered && client.m_name == stamp::client_name &&
			    client.m_file == "P2SR_core.dll" &&
			    demos::classify( where, "C:\\Users\\a\\P2SR\\mods\\ghost\\ghost.dll", false, mod ) &&
			    mod.m_kind == stamp::kind_registered && mod.m_name == "Ghost" &&
			    demos::classify( where, "C:\\Games\\Portal 2\\portal2\\bin\\server.dll", false, game ) &&
			    game.m_kind == stamp::kind_first_party && game.m_file == "portal2/bin/server.dll" &&
			    game.m_name.empty( ) &&
			    demos::classify( where, "C:\\Games\\Portal 2\\portal2\\addons\\sar.dll", true, plugin ) &&
			    plugin.m_kind == stamp::kind_server_plugin && plugin.m_file == "sar.dll" &&
			    !demos::classify( where, "C:\\Windows\\System32\\kernel32.dll", false, other ) &&
			    !demos::classify( where, "C:/Games/Portal 2 Other/bin/engine.dll", false, other ) &&
			    demos::classify( where, "C:\\P2SR\\dxvk\\dxvk_d3d9.dll", false, dxvk ) &&
			    dxvk.m_kind == stamp::kind_registered && dxvk.m_name.empty( ) && dxvk.m_file == "dxvk/dxvk_d3d9.dll" &&
			    !demos::classify( where, "C:/P2SR Other/dxvk_d3d9.dll", false, other ) &&
			    !demos::classify( where, "C:\\Windows\\System32\\vulkan-1.dll", false, other );

			if( !classified )
				std::printf( "  classified=%d\n", classified );

			return classified;
		}

		// the files and loaded libraries a demo's record lists.
		bool test_stamp_files( ) {
			return run_files_picked( ) && libraries_classified( );
		}

		constexpr test_t tests[]{
		    { "demos stamp messages", test_stamp_messages },
		    { "demos stamp reading", test_stamp_reading },
		    { "demos stamp missing hashes", test_stamp_missing_hashes },
		    { "demos stamp signature keys", test_stamp_signature_keys },
		    { "demos stamp files", test_stamp_files },
		};
	}

	// stamp reading tests go here, in this file only.
	const add_tests_t add{ tests };
}
