#include "blake3.h"
#include "callback.h"
#include "events.h"
#include "feature_table.h"
#include "folders_test_support.h"
#include "frame_metrics.h"
#include "job_queue.h"
#include "sha256.h"
#include "spsc_ring.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "version.h"

#include <algorithm>
#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <type_traits>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the version comes from the release tag through CMake: three numbers,
		// then an optional suffix ("1.2.3", "1.2.3-rc.1", "0.0.0-dev"), and the
		// User-Agent carries the same one.
		bool test_version( ) {
			// there is a version.
			const char* value = version( );
			if( !value )
				return false;

			// three numbers with dots between them.
			const char* cursor = value;

			for( int part = 0; part < 3; ++part ) {
				if( part > 0 && *cursor++ != '.' )
					return false;

				if( *cursor < '0' || *cursor > '9' )
					return false;

				while( *cursor >= '0' && *cursor <= '9' )
					++cursor;
			}

			// then nothing, or a suffix, and the User-Agent ends with the same text.
			const bool shaped = *cursor == '\0' || ( cursor[ 0 ] == '-' && cursor[ 1 ] != '\0' );

			return shaped && std::strcmp( user_agent( ), ( std::string{ "P2SR-Client/" } + value ).c_str( ) ) == 0;
		}

		// BLAKE3 matches the official test vectors (input byte i is
		// i mod 251), fed in two uneven pieces across chunk edges, and for a file.
		bool test_blake3( ) {
			// the official vectors: an input size and its hash.
			struct vector_t {
				std::size_t m_size;
				const char* m_hash;
			};

			static constexpr vector_t vectors[]{
			    { 0, "af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262" },
			    { 1, "2d3adedff11b61f14c886e35afa036736dcd87a74d27b5c1510225d0f592e213" },
			    { 1023, "10108970eeda3eb932baac1428c7a2163b0e924c9a9e25b35bba72b28f70bd11" },
			    { 1024, "42214739f095a406f3fc83deb889744ac00df831c10daa55189b5d121c855af7" },
			    { 1025, "d00278ae47eb27b34faecf67b4fe263f82d5412916c1ffd97c8cb7fb814b8444" },
			    { 2048, "e776b6028c7cd22a4d0ba182a8bf62205d2ef576467e838ed6f2529b85fba24a" },
			    { 2049, "5f4d72f40d7a5f82b15ca2b2e44b1de3c2ef86c426c95c1af0b6879522563030" },
			    { 3073, "7124b49501012f81cc7f11ca069ec9226cecb8a2c850cfe644e327d22d3e1cd3" },
			    { 4097, "9b4052b38f1c5fc8b1f9ff7ac7b27cd242487b3d890d15c96a1c25b8aa0fb995" },
			    { 5120, "9cadc15fed8b5d854562b26a9536d9707cadeda9b143978f319ab34230535833" },
			    { 31744, "62b6960e1a44bcc1eb1a611a8d6235b6b4b78f32e7abc4fb4c6cdcce94895c47" },
			    { 102400, "bc3e3d41a1146b069abffad3c0d44860cf664390afce4d9661f7902e7943e085" },
			};

			// the input they were made from.
			std::vector< std::uint8_t > input( 102400 );

			for( std::size_t index = 0; index < input.size( ); ++index )
				input[ index ] = static_cast< std::uint8_t >( index % 251 );

			// each size hashes the same whole and in two pieces.
			std::size_t passed{ };

			for( const vector_t& vector : vectors ) {
				Blake3 whole;
				whole.update( input.data( ), vector.m_size );
				Blake3 pieces;
				pieces.update( input.data( ), vector.m_size / 3 );
				pieces.update( input.data( ) + vector.m_size / 3, vector.m_size - vector.m_size / 3 );
				passed += blake3_hex( whole.finish( ) ) == vector.m_hash &&
				                  blake3_hex( pieces.finish( ) ) == vector.m_hash
				              ? 1
				              : 0;
			}

			// a file hashes like the largest vector; a missing file fails.
			const TempFolder  folder{ "blake3" };
			const std::string path = std::string( folder.path( ) ) + "/input.bin";
			blake3_digest_t   digest{ };
			const bool        file = write_file( path, std::string( input.begin( ), input.end( ) ) ) &&
			                  file_blake3( path, digest ) &&
			                  blake3_hex( digest ) == vectors[ std::size( vectors ) - 1 ].m_hash &&
			                  !file_blake3( path + ".missing", digest );

			if( passed != std::size( vectors ) || !file )
				std::printf( "  passed=%u of %u file=%d\n", static_cast< unsigned >( passed ),
				             static_cast< unsigned >( std::size( vectors ) ), file );

			return passed == std::size( vectors ) && file;
		}

		// the job queue runs jobs in the order they were posted, from any
		// thread, and runs what's left when it stops.
		bool test_job_queue( ) {
			// a queue that isn't started refuses jobs.
			JobQueue           queue;
			std::vector< int > order;
			const bool         refused = !queue.post( [ &order ] { order.push_back( -1 ); } );
			queue.start( );

			// jobs run in the order they were posted.
			for( int job = 0; job < 50; ++job )
				queue.post( [ &order, job ] { order.push_back( job ); } );

			queue.flush( );
			const bool flushed = order.size( ) == 50 && std::is_sorted( order.begin( ), order.end( ) );

			// stopping runs what is left, and nothing is taken after it.
			queue.post( [ &order ] { order.push_back( 50 ); } );
			queue.stop( );
			const bool stopped = order.size( ) == 51 && order.back( ) == 50 && !queue.running( ) &&
			                     !queue.post( [] {} );

			if( !( refused && flushed && stopped ) )
				std::printf( "  refused=%d flushed=%d stopped=%d\n", refused, flushed, stopped );

			return refused && flushed && stopped;
		}

		// SHA-256 matches FIPS 180-4's examples, whole or fed in
		// uneven pieces across block edges, and for a file.
		bool test_sha256( ) {
			// the published examples.
			const std::string two_blocks = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
			const std::string million( 1000000, 'a' );
			const bool        known =
			    sha256_hex( "", 0 ) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" &&
			    sha256_hex( "abc", 3 ) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" &&
			    sha256_hex( two_blocks.data( ), two_blocks.size( ) ) ==
			        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1" &&
			    sha256_hex( million.data( ), million.size( ) ) ==
			        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0";

			// the same bytes fed in growing pieces.
			Sha256      pieces;
			std::size_t done{ };
			for( std::size_t size = 1; done < million.size( ); size = size * 3 + 1 ) {
				const std::size_t left = million.size( ) - done;
				const std::size_t take = size < left ? size : left;
				pieces.update( million.data( ) + done, take );
				done += take;
			}

			const bool streamed = sha256_hex( pieces.finish( ) ) == sha256_hex( million.data( ), million.size( ) );

			// a file, and a missing one.
			const TempFolder  folder{ "sha256" };
			const std::string path = std::string( folder.path( ) ) + "/abc.bin";
			std::string       hex;

			const bool file = write_file( path, "abc" ) && file_sha256( path, hex ) && hex == sha256_hex( "abc", 3 ) &&
			                  !file_sha256( path + ".gone", hex ) && hex.empty( );

			return known && streamed && file;
		}

		// every row has a unique name, help text, and a default within range.
		bool test_feature_table( ) {
			static_assert( std::size( feature_table ) == feature_count );

			// every row is named, described and in range.
			for( std::size_t index = 0; index < feature_count; ++index ) {
				const feature_info_t& info = feature_table[ index ];
				if( !info.m_name || !info.m_name[ 0 ] || !info.m_help || !info.m_help[ 0 ] )
					return false;

				if( info.m_default < 0 || info.m_default > info.m_maximum || info.m_maximum < 1 )
					return false;

				for( std::size_t other = 0; other < index; ++other )
					if( std::strcmp( feature_table[ other ].m_name, info.m_name ) == 0 )
						return false;

				// verifiers approved the first performance fixes; the ones added since are allowed with the client's
				// proof.
				if( info.m_group == feature_group_t::performance && info.m_run_status != run_status_t::allowed )
					return false;

				if( info.m_group == feature_group_t::practice && info.m_run_status != run_status_t::practice_only )
					return false;
			}

			return default_features( )[ static_cast< std::size_t >( feature_t::partner_view_fps ) ] == 120;
		}

		// practice-only features never act in run mode, and the badge shows the
		// strictest active status.
		bool test_run_status( ) {
			// every row off and available.
			feature_values_t values{ };
			feature_flags_t  available{ };
			values.fill( 0 );
			available.fill( true );

			if( strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed )
				return false;

			// noclip acts in Practice only.
			values[ static_cast< std::size_t >( feature_t::noclip ) ] = 1;

			if( feature_active( feature_t::noclip, 1, true, run_mode_t::run ) ||
			    !feature_active( feature_t::noclip, 1, true, run_mode_t::practice ) )
				return false;

			if( strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed ||
			    strictest_run_status( values, available, run_mode_t::practice ) != run_status_t::practice_only )
				return false;

			// the performance fixes are allowed.
			values[ static_cast< std::size_t >( feature_t::frame_limiter ) ] = 1;

			if( strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed )
				return false;

			// and so is Newer DXVK.
			values[ static_cast< std::size_t >( feature_t::newer_dxvk ) ] = 1;

			if( feature_info( feature_t::newer_dxvk ).m_run_status != run_status_t::allowed ||
			    strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed )
				return false;

			// and no shadows on the portal gun.
			values[ static_cast< std::size_t >( feature_t::no_viewmodel_shadow ) ] = 1;

			if( feature_info( feature_t::no_viewmodel_shadow ).m_run_status != run_status_t::allowed ||
			    strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed )
				return false;

			// modpacks load in runs too, and are approved.
			values[ static_cast< std::size_t >( feature_t::modpacks ) ] = 1;

			if( feature_info( feature_t::modpacks ).m_run_status != run_status_t::allowed ||
			    !feature_active( feature_t::modpacks, 1, true, run_mode_t::run ) ||
			    strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed )
				return false;

			// a row that failed to install doesn't count.
			available[ static_cast< std::size_t >( feature_t::modpacks ) ] = false;
			return strictest_run_status( values, available, run_mode_t::run ) == run_status_t::allowed;
		}

		// a rate below a row's Run mode minimum is off in Run mode and works in Practice (shadow_depth_fps is legal
		// only at 0 or 30 and up, and so is partner_view_fps).
		bool test_run_minimum( ) {
			feature_values_t values{ };
			feature_flags_t  available{ };
			values.fill( 0 );
			available.fill( true );
			values[ static_cast< std::size_t >( feature_t::shadow_depth_fps ) ] = 1;

			// shadow_depth_fps: off below 30 in Run mode.
			const bool low_off = !feature_active( feature_t::shadow_depth_fps, 1, true, run_mode_t::run ) &&
			                     !feature_active( feature_t::shadow_depth_fps, 29, true, run_mode_t::run ) &&
			                     strictest_run_status( values, available, run_mode_t::run ) == run_status_t::allowed;

			// on from 30, and at any rate in Practice.
			const bool legal_on = feature_active( feature_t::shadow_depth_fps, 30, true, run_mode_t::run ) &&
			                      feature_active( feature_t::shadow_depth_fps, 1000, true, run_mode_t::run ) &&
			                      feature_active( feature_t::shadow_depth_fps, 1, true, run_mode_t::practice );

			// partner_view_fps has the same minimum.
			const bool partner = !feature_active( feature_t::partner_view_fps, 1, true, run_mode_t::run ) &&
			                     !feature_active( feature_t::partner_view_fps, 29, true, run_mode_t::run ) &&
			                     feature_active( feature_t::partner_view_fps, 30, true, run_mode_t::run ) &&
			                     feature_active( feature_t::partner_view_fps, 1000, true, run_mode_t::run ) &&
			                     feature_active( feature_t::partner_view_fps, 29, true, run_mode_t::practice );

			// every other row keeps its whole range in Run mode.
			bool others = true;

			for( std::size_t index = 0; index < feature_count; ++index ) {
				const auto which = static_cast< feature_t >( index );
				if( which != feature_t::shadow_depth_fps && which != feature_t::partner_view_fps &&
				    feature_table[ index ].m_run_minimum != 0 )
					others = false;
			}

			return low_off && legal_on && partner && others &&
			       feature_info( feature_t::shadow_depth_fps ).m_default >= 30 &&
			       feature_info( feature_t::partner_view_fps ).m_default >= 30 &&
			       feature_info( feature_t::frame_queue_depth ).m_default == 1;
		}

		void count_level_start( void* context, const level_start_event_t& event ) {
			auto* counter = static_cast< counter_t* >( context );
			++counter->m_calls;
			counter->m_last_tick = event.m_tick;
		}

		struct self_removing_t {
			Events* m_events{ };
			int     m_calls{ };
		};

		void remove_self( void* context, const level_start_event_t& ) {
			auto* listener = static_cast< self_removing_t* >( context );
			++listener->m_calls;
			listener->m_events->remove_listener< level_start_event_t >( &remove_self, context );
		}

		// listeners get typed payloads, duplicates and overflow are refused, and
		// a listener may remove itself during dispatch.
		bool test_event_dispatch( ) {
			static_assert( std::is_trivially_copyable_v< entity_input_event_t > );
			static_assert( std::is_trivially_copyable_v< frame_event_t > );
			static_assert( std::size( event_names ) == event_count );

			// two listeners; adding one twice is refused.
			Events    events;
			counter_t first;
			counter_t second;

			if( !events.add_listener< level_start_event_t >( &count_level_start, &first ) ||
			    !events.add_listener< level_start_event_t >( &count_level_start, &second ) ||
			    events.add_listener< level_start_event_t >( &count_level_start, &first ) )
				return false;

			// a third that removes itself the first time it hears.
			self_removing_t once{ &events, 0 };
			if( !events.add_listener< level_start_event_t >( &remove_self, &once ) )
				return false;

			events.dispatch( level_start_event_t{ "sp_a1_intro1", 42 } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 43 } );

			if( first.m_calls != 2 || second.m_calls != 2 || second.m_last_tick != 43 || once.m_calls != 1 )
				return false;

			// other event types don't reach these listeners.
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 44 } );

			if( first.m_calls != 2 || events.listener_count( event_t::level_start ) != 2 )
				return false;

			// a removed listener hears nothing more.
			events.remove_listeners( &first );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 45 } );

			if( first.m_calls != 2 || second.m_calls != 3 )
				return false;

			// the table is fixed: it fills up instead of growing.
			counter_t   many[ Events::max_listeners ];
			std::size_t added = 0;

			for( counter_t& counter : many )
				added += events.add_listener< level_start_event_t >( &count_level_start, &counter );

			if( added != Events::max_listeners - 1 )
				return false;

			// an event is unavailable until something says otherwise.
			if( events.available( event_t::entity_input ) )
				return false;

			events.set_available( event_t::entity_input, true );
			return events.available( event_t::entity_input ) &&
			       std::strcmp( event_name( event_t::cm_flags ), "cm_flags" ) == 0;
		}

		bool test_text_copy( ) {
			// too long is cut.
			char cut[ 4 ];
			copy_text( cut, sizeof( cut ), "abcdef" );

			if( std::strcmp( cut, "abc" ) != 0 )
				return false;

			// "aé" is 3 bytes; a 3-byte buffer holds "a" and the terminator.
			char tight[ 3 ];
			copy_text( tight, std::string{ "a\xC3\xA9" } );

			if( std::strcmp( tight, "a" ) != 0 )
				return false;

			// no text gives an empty one.
			char empty[ 8 ]{ 'x' };
			copy_text( empty, static_cast< const char* >( nullptr ) );

			return empty[ 0 ] == '\0';
		}

		bool test_text_helpers( ) {
			return folder_of( R"(a/b\c.txt)" ) == R"(a/b)" && folder_of( "c.txt" ).empty( ) &&
			       base_name( R"(a/b\c.txt)" ) == "c.txt" && base_name( "c.txt" ) == "c.txt" &&
			       text_is( without_folders( R"(workshop/12\My_Map)" ), "My_Map" ) &&
			       text_is( without_folders( "sp_a1_intro3" ), "sp_a1_intro3" ) &&
			       equal_without_case( "Portal2.EXE", "portal2.exe" ) &&
			       !equal_without_case( "portal2.ex", "portal2.exe" ) &&
			       equal_without_case( std::string{ "-NoVid" }, "-novid" ) &&
			       contains_without_case( "Timer Visible", "visi" ) && !contains_without_case( "Timer", "timers" ) &&
			       contains_without_case( "", "" ) && starts_without_case( "Save01.sav", "SAVE" ) &&
			       !starts_without_case( "sav", "save" ) && starts_without_case( "abc", "" ) &&
			       starts_without_case( "AbcD", "abcX", 3 ) && !starts_without_case( "ab", "abc", 3 ) &&
			       !starts_without_case( "abd", "abc", 3 ) && ends_with( "hud.rml", ".rml" ) &&
			       !ends_with( "rml", ".rml" ) && trim( " \t a b \r\n" ) == "a b" && trim( " \r", " " ) == "\r" &&
			       trim( "   " ).empty( ) && valid_identifier( "hud_timer2", 1, 32 ) &&
			       !valid_identifier( "Hud", 1, 32 ) && !valid_identifier( "2hud", 1, 32 ) &&
			       !valid_identifier( "a", 2, 32 ) && !valid_identifier( "abc", 1, 2 ) &&
			       !valid_identifier( std::string( "ab\0c", 4 ), 1, 32 ) &&
			       !valid_identifier( static_cast< const char* >( nullptr ), 0, 32 );
		}

		bool numbers_round_trip( ) {
			// numbers format and parse with a dot.
			double value{ };
			char   fixed[ 16 ]{ };
			format_fixed( fixed, sizeof( fixed ), 0.25, 2 );

			return format_decimal( 0.1f ) == "0.1" && format_decimal( -10272.05f ) == "-10272.05" &&
			       format_decimal( 1e10f ) == "10000000000" && format_decimal( 0.0f ) == "0" &&
			       format_decimal( 1e-7f ) == "0.0000001" && std::strcmp( fixed, "0.25" ) == 0 &&
			       parse_decimal( "0.25", value ) && value == 0.25 && parse_decimal( "1e-7", value ) &&
			       parse_decimal( "-3", value ) && value == -3.0 && !parse_decimal( "1,5", value ) &&
			       !parse_decimal( "", value ) && !parse_decimal( "nan", value ) && !parse_decimal( "1e999", value ) &&
			       !parse_decimal( "1.5x", value ) && parse_decimal( typed_number( "1,5" ), value ) && value == 1.5;
		}

		// the numbers read and write '.' in any locale: the game may switch
		// the C library to one with a ',' decimal point.
		bool parses_whole_numbers( ) {
			// whole numbers, also written with zero decimals.
			std::int32_t value{ 7 };
			if( !parse_whole( "42", value ) || value != 42 || !parse_whole( "-5", value ) || value != -5 ||
			    !parse_whole( "3.000000", value ) || value != 3 )
				return false;

			// the ends of the range.
			if( !parse_whole( "2147483647", value ) || value != 2147483647 || !parse_whole( "-2147483648", value ) ||
			    value != -2147483647 - 1 )
				return false;

			// anything else fails and leaves the value alone.
			value = 7;

			for( const char* bad :
			     { "", "-", "abc", "12x", " 1", "+1", "1e3", ".5", "2147483648", "99999999999999999999" } ) {
				if( parse_whole( bad, value ) || value != 7 )
					return false;
			}

			return !parse_whole( nullptr, value );
		}

		bool test_text_numbers( ) {
			if( !numbers_round_trip( ) || !parses_whole_numbers( ) )
				return false;

			// find a locale with a comma.
			const char*       current = std::setlocale( LC_NUMERIC, nullptr );
			const std::string previous{ current ? current : "C" };
			bool              comma{ };

			for( const char* name :
			     { "de_DE.UTF-8", "de_DE.utf8", "de_DE", "German_Germany.1252", "de-DE", "fr_FR.UTF-8", "fr_FR" } ) {
				if( std::setlocale( LC_NUMERIC, name ) && locale_decimal_point( ) == ',' ) {
					comma = true;
					break;
				}
			}

			// without one there is nothing more to check.
			if( !comma ) {
				std::setlocale( LC_NUMERIC, previous.c_str( ) );
				std::printf( "  (no locale with a ',' decimal point here; checked in \"C\" only)\n" );

				return true;
			}

			// the same numbers again under it.
			const bool passed = numbers_round_trip( );
			std::setlocale( LC_NUMERIC, previous.c_str( ) );

			return passed;
		}

		// whether a text that the disk has no room for fails, with the old file as it was and nothing beside it.
		bool leaves_no_half_file( disk_full_t noticed ) {
			const TempFolder  folder{ "files_full_disk" };
			const std::string path = folder.file( "a.txt" );

			if( !write_file( path, "old" ) )
				return false;

			bool written{ };
			{
				const FullDisk disk{ noticed };
				written = write_file( path, "new" );
			}

			const bool half = std::filesystem::exists( std::filesystem::u8path( path + ".tmp" ) );
			const bool kept = read_text( path ) == "old";
			if( written || half || !kept )
				std::printf( "  noticed %d: written=%d half=%d kept=%d\n", static_cast< int >( noticed ), written, half, kept );

			return !written && !half && kept;
		}

		bool test_files_full_disk( ) {
			const bool written = leaves_no_half_file( disk_full_t::on_write );
			const bool closed  = leaves_no_half_file( disk_full_t::on_close );

			return written && closed;
		}

		// whole files in a folder with a non-ASCII name: written through a
		// temporary, read back within a size limit, moved aside under a
		// fresh name each time.
		bool test_files( ) {
			namespace fs = std::filesystem;

			// a folder with accented letters.
			const TempFolder  folder{ "files" };
			const std::string dir = folder.file( "\xc3\xa9t\xc3\xa9" );
			std::error_code   error;
			fs::create_directories( fs::u8path( dir ), error );

			// write, read back and overwrite.
			const std::string path = dir + "/a.txt";
			std::string       text;
			if( !( write_file( path, "hello" ) && read_file( path, text ) && text == "hello" &&
			          write_file( path, "bye" ) && read_text( path ) == "bye" &&
			          !fs::exists( fs::u8path( path + ".tmp" ), error ) ) )
				return false;

			if( !( !read_file( path, text, 2 ) && text.empty( ) && !read_file( dir + "/missing.txt", text ) &&
			       move_aside( dir + "/missing.txt" ).empty( ) ) )
				return false;

			// moved aside twice, under two names.
			const std::string first = move_aside( path );
			if( !( !first.empty( ) && first.find( ".corrupt-" ) != std::string::npos &&
			       !fs::exists( fs::u8path( path ), error ) && read_text( first ) == "bye" ) )
				return false;

			const std::string second = write_file( path, "again" ) ? move_aside( path ) : std::string{ };
			if( !( !second.empty( ) && second != first && read_text( second ) == "again" &&
			       read_text( first ) == "bye" ) )
				return false;

			return true;
		}

		void wait_a_millisecond( ) {
			std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
		}

		bool test_metrics( ) {
			// three frames, one of them with a shadow update.
			auto metrics = std::make_unique< FrameMetrics >( );
			metrics->set_tracing( true );
			metrics->set_simulating( true );
			metrics->record_frame( );
			wait_a_millisecond( );
			metrics->record_shadow_update( 0.25, true );
			metrics->record_frame( );
			metrics->set_simulating( false );
			wait_a_millisecond( );
			metrics->record_frame( );

			// the dump has a header and two rows.
			const TempFolder  folder{ "metrics" };
			const std::string path = folder.file( "metrics.csv" );
			if( !metrics->dump( path ) )
				return false;

			const std::string text = read_text( path );
			return std::count( text.begin( ), text.end( ), '\n' ) == 3;
		}

		// collection is dormant until tracing asks for it.
		bool test_metrics_dormant( ) {
			auto metrics = std::make_unique< FrameMetrics >( );
			metrics->record_frame( );
			wait_a_millisecond( );
			metrics->record_frame( );
			metrics->record_shadow_update( 0.5, false );

			return !metrics->collecting( ) && metrics->count( ) == 0;
		}

		// the trace summary's maths: the rate, its lows and spread from
		// frame times, nearest-rank percentiles, and empty inputs.
		bool test_frame_summary( ) {
			const auto about = []( double value, double expected ) {
				return std::fabs( value - expected ) < 1e-6 * std::max( 1.0, std::fabs( expected ) );
			};

			// 990 frames of 1 ms, 9 of 10 ms and one of 100 ms, slowest first.
			std::vector< double > frames( 990, 1.0 );
			frames.insert( frames.begin( ), 9, 10.0 );
			frames.insert( frames.begin( ), 100.0 );
			std::vector< double > latency;

			for( int value = 100; value >= 1; --value )
				latency.push_back( static_cast< double >( value ) );

			// one long trace.
			const frame_summary_t summary = summarize_frames( frames, latency, latency, { 0, 2, 4 } );

			// mean 1.18 ms; the squares' sum is 990 * 0.18^2 + 9 * 8.82^2 + 98.82^2.
			const double sd = std::sqrt( ( 990.0 * 0.18 * 0.18 + 9.0 * 8.82 * 8.82 + 98.82 * 98.82 ) / 1000.0 );
			if( !( summary.m_frames == 1000 && about( summary.m_average_fps, 1000.0 * 1000.0 / 1180.0 ) &&
			          about( summary.m_low_1_fps, 1000.0 * 10.0 / 190.0 ) && about( summary.m_low_01_fps, 10.0 ) &&
			          about( summary.m_frame_sd_ms, sd ) ) )
				return false;

			if( !( summary.m_latency_frames == 100 && summary.m_latency_p50_ms == 50.0 &&
			       summary.m_latency_p90_ms == 90.0 && summary.m_latency_p99_ms == 99.0 &&
			       summary.m_latency_max_ms == 100.0 ) )
				return false;

			if( !( summary.m_display_frames == 100 && summary.m_display_p50_ms == 50.0 &&
			       summary.m_display_p99_ms == 99.0 && summary.m_display_max_ms == 100.0 ) )
				return false;

			if( !( summary.m_mouse_frames == 3 && about( summary.m_mouse_average, 2.0 ) && summary.m_mouse_max == 4 ) )
				return false;

			// a lone frame is its own lows; nothing gives zeros.
			const frame_summary_t one = summarize_frames( { 4.0 }, { 2.5 }, { }, { } );
			if( !( about( one.m_average_fps, 250.0 ) && about( one.m_low_1_fps, 250.0 ) &&
			       about( one.m_low_01_fps, 250.0 ) && one.m_frame_sd_ms == 0.0 && one.m_latency_p99_ms == 2.5 &&
			       one.m_display_frames == 0 && one.m_mouse_frames == 0 ) )
				return false;

			const frame_summary_t none = summarize_frames( { }, { }, { }, { } );
			if( !( none.m_frames == 0 && none.m_average_fps == 0.0 && none.m_low_1_fps == 0.0 &&
			       none.m_latency_frames == 0 && none.m_latency_p50_ms == 0.0 ) )
				return false;

			return percentile( { }, 0.5 ) == 0.0 && percentile( { 1.0, 2.0, 3.0, 4.0 }, 0.5 ) == 2.0 &&
			       percentile( { 1.0, 2.0, 3.0, 4.0 }, 0.0 ) == 1.0 &&
			       slowest_frames_fps( { 1.0, 2.0, 4.0 }, 0.01 ) == 250.0;
		}

		// a frame's input read, render end and present make one sample: the
		// present that came after its render end, its mouse messages, and no
		// present for a frame that rendered none.
		bool test_metrics_latency( ) {
			auto metrics = std::make_unique< FrameMetrics >( );
			metrics->set_counting_mouse( true );
			metrics->set_tracing( true );
			metrics->set_simulating( true );

			// a present from before any frame rendered belongs to none.
			metrics->record_frame( );
			const Qpc::tick_t early = Qpc::now( );
			const bool        none  = metrics->present_frame( early ) == 0;

			// a frame with input, two mouse messages, a render and a present.
			metrics->record_input( );
			metrics->record_render_start( );
			metrics->record_mouse_message( );
			metrics->record_mouse_message( );
			metrics->record_render_end( );
			const Qpc::tick_t   called = Qpc::now( );
			const std::uint32_t shown  = metrics->present_frame( called );
			wait_a_millisecond( );
			metrics->record_present( shown, called, Qpc::now( ) );

			// the driver shows it a millisecond later.
			wait_a_millisecond( );
			metrics->record_displayed( shown, Qpc::now( ) );

			// the second frame renders, but its present comes only after the trace.
			metrics->record_frame( );
			metrics->record_input( );
			metrics->record_render_start( );
			metrics->record_render_end( );
			metrics->record_frame( );

			// only the first frame has a latency.
			const frame_summary_t summary = metrics->summary( );

			bool passed = none && shown != 0 && summary.m_frames == 2 && summary.m_latency_frames == 1 &&
			          summary.m_latency_p50_ms >= 1.0 && summary.m_display_frames == 1 &&
			          summary.m_display_p50_ms >= summary.m_latency_p50_ms + 1.0 && summary.m_mouse_frames == 2 &&
			          summary.m_mouse_max == 2 && std::fabs( summary.m_mouse_average - 1.0 ) < 1e-9;

			// a new trace counts only its own frames, and a frame handed over
			// before it never takes one of its presents.
			metrics->set_tracing( false );
			metrics->set_counting_mouse( false );
			metrics->set_tracing( true );
			metrics->record_frame( );
			const Qpc::tick_t late = Qpc::now( );
			metrics->record_present( metrics->present_frame( late ), late, Qpc::now( ) );
			metrics->record_frame( );
			const frame_summary_t next = metrics->summary( );
			if( !( next.m_frames == 1 && next.m_latency_frames == 0 && next.m_mouse_frames == 0 ) )
				return false;

			// the dump has the latency columns.
			const TempFolder  folder{ "metrics_latency" };
			const std::string path = folder.file( "metrics.csv" );
			const std::string text = metrics->dump( path ) ? read_text( path ) : std::string{ };

			return passed &&
			       text.find( ",input_to_present_ms,mouse_messages,displayed_qpc,input_to_display_ms" ) !=
			           std::string::npos &&
			       std::count( text.begin( ), text.end( ), '\n' ) == 4;
		}

		// one frame a millisecond apart at each step; returns when its present did.
		Qpc::tick_t timed_frame( FrameMetrics& metrics, Qpc::tick_t& input ) {
			metrics.record_frame( );
			metrics.record_input( );
			input = Qpc::now( );
			metrics.record_render_start( );
			metrics.record_render_end( );
			const Qpc::tick_t   called = Qpc::now( );
			const std::uint32_t shown  = metrics.present_frame( called );
			wait_a_millisecond( );
			const Qpc::tick_t returned = Qpc::now( );
			metrics.record_present( shown, called, returned );
			wait_a_millisecond( );
			metrics.record_displayed( shown, Qpc::now( ) );

			return returned;
		}

		// the live latency readers: frames are timed without a trace or its buffer, each span comes out once, the same
		// as a trace measures, and nothing is timed once they stop.
		bool test_metrics_live( ) {
			// live only: one timed frame gives both readings, once.
			auto metrics = std::make_unique< FrameMetrics >( );
			metrics->set_live( true );
			const bool on = metrics->collecting( ) && !metrics->tracing( );

			Qpc::tick_t       input{ };
			const Qpc::tick_t returned = timed_frame( *metrics, input );
			metrics->record_frame( );

			latency_reading_t readings[ FrameMetrics::live_readings ]{ };
			const std::size_t count   = metrics->take_latencies( readings, FrameMetrics::live_readings );
			const double      present = Qpc::milliseconds( returned - input );
			if( !( on && count == 2 && readings[ 0 ].m_kind == latency_kind_t::to_present &&
			          readings[ 1 ].m_kind == latency_kind_t::to_screen &&
			          std::fabs( readings[ 0 ].m_ms - present ) < 0.5 && readings[ 0 ].m_ms >= 1.0f &&
			          readings[ 1 ].m_ms >= readings[ 0 ].m_ms + 1.0f &&
			          metrics->take_latencies( readings, FrameMetrics::live_readings ) == 0 && metrics->count( ) == 0 ) )
				return false;

			// a trace alongside reads the same frames as the live readers.
			metrics->set_tracing( true );
			timed_frame( *metrics, input );
			metrics->record_frame( );
			const std::size_t     traced  = metrics->take_latencies( readings, FrameMetrics::live_readings );
			const frame_summary_t summary = metrics->summary( );
			if( !( traced == 2 && summary.m_latency_frames == 1 &&
			       std::fabs( summary.m_latency_p50_ms - readings[ 0 ].m_ms ) < 1e-3 && summary.m_display_frames == 1 &&
			       std::fabs( summary.m_display_p50_ms - readings[ 1 ].m_ms ) < 1e-3 ) )
				return false;

			metrics->set_tracing( false );

			// stopped: dormant again, and a frame then gives nothing.
			metrics->set_live( false );
			timed_frame( *metrics, input );
			metrics->record_frame( );

			return !metrics->collecting( ) &&
			       metrics->take_latencies( readings, FrameMetrics::live_readings ) == 0;
		}

		// member_callback reaches a member function through data members and
		// accessors, with the callback's arguments, and a void callback drops the result.
		struct callback_inner_t {
			int m_total{ };

			int add( int value ) noexcept {
				m_total += value;
				return m_total;
			}

			int total( ) const noexcept {
				return m_total;
			}
		};

		struct callback_outer_t {
			callback_inner_t m_inner;

			callback_inner_t& inner( ) noexcept {
				return m_inner;
			}

			bool empty( ) const {
				return m_inner.m_total == 0;
			}
		};

		bool test_member_callback( ) {
			using add_fn_t   = int ( * )( void*, int );
			using drop_fn_t  = void ( * )( void*, int );
			using total_fn_t = int ( * )( void* );
			using empty_fn_t = bool ( * )( void* );

			// callbacks to members of a member and behind an accessor.
			callback_outer_t outer{ };
			const add_fn_t      add     = member_callback< &callback_outer_t::m_inner, &callback_inner_t::add >;
			const drop_fn_t     drop    = member_callback< &callback_outer_t::m_inner, &callback_inner_t::add >;
			const total_fn_t    total   = member_callback< &callback_outer_t::m_inner, &callback_inner_t::total >;
			const total_fn_t    through = member_callback< &callback_outer_t::inner, &callback_inner_t::total >;

			// each call reaches the same object.
			const empty_fn_t empty = member_callback< &callback_outer_t::empty >;
			if( !empty( &outer ) || add( &outer, 2 ) != 2 )
				return false;

			drop( &outer, 3 );
			return total( &outer ) == 5 && through( &outer ) == 5 && !empty( &outer );
		}

		// pushes 0 to count - 1, waiting whenever the ring is full.
		void produce( SpscRing< int, 8 >& ring, int count ) {
			for( int value = 0; value < count; ) {
				if( ring.push( value ) )
					++value;
				else
					std::this_thread::yield( );
			}
		}

		// the hand-over ring: full at its capacity, in order, and correct while
		// one thread fills it and another empties it at the same time.
		bool test_spsc_ring( ) {
			// an empty ring.
			SpscRing< int, 4 > ring;

			if( !ring.empty( ) || ring.front( ) )
				return false;

			// it takes four and refuses a fifth.
			bool filled = true;

			for( int value = 0; value < 4; ++value )
				filled = filled && ring.push( value );

			if( !filled || ring.push( 4 ) || ring.empty( ) || *ring.front( ) != 0 )
				return false;

			// one out makes room, and the order holds.
			ring.pop( );

			if( !ring.push( 4 ) )
				return false;

			for( int value = 1; value <= 4; ++value ) {
				if( !ring.front( ) || *ring.front( ) != value )
					return false;

				ring.pop( );
			}

			if( !ring.empty( ) )
				return false;

			// a value at a time across threads: every one arrives, in order.
			constexpr int      count = 20000;
			SpscRing< int, 8 > shared;
			std::thread        producer{ &produce, std::ref( shared ), count };
			int                expected = 0;
			bool               ordered  = true;
			while( expected < count ) {
				if( const int* value = shared.front( ) ) {
					ordered = ordered && *value == expected;
					shared.pop( );
					++expected;
				}
				else
					std::this_thread::yield( );
			}

			producer.join( );

			return ordered && shared.empty( );
		}

		// bytes to hex and back (the demo signature's keys and values).
		bool test_hex_text( ) {
			// both directions, then bad lengths and digits.
			std::uint8_t bytes[ 3 ]{ };
			const bool   hex = hex_text( "\x01\xab\xff", 3 ) == "01abff" && parse_hex( "01ABff", 6, bytes, 3 ) &&
			                 bytes[ 0 ] == 1 && bytes[ 1 ] == 0xab && bytes[ 2 ] == 0xff &&
			                 !parse_hex( "01ab", 4, bytes, 3 ) && !parse_hex( "01abfg", 6, bytes, 3 ) &&
			                 !parse_hex( nullptr, 0, bytes, 0 );

			return hex;
		}

		constexpr test_t tests[]{
		    { "spsc ring", test_spsc_ring },
		    { "sha256", test_sha256 },
		    { "blake3", test_blake3 },
		    { "job queue", test_job_queue },
		    { "files", test_files },
		    { "files on a full disk", test_files_full_disk },
		    { "frame_metrics", test_metrics },
		    { "frame_metrics_dormant", test_metrics_dormant },
		    { "frame_metrics_latency", test_metrics_latency },
		    { "frame_metrics_live", test_metrics_live },
		    { "frame_summary", test_frame_summary },
		    { "text copy", test_text_copy },
		    { "text helpers", test_text_helpers },
		    { "text numbers", test_text_numbers },
		    { "version", test_version },
		    { "member_callback", test_member_callback },
		    { "feature_table", test_feature_table },
		    { "run_status", test_run_status },
		    { "run_minimum", test_run_minimum },
		    { "event_dispatch", test_event_dispatch },
		    { "hex text", test_hex_text },
		};
	}

	test_table_t core_tests( ) noexcept {
		return make_table( tests );
	}
}
