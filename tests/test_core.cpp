#include "boot_launch.h"
#include "bundled_dxvk.h"
#include "callback.h"
#include "client.h"
#include "clock.h"
#include "config_file.h"
#include "console.h"
#include "events.h"
#include "feature_table.h"
#include "frame_metrics.h"
#include "settings/settings_model.h"
#include "blake3.h"
#include "boards/boards.h"
#include "game_options/remembered_cvar.h"
#include "menus/menu_screen.h"
#include "practice/practice_screen.h"
#include "job_queue.h"
#include "sha256.h"
#include "spsc_ring.h"
#include "test_mode.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "version.h"

#include <chrono>
#include <memory>
#include <cmath>
#include <algorithm>
#include <clocale>
#include <cstdio>
#include <thread>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <functional>
#include <system_error>
#include <iterator>
#include <string>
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
			for( int job = 0; job < 50; ++job ) {
				queue.post( [ &order, job ] { order.push_back( job ); } );
			}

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

		struct counter_t {
			int          m_calls{ };
			std::int32_t m_last_tick{ };
		};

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

		void collect_line( void* context, const char* line ) {
			auto* text = static_cast< std::string* >( context );
			*text += line;
			*text += '\n';
		}

		void count_mode_change( void* context, const mode_changed_event_t& event ) {
			auto* counter = static_cast< counter_t* >( context );
			++counter->m_calls;
			counter->m_last_tick = static_cast< std::int32_t >( event.m_mode );
		}

		// a client started here must not go online: a check of the base
		// trigger sets recorded just now makes the next one due tomorrow.
		void skip_trigger_update( const std::string& user_data ) {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( user_data ) / "triggers", error );
			write_file( user_data + "/triggers/update.json",
			            "{ \"checked_at\": " + std::to_string( unix_time( ) ) + " }\n" );
		}

		// whether a client started without install problems. Newer DXVK is on
		// by default, and next to the tests there is no bundled DXVK:
		// that one problem is expected.
		bool clean_start( const std::vector< std::string >& errors ) {
			return std::all_of( errors.begin( ), errors.end( ), []( const std::string& error ) {
				return error.rfind( "newer_dxvk: ", 0 ) == 0 &&
				       error.find( boot::bundled_dxvk_file ) != std::string::npos;
			} );
		}

		// a client on a new folder creates it and starts a store session.
		bool fresh_client_starts( const std::filesystem::path& root ) {
			namespace fs = std::filesystem;

			// on the heap: two clients don't fit the test's stack together.
			const auto        fresh  = std::make_unique< Client >( );
			const std::string folder = ( root / "data" ).u8string( );
			skip_trigger_update( folder );
			const bool ok = fresh->startup( { folder.c_str( ), false, false } ) && clean_start( fresh->errors( ) ) &&
			                fs::is_directory( root / "data" );

			// a started client has a store session; cached_response waits
			// for the queued session write to land.
			std::string     body;
			std::int64_t    fetched_at{ };
			session_stats_t session{ };
			fresh->store( ).cached_response( "flush", body, fetched_at );
			const bool in_session = fresh->store( ).session( session ) && session.m_started_at > 0 &&
			                        session.m_attempts == 0;
			fresh->shutdown( );

			return in_session && ok;
		}

		// a client starts only with a user data folder, creates it, lists
		// failed installs in p2sr_status, refuses to enable what didn't
		// install, and fires mode_changed.
		bool test_client_lifecycle( ) {
			namespace fs = std::filesystem;
			std::error_code error;

			// a folder to hold the user data.
			const TempFolder temp{ "client" };
			const fs::path   root = fs::u8path( temp.file( "client" ) );

			if( !fresh_client_starts( root ) )
				return false;

			// a user data path that is a file can't hold anything, so the
			// failure must be listed.
			fs::create_directories( root, error );
			const fs::path blocker = root / "not_a_folder";
			write_file( blocker.u8string( ), std::string( 1, '\0' ) );
			const std::string blocked = blocker.u8string( );

			// no folder at all fails; a blocked one starts and lists errors.
			Client client;

			if( client.startup( { nullptr, false, false } ) || client.started( ) )
				return false;

			if( !client.startup( { blocked.c_str( ), false, false } ) || !client.started( ) )
				return false;

			if( client.errors( ).empty( ) )
				return false;

			// the status names them.
			std::string status;
			client.print_status( &collect_line, &status );

			if( status.find( "run history unavailable" ) == std::string::npos ||
			    status.find( "frame_limiter" ) == std::string::npos )
				return false;

			// a row that didn't install takes 0 only; a value out of range is refused.
			if( client.set_feature( feature_t::frame_limiter, 1 ) ||
			    !client.set_feature( feature_t::frame_limiter, 0 ) ||
			    client.set_feature( feature_t::partner_view_fps, 1001 ) )
				return false;

			// the boards install without asking, allowed in run mode. modpacks, on by default, await approval but count
			// only while one is mounted: none is, so the run status stays allowed.
			if( !client.feature_active( feature_t::modpacks ) || !client.feature_active( feature_t::leaderboards ) ||
			    client.run_status( ) != run_status_t::allowed )
				return false;

			// a change of mode fires once.
			counter_t modes;
			client.events( ).add_listener< mode_changed_event_t >( &count_mode_change, &modes );
			client.set_mode( run_mode_t::practice );
			client.set_mode( run_mode_t::practice );

			if( modes.m_calls != 1 || modes.m_last_tick != static_cast< std::int32_t >( run_mode_t::practice ) )
				return false;

			// shutting down twice is harmless.
			client.shutdown( );
			client.shutdown( );

			return !client.started( );
		}

		// p2sr_feature lists, describes and sets rows from the client, with
		// or without the performance fixes.
		bool test_client_feature_command( ) {
			// a started client.
			const TempFolder  temp{ "client_feature" };
			const std::string folder = temp.file( "data" );
			Client            client;

			if( !client.startup( { folder.c_str( ), false, false } ) ||
			    !client.feature_available( feature_t::cm_timer ) )
				return false;

			// no name lists the rows.
			std::string list;
			client.feature_command( 1, "", "", &collect_line, &list );

			if( list.find( "cm_timer" ) == std::string::npos || list.find( "frame_queue_depth" ) == std::string::npos ||
			    list.find( "says what one does" ) == std::string::npos )
				return false;

			// a name describes that row.
			std::string one;
			client.feature_command( 2, "cm_timer", "", &collect_line, &one );

			if( one.find( feature_table[ static_cast< std::size_t >( feature_t::cm_timer ) ].m_help ) ==
			    std::string::npos )
				return false;

			// a value sets it.
			std::string set;
			client.feature_command( 3, "cm_timer", "0", &collect_line, &set );

			if( client.feature( feature_t::cm_timer ) != 0 || set.find( "cm_timer" ) == std::string::npos )
				return false;

			// out of range, not a number, an unknown row, too many words, and
			// a row whose fix didn't install: nothing changes.
			std::string refused;
			client.feature_command( 3, "cm_timer", "2", &collect_line, &refused );
			client.feature_command( 3, "cm_timer", "-1", &collect_line, &refused );
			client.feature_command( 2, "no_such_feature", "", &collect_line, &refused );
			client.feature_command( 4, "cm_timer", "1", &collect_line, &refused );
			client.feature_command( 3, "frame_limiter", "1", &collect_line, &refused );
			client.feature_command( 3, "cm_timer", "1", nullptr, nullptr );

			return client.feature( feature_t::cm_timer ) == 0 &&
			       refused.find( "usage: p2sr_feature cm_timer <0..1>" ) != std::string::npos &&
			       refused.find( "frame_limiter is unavailable" ) != std::string::npos;
		}

		// newer_dxvk: next to the tests there is no bundled DXVK, so the row stays off and switchable, p2sr_status says
		// why, and the badge stays legal. switching it later only changes the next start.
		bool test_client_newer_dxvk( ) {
			// a saved config with the row on.
			const TempFolder temp{ "client_dxvk" };
			write_file( temp.file( config_file_name ), "version = 2\nfeature_newer_dxvk = 1\n" );

			// loading the bundled DXVK fails and says which file.
			std::string problem;

			if( boot::load_bundled_dxvk( temp.path( ), problem ) ||
			    problem.find( boot::bundled_dxvk_file ) == std::string::npos )
				return false;

			// the Client's end finishes the file write.
			{
				Client client;

				if( !client.startup( { temp.path( ), false, false } ) ||
				    !settings::FeatureSettings::listed( feature_t::newer_dxvk ) )
					return false;

				// modpacks count only while one is mounted: only newer_dxvk counts here.
				if( client.feature( feature_t::newer_dxvk ) != 0 ||
				    !client.feature_available( feature_t::newer_dxvk ) ||
				    client.run_status( ) != run_status_t::allowed )
					return false;

				std::string status;
				client.print_status( &collect_line, &status );

				if( status.find( std::string{ "newer_dxvk: " } + boot::bundled_dxvk_file +
				                 " is missing from the client folder" ) == std::string::npos ||
				    status.find( "the game's own DXVK runs" ) == std::string::npos )
					return false;

				// the setting follows, the row doesn't.
				const setting_id_t setting = client.config( ).find( "feature_newer_dxvk" );
				if( !client.set_feature( feature_t::newer_dxvk, 0 ) || client.config( ).toggle( setting ) ||
				    client.feature( feature_t::newer_dxvk ) != 0 )
					return false;

				if( !client.config( ).set_toggle( setting, true ) || client.feature( feature_t::newer_dxvk ) != 0 ||
				    client.run_status( ) != run_status_t::allowed || !client.config( ).save( ) )
					return false;

				client.shutdown( );
			}

			// on is the default, so the saved file leaves it out.
			const std::string text = read_text( temp.file( settings_file_name ) );
			return text.find( "version = 3\n" ) != std::string::npos &&
			       text.find( "feature_newer_dxvk" ) == std::string::npos;
		}

		// the client's chat has no row; a saved file that still has the old switch off loads, and the chat is the
		// client's all the same.
		bool test_client_chat_always( ) {
			const TempFolder temp{ "client_chat_always" };
			skip_trigger_update( temp.path( ) );
			write_file( temp.file( config_file_name ), "version = 2\nfeature_chat_takeover = 0\n" );

			// the client starts.
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			// no row and no setting, and the chat is on.
			const bool ok = !settings::FeatureSettings::listed( feature_t::chat_takeover ) &&
			                client.config( ).find( "feature_chat_takeover" ) == invalid_setting &&
			                client.feature( feature_t::chat_takeover ) == 1 &&
			                client.feature_active( feature_t::chat_takeover );
			client.shutdown( );

			return ok;
		}

		// a tool that does nothing until the player uses it has no on/off row: an old saved switch leaves it at its
		// default, Run mode keeps the practice ones off, and p2sr_status lists every one.
		bool test_client_invoked_tools_no_row( ) {
			const TempFolder temp{ "client_invoked_tools" };
			skip_trigger_update( temp.path( ) );
			write_file( temp.file( config_file_name ), "version = 2\nfeature_noclip = 0\nfeature_trigger_editor = "
			                                           "0\nfeature_savestates = 0\nfeature_recorded_partner = 0\n" );

			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			// the client starts in Run mode.
			std::string status;
			client.print_status( &collect_line, &status );
			bool ok = client.mode( ) == run_mode_t::run;

			for( const feature_t which : { feature_t::savestates, feature_t::teleports, feature_t::noclip,
			                               feature_t::timescale, feature_t::segment_loops, feature_t::custom_ehm,
			                               feature_t::trigger_editor, feature_t::recorded_partner } ) {
				char name[ 48 ];
				std::snprintf( name, sizeof( name ), "feature_%s", feature_info( which ).m_name );
				if( !( !settings::FeatureSettings::listed( which ) &&
				       client.config( ).find( name ) == invalid_setting &&
				       client.feature( which ) == feature_info( which ).m_default && !client.feature_active( which ) &&
				       status.find( std::string( "   " ) + feature_info( which ).m_name + " " ) != std::string::npos ) )
					return false;
			}

			// the switches that change something on their own stay.
			if( !( settings::FeatureSettings::listed( feature_t::trigger_view ) &&
			       settings::FeatureSettings::listed( feature_t::route_line ) &&
			       settings::FeatureSettings::listed( feature_t::funnel_into_portals ) &&
			       settings::FeatureSettings::listed( feature_t::prevent_ehm ) &&
			       settings::FeatureSettings::listed( feature_t::pb_ghost ) ) )
				return false;
			client.shutdown( );

			return ok;
		}

		// Settings lists player choices only: what the client keeps for itself and the boards' address are off the list
		// under their new names, and Newer DXVK is on by default.
		bool test_client_settings_rows( ) {
			const TempFolder temp{ "client_settings_rows" };
			skip_trigger_update( temp.path( ) );

			// a removed row's saved value loads without a problem and
			// is kept in the file, unread.
			write_file( temp.file( config_file_name ), "version = 2\nfeature_load_progress_fps = 4\n" );

			// on the heap, so the end of the Client lands its last write.
			auto    client_owner = std::make_unique< Client >( );
			Client& client       = *client_owner;
			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			const Config& config = client.config( );
			bool          rows   = true;

			for( const char* removed : { "menu_last_chamber", "practice_last_map", "leaderboard_steam_id",
			                             "leaderboard_base_url", "feature_load_progress_fps" } )
				rows = rows && config.find( removed ) == invalid_setting;

			std::string status;
			client.print_status( &collect_line, &status );
			rows = rows && status.find( "load_progress_fps" ) == std::string::npos;

			for( const char* hidden :
			     { menu::MenuScreen::last_chamber_setting, practice::PracticeScreen::last_map_setting,
			       practice::PracticeScreen::challenge_setting, boards::Boards::steam_id_setting,
			       "leaderboards.base_url", game_options::remembered_fps_max.m_setting } ) {
				const setting_info_t* info = config.info( config.find( hidden ) );
				if( !info || settings::SettingsModel::listed( *info ) ) {
					std::printf( "  %s: %s\n", hidden, info ? "still listed" : "missing" );
					rows = false;
				}
			}

			const setting_id_t    dxvk_id = config.find( "feature_newer_dxvk" );
			const setting_info_t* dxvk    = config.info( dxvk_id );
			const bool on = default_features( )[ static_cast< std::size_t >( feature_t::newer_dxvk ) ] == 1 && dxvk &&
			                dxvk->m_default == 1.0 && config.toggle( dxvk_id );
			client.shutdown( );
			client_owner.reset( );
			const bool kept = read_text( temp.file( settings_file_name ) ).find( "feature_load_progress_fps = 4" ) !=
			                  std::string::npos;

			return rows && on && kept;
		}

		// the Client saves the settings: a change is written at the
		// next once-a-second housekeeping tick, with no save of its own, never
		// on a single frame, and what is still unsaved at shutdown lands.
		bool test_client_saves_settings( ) {
			const TempFolder temp{ "client_saves_settings" };
			skip_trigger_update( temp.path( ) );
			bool ok{ };
			{
				// a started client, and a way to give it frames.
				Client client;

				if( !client.startup( { temp.path( ), false, false } ) )
					return false;

				Config&            config  = client.config( );
				const setting_id_t setting = config.find( "console_details" );
				config.save( );
				const auto frame = [ &client ]( float seconds ) {
					client.events( ).dispatch( frame_event_t{ 1, seconds, &client.game_state( ) } );
				};

				// one frame: nothing written yet; the change is still to save.
				ok = config.set_toggle( setting, true );
				frame( 0.016f );
				if( !( config.save( ) ) )
					return false;

				// a second of frames: the tick saved it, nothing is left.
				if( !( config.set_toggle( setting, false ) && config.set_toggle( setting, true ) ) )
					return false;
				frame( 0.5f );
				frame( 0.6f );
				if( !( !config.save( ) ) )
					return false;

				// a change the tick hasn't reached goes with the shutdown.
				if( !( config.set_integer( config.find( "console_height" ), 60 ) ) )
					return false;
				client.shutdown( );
			}

			// the file has both changes.
			const std::string text = read_text( temp.file( settings_file_name ) );
			return ok && text.find( "console_details = on" ) != std::string::npos &&
			       text.find( "console_height = 60" ) != std::string::npos;
		}

		// a line settings.ini can't read is skipped, the others load, and the
		// log and p2sr_status name it, with the copy of the file kept.
		bool test_client_skipped_setting_line( ) {
			// a settings file with one bad line.
			const TempFolder temp{ "client_skipped_line" };
			skip_trigger_update( temp.path( ) );
			write_file( temp.file( settings_file_name ), "version = 3\nnot a line\nconsole_details = on\n" );
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			// the good line loaded and the bad one is reported.
			std::string status;
			client.print_status( &collect_line, &status );
			const bool ok = client.config( ).toggle( client.config( ).find( "console_details" ) ) &&
			                status.find( "settings: skipped settings.ini line 2: no '='" ) != std::string::npos &&
			                status.find( "kept as settings.ini.bad-" ) != std::string::npos;
			client.shutdown( );

			return ok;
		}

		// Console > Show client details: a Console row, off in a fresh
		// config, and the console's detail gate follows it both ways.
		bool test_client_console_details( ) {
			const TempFolder temp{ "client_console_details" };
			skip_trigger_update( temp.path( ) );
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			// the row and its setting.
			Config&               config  = client.config( );
			const setting_id_t    setting = config.find( "console_details" );
			const setting_info_t* info    = config.info( setting );
			const bool            row     = info && info->m_type == setting_type_t::toggle &&
			                 std::strcmp( info->m_section, "Console" ) == 0 && settings::SettingsModel::listed( *info );

			// the gate follows it off, on and off again.
			const bool off  = !config.toggle( setting ) && !console_details( );
			const bool on   = config.set_toggle( setting, true ) && console_details( );
			const bool back = config.set_toggle( setting, false ) && !console_details( );
			client.shutdown( );

			return row && off && on && back;
		}

		// the trigger view's switch with this config file: 1 or 0, and -1 when it can't be told.
		int trigger_view_default( const char* file ) {
			const TempFolder temp{ "client_trigger_view" };
			skip_trigger_update( temp.path( ) );

			if( file )
				write_file( temp.file( config_file_name ), file );

			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return -1;

			const Config&         config = client.config( );
			const setting_id_t    id     = config.find( "feature_trigger_view" );
			const setting_info_t* info   = config.info( id );
			const int             on     = info && info->m_default == 0.0 ? ( config.toggle( id ) ? 1 : 0 ) : -1;
			client.shutdown( );

			return on;
		}

		// the practice trigger view is off in a fresh config, and a
		// config that has it on starts it off again: it is a session row.
		bool test_client_trigger_view_default( ) {

			const bool fresh = default_features( )[ static_cast< std::size_t >( feature_t::trigger_view ) ] == 0 &&
			                   trigger_view_default( nullptr ) == 0;
			const bool kept = trigger_view_default( "version = 2\nfeature_trigger_view = 1\n" ) == 0;

			return fresh && kept;
		}

		// the client wires the challenge mode run: the timer follows cm_timer events, the map's trigger set loads and
		// splits it, a broken set is reported, and HUD, menu and settings rows come up with their documents.
		bool test_client_challenge_run( ) {
			// a user trigger set for one map and a broken one for another.
			const TempFolder temp{ "client_run" };
			std::error_code  error;
			std::filesystem::create_directories( std::filesystem::u8path( temp.file( "triggers/user" ) ), error );
			write_file(
			    temp.file( "triggers/user/sp_a1_intro3.triggers.json" ),
			    R"({ "version": 1, "name": "Test", "maps": [ "sp_a1_intro3" ], "conditions": { "categories": [ "cm" ] }, "rules": [)"
			    R"({ "name": "Start", "kind": "load", "action": "force_start" }, { "name": "Door", "kind": "entity", "target_name": "door_0", "input": "Open" } ] })" );
			write_file( temp.file( "triggers/user/sp_a1_intro4.triggers.json" ), "{ not json" );
			skip_trigger_update( temp.path( ) );

			// the client starts with the run features active.
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) || !clean_start( client.errors( ) ) )
				return false;

			for( const feature_t which : { feature_t::cm_timer, feature_t::triggers, feature_t::hud,
			                               feature_t::main_menu, feature_t::settings_screen } ) {
				if( !client.feature_active( which ) )
					return false;
			}

			// a challenge run on the good map: start, one split, stop.
			Events&      events = client.events( );
			game_state_t state{ };
			state.m_interval_per_tick = default_interval_per_tick;
			copy_text( state.m_map, "sp_a1_intro3" );
			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			events.dispatch( level_start_event_t{ "sp_a1_intro3", 100 } );
			events.dispatch( cm_timer_start_event_t{ 100 } );
			state.m_tick = 160;
			events.dispatch( frame_event_t{ 1, 1.0f / 60.0f, &state } );
			events.dispatch( entity_input_event_t{ "door_0", "prop_testchamber_door", "Open", "", 160 } );

			std::string running;
			client.print_status( &collect_line, &running );
			events.dispatch( cm_timer_stop_event_t{ 220, 120, true } );
			std::string finished;
			client.print_status( &collect_line, &finished );

			// then the map with the broken set.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro4" } );
			std::string broken;
			client.print_status( &collect_line, &broken );

			client.shutdown( );
			return running.find( "timer: running on sp_a1_intro3, 1.00, 1 splits" ) != std::string::npos &&
			       running.find( "triggers: Test for sp_a1_intro3, 2 rules" ) != std::string::npos &&
			       finished.find( "timer: finished on sp_a1_intro3, 2.00, 1 splits" ) != std::string::npos &&
			       broken.find( "sp_a1_intro4.triggers.json: " ) != std::string::npos;
		}

		// how long the client takes over a map's load.
		std::chrono::steady_clock::duration time_map_load( Client& client, const char* map ) {
			const auto start = std::chrono::steady_clock::now( );
			client.events( ).dispatch( map_loaded_event_t{ map } );

			return std::chrono::steady_clock::now( ) - start;
		}

		// one frame with the player in this coop role.
		void coop_frame( Client& client, game_state_t& state, coop_role_t role ) {
			state.m_coop_role = role;
			client.events( ).dispatch( frame_event_t{ 1, 1.0f / 60.0f, &state } );
		}

		// the load delay waits only in coop and lasts one coop session:
		// a single player load doesn't wait; a coop load waits, a level change
		// or restart keeps it, and the session's end sets it back to 0.
		bool test_client_load_delay_session( ) {
			const TempFolder temp{ "client_load_delay" };
			skip_trigger_update( temp.path( ) );

			// a started client.
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) ||
			    !client.feature_available( feature_t::load_delay ) )
				return false;

			game_state_t state{ };

			constexpr std::chrono::milliseconds wait{ 400 };

			// the bridge hears map loads: the first frame keeps the feature.
			client.events( ).set_available( event_t::map_loaded, true );

			bool ok = client.set_feature( feature_t::load_delay, 400 ) &&
			          time_map_load( client, "sp_a1_intro3" ) < wait;

			// a coop session starts: the value from before it is gone.
			coop_frame( client, state, coop_role_t::host );
			if( !( client.feature( feature_t::load_delay ) == 0 && client.set_feature( feature_t::load_delay, 400 ) &&
			       time_map_load( client, "mp_coop_doors" ) >= wait ) )
				return false;
			coop_frame( client, state, coop_role_t::host );
			if( !( time_map_load( client, "mp_coop_doors" ) >= wait &&
			       client.feature( feature_t::load_delay ) == 400 ) )
				return false;

			// the client leaves the session (disconnect, Exit to menu, the partner's return to the lobby).
			coop_frame( client, state, coop_role_t::none );
			if( !( client.feature( feature_t::load_delay ) == 0 && time_map_load( client, "mp_coop_doors" ) < wait ) )
				return false;
			client.shutdown( );

			return ok;
		}

		// one frame at this tick.
		void frame_at( Events& events, game_state_t& state, std::uint64_t& frame, std::int32_t tick ) {
			state.m_tick = tick;
			events.dispatch( frame_event_t{ ++frame, 1.0f / 60.0f, &state } );
		}

		// the map loads and its level starts at this tick.
		void load_map( Events& events, game_state_t& state, std::uint64_t& frame, const char* map, std::int32_t tick ) {
			copy_text( state.m_map, map );
			events.dispatch( map_loaded_event_t{ map } );
			events.dispatch( level_start_event_t{ map, tick } );
			frame_at( events, state, frame, tick );
		}

		// the level ends at this tick and the map is gone.
		void end_level( Events& events, game_state_t& state, std::uint64_t& frame, std::int32_t tick ) {
			frame_at( events, state, frame, tick );
			events.dispatch( level_end_event_t{ state.m_map, tick } );
			state.m_map[ 0 ] = '\0';
		}

		// whether p2sr_status shows a full game attempt running.
		bool attempt_running( const Client& client ) {
			std::string status;
			client.print_status( &collect_line, &status );

			return status.find( "fullgame: " ) != std::string::npos &&
			       status.find( ", running, " ) != std::string::npos;
		}

		// a Run mode attempt keeps the Crosshair section across its maps: per place values don't come in and the rows
		// stay locked between maps; the attempt's end at the menu frees them.
		bool test_client_crosshair_attempt( ) {
			const TempFolder temp{ "client_crosshair_attempt" };
			skip_trigger_update( temp.path( ) );
			write_file( temp.file( settings_file_name ),
			            "version = 3\nfeature_crosshair_pixels = 32\nfeature_crosshair_pixels @ sp_a1_wakeup = 48\n" );

			// a size of 32, and 48 on Wakeup.
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			Config&            config = client.config( );
			const setting_id_t scale  = config.find( "feature_crosshair_pixels" );
			bool               ok     = config.integer( scale ) == 32 && config.variant_count( scale ) == 1 &&
			          client.feature( feature_t::crosshair_pixels ) == 32;

			Events&      events = client.events( );
			game_state_t state{ };
			state.m_interval_per_tick = default_interval_per_tick;
			std::uint64_t frame{ };

			// the attempt starts on its first map and changes to Wakeup.
			load_map( events, state, frame, "sp_a1_intro1", 100 );
			events.dispatch( entity_input_event_t{ "camera_intro", "logic_relay", "TeleportToView", "", 200 } );
			frame_at( events, state, frame, 260 );
			if( !( attempt_running( client ) && client.feature( feature_t::crosshair_pixels ) == 32 ) )
				return false;
			end_level( events, state, frame, 300 );
			if( !( !client.set_feature( feature_t::crosshair_pixels, 0 ) ) )
				return false;
			load_map( events, state, frame, "sp_a1_wakeup", 400 );
			if( !( attempt_running( client ) && client.feature( feature_t::crosshair_pixels ) == 32 &&
			       !client.set_feature( feature_t::crosshair_pixels, 0 ) ) )
				return false;

			// left to the menu, still in the attempt; coming back to its first
			// map ends it as a reset, and the rows are free after that map.
			end_level( events, state, frame, 500 );
			if( !( attempt_running( client ) && client.feature( feature_t::crosshair_pixels ) == 32 &&
			       !client.set_feature( feature_t::crosshair_pixels, 0 ) ) )
				return false;
			load_map( events, state, frame, "sp_a1_intro1", 600 );
			if( attempt_running( client ) )
				return false;
			end_level( events, state, frame, 700 );
			if( !( client.set_feature( feature_t::crosshair_pixels, 0 ) && config.set_integer( scale, 32 ) ) )
				return false;

			// outside an attempt Wakeup's value comes in.
			load_map( events, state, frame, "sp_a1_wakeup", 800 );
			if( !( client.feature( feature_t::crosshair_pixels ) == 48 ) )
				return false;
			end_level( events, state, frame, 900 );
			if( !( client.feature( feature_t::crosshair_pixels ) == 32 ) )
				return false;
			client.shutdown( );

			return ok;
		}

		bool same_values( const std::vector< boot::argument_t >& arguments,
		                  const std::vector< std::string >&      expected ) {
			if( arguments.size( ) != expected.size( ) )
				return false;

			for( std::size_t index = 0; index < expected.size( ); ++index )
				if( arguments[ index ].m_value != expected[ index ] )
					return false;

			return true;
		}

		// the boot step splits its command line the way the MSVC runtime does,
		// including the backslash and quote rules.
		bool test_boot_split( ) {
			// quoted paths and arguments.
			if( !same_values(
			        boot::split_command_line(
			            R"("C:\Client Folder\p2sr.exe" "D:\Steam Library\steamapps\common\Portal 2\portal2.exe" -game portal2 +map "sp a")" ),
			        { R"(C:\Client Folder\p2sr.exe)", R"(D:\Steam Library\steamapps\common\Portal 2\portal2.exe)",
			          "-game", "portal2", "+map", "sp a" } ) )
				return false;

			// 2n + 1 backslashes give a literal quote, 2n toggle quoting, and ""
			// inside quotes is a literal quote.
			if( !same_values( boot::split_command_line( R"(p2sr a\\\"b "c\\" d""e "f""g" h\i)" ),
			                  { "p2sr", R"(a\"b)", R"(c\)", "de", R"(f"g)", R"(h\i)" } ) )
				return false;

			// the program name ends at its closing quote and keeps its backslashes.
			if( !same_values( boot::split_command_line( R"(  "C:\a\"   x)" ), { R"(C:\a\)", "x" } ) )
				return false;

			// each argument knows where it sits in the line.
			const std::vector< boot::argument_t > arguments = boot::split_arguments( R"(-w  640 "-h")" );
			return same_values( arguments, { "-w", "640", "-h" } ) && arguments[ 1 ].m_begin == 4 &&
			       arguments[ 2 ].m_end == 12;
		}

		// the game comes from Steam's %command%; without it every argument is
		// the game's and nothing else is dropped or reordered.
		bool test_boot_parse_launch( ) {
			// Steam's command line: the game, then its arguments.
			boot::launch_t launch = boot::parse_launch(
			    R"("C:\Client\p2sr.exe" "D:\Steam Library\steamapps\common\Portal 2\portal2.exe" -game portal2 -steam)" );
			if( launch.m_game_executable != R"(D:\Steam Library\steamapps\common\Portal 2\portal2.exe)" ||
			    launch.m_game_arguments != "-game portal2 -steam" )
				return false;

			launch = boot::parse_launch( R"(C:\c\p2sr.exe D:\P2\PORTAL2.EXE -novid)" );
			if( launch.m_game_executable != R"(D:\P2\PORTAL2.EXE)" || launch.m_game_arguments != "-novid" )
				return false;

			// started directly: arguments pass through exactly as written.
			launch = boot::parse_launch( "\"C:\\c\\p2sr.exe\"   -windowed  +map \"sp_a1 intro\" \t" );
			if( !launch.m_game_executable.empty( ) || launch.m_game_arguments != "-windowed  +map \"sp_a1 intro\"" )
				return false;

			// only portal2.exe counts as the game, and a line may have no arguments.
			launch = boot::parse_launch( R"("C:\c\p2sr.exe" "C:\other\portal2.exe.bak" -x)" );
			if( !launch.m_game_executable.empty( ) || launch.m_game_arguments != R"("C:\other\portal2.exe.bak" -x)" )
				return false;

			launch = boot::parse_launch( "C:\\c\\p2sr.exe   " );
			if( !launch.m_game_executable.empty( ) || !launch.m_game_arguments.empty( ) )
				return false;

			launch = boot::parse_launch( R"("C:\c\p2sr.exe" "D:\P2\portal2.exe")" );
			if( launch.m_game_executable != R"(D:\P2\portal2.exe)" || !launch.m_game_arguments.empty( ) )
				return false;

			return boot::is_game_executable( "D:/P2/Portal2.exe" ) && !boot::is_game_executable( "portal2.exe.old" ) &&
			       !boot::is_game_executable( "xportal2.exe" ) && folder_of( R"(D:\P 2\portal2.exe)" ) == R"(D:\P 2)" &&
			       folder_of( "portal2.exe" ).empty( );
		}

		// the client's switches in the game's argv, in any case; a value is
		// the next argument unless that is missing or another switch.
		bool test_boot_launch_options( ) {
			// every switch, some with a value.
			boot::launch_options_t options = boot::parse_launch_options(
			    { "portal2.exe", "-game", "portal2", "-p2sr_data", "D:/p2sr data", "-P2SR_Safe", "-p2sr_test",
			      "C:/tests/smoke.cfg", "-p2sr_ui_test", "-P2SR_No_Focus_Sleep", "+map", "sp_a1_intro1" } );
			if( !options.m_safe || !options.m_ui_test || !options.m_no_focus_sleep ||
			    options.m_data != "D:/p2sr data" || options.m_test_script != "C:/tests/smoke.cfg" )
				return false;

			options = boot::parse_launch_options(
			    { "portal2.exe", "-p2sr_data", "-novid", "-p2sr_test", "", "-p2sr_safety" } );
			if( !options.m_data.empty( ) || !options.m_test_script.empty( ) || options.m_safe || options.m_ui_test ||
			    options.m_no_focus_sleep )
				return false;

			options = boot::parse_launch_options( { "portal2.exe", "-p2sr_test" } );
			return options.m_test_script.empty( ) && boot::parse_launch_options( { } ).m_data.empty( );
		}

		// -novid, -nomenuvid and -vulkan are added once, in front of the user's arguments,
		// unless already set in any case.
		bool test_boot_game_command_line( ) {
			// the switches go in front, unless they are there already.
			const std::string executable = R"(D:\P 2\portal2.exe)";
			if( boot::game_command_line( executable, "-game portal2" ) !=
			    R"("D:\P 2\portal2.exe" -novid -nomenuvid -vulkan -game portal2)" )
				return false;

			if( boot::game_command_line( executable, "-VULKAN -w 640" ) !=
			    R"("D:\P 2\portal2.exe" -novid -nomenuvid -VULKAN -w 640)" )
				return false;

			if( boot::game_command_line( executable, "-vulkan -NoVid -NOMENUVID" ) !=
			    R"("D:\P 2\portal2.exe" -vulkan -NoVid -NOMENUVID)" )
				return false;

			if( boot::game_command_line( executable, "" ) != R"("D:\P 2\portal2.exe" -novid -nomenuvid -vulkan)" )
				return false;

			// a quoted value that merely contains a switch doesn't count.
			if( boot::with_default_switches( R"(+echo "-vulkan x")" ) !=
			    R"(-novid -nomenuvid -vulkan +echo "-vulkan x")" )
				return false;

			if( !boot::has_switch( "-w 640 -NOVID", "-novid" ) || boot::has_switch( "-novidx", "-novid" ) )
				return false;

			// the game splits its new command line back into its own path and the arguments.
			return same_values( boot::split_command_line( boot::game_command_line( executable, "+map \"sp a\"" ) ),
			                    { executable, "-novid", "-nomenuvid", "-vulkan", "+map", "sp a" } );
		}

		// the shortcuts start p2sr.exe without portal2.exe (the safe mode one
		// with -p2sr_safe): the game is found through Steam and still gets -vulkan.
		bool test_boot_direct_start( ) {
			// started with no arguments.
			const std::string executable = R"(D:\P 2\portal2.exe)";
			boot::launch_t launch = boot::parse_launch( R"("C:\Users\a\AppData\Local\Programs\P2SR Client\p2sr.exe")" );
			if( !launch.m_game_executable.empty( ) || !launch.m_game_arguments.empty( ) )
				return false;

			if( boot::game_command_line( executable, launch.m_game_arguments ) !=
			    R"("D:\P 2\portal2.exe" -novid -nomenuvid -vulkan)" )
				return false;

			// started in safe mode.
			launch = boot::parse_launch( R"("C:\P2SR Client\p2sr.exe" -p2sr_safe)" );
			if( !launch.m_game_executable.empty( ) || launch.m_game_arguments != "-p2sr_safe" )
				return false;

			return boot::game_command_line( executable, launch.m_game_arguments ) ==
			       R"("D:\P 2\portal2.exe" -novid -nomenuvid -vulkan -p2sr_safe)";
		}

		// Linux: the desktop entries run p2sr with no game, so the start script
		// goes in front; %command% keeps its tools, and the switches follow the game.
		bool test_boot_linux_command( ) {
			// with no game, the script goes before the client's switches.
			std::vector< std::string > command{ };
			if( boot::linux_game_index( command ) != 0 )
				return false;

			command = { "-p2sr_safe" };
			if( boot::linux_game_index( command ) != 1 )
				return false;

			command.insert( command.begin( ), "/s/Portal 2/portal2.sh" );
			boot::add_default_switches( command, 0 );

			if( command != std::vector< std::string >{ "/s/Portal 2/portal2.sh", "-novid", "-nomenuvid", "-vulkan",
			                                           "-p2sr_safe" } )
				return false;

			// with Steam's runtime in front, the game is third.
			command = { "/steam/runtime/run", "--", "/s/Portal 2/portal2.sh", "-game", "portal2", "-VULKAN" };
			if( boot::linux_game_index( command ) != 2 )
				return false;

			boot::add_default_switches( command, 2 );

			if( command != std::vector< std::string >{ "/steam/runtime/run", "--", "/s/Portal 2/portal2.sh", "-novid",
			                                           "-nomenuvid", "-game", "portal2", "-VULKAN" } )
				return false;

			// a command without the game: the switches go after its last argument.
			command = { "/tools/wrapper", "x" };
			return boot::linux_game_index( command ) == 1;
		}

		// Steam's library list in the current format (path keys) and the old one
		// (numbered keys), and the game's folder from its app manifest.
		bool test_boot_steam_files( ) {
			// the current format, with a repeated library.
			const char*                      current = R"("libraryfolders"
{
	"0"
	{
		"path"		"C:\\Program Files (x86)\\Steam"
		"label"		""
		"apps"
		{
			"228980"		"1"
		}
	}
	// a comment
	"1"
	{
		"path"		"D:\\SteamLibrary"
		"apps"
		{
			"620"		"12345"
		}
	}
	"2"
	{
		"path"		"D:\\SteamLibrary"
	}
}
)";
			const std::vector< std::string > folders = boot::steam_library_folders( current );
			if( folders.size( ) != 2 || folders[ 0 ] != R"(C:\Program Files (x86)\Steam)" ||
			    folders[ 1 ] != R"(D:\SteamLibrary)" )
				return false;

			// the old numbered format.
			const char*                      old         = R"("LibraryFolders"
{
	"TimeNextStatsReport"		"1234"
	"ContentStatsID"		"-1"
	"1"		"E:\\Games\\Steam"
}
)";
			const std::vector< std::string > old_folders = boot::steam_library_folders( old );
			if( old_folders.size( ) != 1 || old_folders[ 0 ] != R"(E:\Games\Steam)" ||
			    !boot::steam_library_folders( "" ).empty( ) )
				return false;

			// the manifest: the folder name outside any inner block.
			const char* manifest = R"("AppState"
{
	"appid"		"620"
	"name"		"Portal 2"
	"UserConfig"
	{
		"installdir"		"wrong"
	}
	"installdir"		"Portal 2"
}
)";

			return boot::steam_install_dir( manifest ) == "Portal 2" &&
			       boot::steam_install_dir( R"("AppState" { "appid" "620" })" ).empty( );
		}

		// the GetModuleFileName replacement truncates and terminates like the API.
		bool test_boot_module_path( ) {
			// a path that fits.
			char       buffer[ 8 ]{ };
			bool       truncated{ };
			const char path[] = "abcdef";

			if( boot::copy_module_path( path, 6, buffer, 8, truncated ) != 6 || truncated ||
			    std::strcmp( buffer, "abcdef" ) != 0 )
				return false;

			// one byte short, and no room at all.
			if( boot::copy_module_path( path, 6, buffer, 6, truncated ) != 6 || !truncated ||
			    std::strcmp( buffer, "abcde" ) != 0 )
				return false;

			if( boot::copy_module_path( path, 6, buffer, 0, truncated ) != 0 || !truncated )
				return false;

			// wide text behaves the same.
			wchar_t wide[ 4 ]{ };
			return boot::copy_module_path( L"wxyz", 4, wide, 4, truncated ) == 4 && truncated &&
			       std::wcscmp( wide, L"wxy" ) == 0 && boot::copy_module_path( L"wx", 2, wide, 4, truncated ) == 2 &&
			       !truncated && std::wcscmp( wide, L"wx" ) == 0;
		}

		bool test_test_script( ) {
			// a script with each kind of step and some comments.
			std::vector< test_step_t > steps;
			std::string                error;
			const std::string          script = "// a comment\n"
			                                    "sv_cheats 1   // trailing comment\n"
			                                    "\n"
			                                    "map sp_a1_intro1\n"
			                                    "p2sr_wait_event level_start 30\n"
			                                    "p2sr_wait 10\n"
			                                    "p2sr_expect_state map sp_a1_intro1\n"
			                                    "p2sr_status\n"
			                                    "p2sr_pass\n";
			const bool                 parsed = parse_test_script( script, steps, error ) && steps.size( ) == 7 &&
			                    steps[ 0 ].m_kind == test_step_kind_t::command && steps[ 0 ].m_text == "sv_cheats 1" &&
			                    steps[ 2 ].m_kind == test_step_kind_t::wait_event &&
			                    steps[ 2 ].m_text == "level_start" && steps[ 2 ].m_seconds == 30.0f &&
			                    steps[ 2 ].m_line == 5 && steps[ 3 ].m_number == 10 &&
			                    steps[ 4 ].m_value == "sp_a1_intro1" &&
			                    steps[ 5 ].m_kind == test_step_kind_t::command &&
			                    steps[ 6 ].m_kind == test_step_kind_t::pass;

			// bad lines are refused with a reason.
			const auto refused = [ & ]( const char* text, const char* expected ) {
				return !parse_test_script( text, steps, error ) && error.find( expected ) != std::string::npos;
			};

			return parsed && refused( "p2sr_wait_event no_such_event", "unknown event" ) &&
			       refused( "p2sr_wait ten", "frames" ) && refused( "p2sr_waitt 10", "unknown test command" ) &&
			       refused( "x\np2sr_expect_state health 100", "line 2" ) &&
			       refused( "p2sr_wait_event frame -1", "positive" ) && refused( "p2sr_wait_seconds 0", "positive" ) &&
			       parse_test_script( "p2sr_wait_seconds 1.5", steps, error ) && steps.size( ) == 1 &&
			       steps[ 0 ].m_kind == test_step_kind_t::wait_seconds && steps[ 0 ].m_seconds == 1.5f;
		}

		std::vector< std::string > g_test_commands;
		std::vector< std::string > g_test_log;

		bool record_command( const char* command ) {
			g_test_commands.emplace_back( command );
			return true;
		}

		void record_log( const char* line ) {
			g_test_log.emplace_back( line );
		}

		bool test_test_mode_run( ) {
			g_test_commands.clear( );
			g_test_log.clear( );

			// a script that loads a map, waits and checks it.
			Events       events;
			TestMode     test;
			game_state_t state{ };

			if( !test.install_text(
			        events,
			        "map sp_a1_intro1\np2sr_wait_event level_start\np2sr_wait 2\np2sr_expect_state map sp_a1_intro1\n",
			        &record_log, &record_command ) )
				return false;

			// it stops at the wait.
			const frame_event_t frame{ 1, 0.0f, &state };
			events.dispatch( frame );  // cl_mouseenable 0
			events.dispatch( frame );  // map
			events.dispatch( frame );  // waits for level_start
			events.dispatch( frame );
			const bool waiting = !test.finished( ) && g_test_commands.size( ) == 2;

			// the level starts, and the script runs to its end.
			std::snprintf( state.m_map, sizeof( state.m_map ), "sp_a1_intro1" );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 5 } );

			for( int index = 0; index < 5; ++index )
				events.dispatch( frame );

			const bool passed = test.finished( ) && test.passed( ) &&
			                    g_test_commands ==
			                        std::vector< std::string >{ "cl_mouseenable 0", "map sp_a1_intro1", "quit" } &&
			                    !g_test_log.empty( ) && g_test_log.back( ) == "[p2sr] test PASS";
			test.remove( );

			return waiting && passed && events.listener_count( event_t::frame ) == 0;
		}

		// events that come together in one frame each satisfy their wait, and a
		// wait takes one firing: a second wait for the same event waits again.
		bool test_test_mode_same_frame( ) {
			g_test_commands.clear( );
			g_test_log.clear( );

			// two waits, then a third for an event already taken.
			Events       events;
			TestMode     test;
			game_state_t state{ };

			if( !test.install_text( events,
			                        "map sp_a1_intro1\np2sr_wait_event map_loaded\np2sr_wait_event "
			                        "level_start\np2sr_wait_event level_start 0.05\n",
			                        &record_log, &record_command ) )
				return false;

			// both events arrive before the next frame.
			const frame_event_t frame{ 1, 0.0f, &state };
			events.dispatch( frame );  // cl_mouseenable 0
			events.dispatch( frame );  // map
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 5 } );
			events.dispatch( frame );  // both waits pass, the third starts
			const bool both = !test.finished( ) && g_test_log.size( ) >= 2 &&
			                  g_test_log[ g_test_log.size( ) - 1 ] == "[p2sr] test: saw level_start" &&
			                  g_test_log[ g_test_log.size( ) - 2 ] == "[p2sr] test: saw map_loaded";

			// the third wait times out.
			std::this_thread::sleep_for( std::chrono::milliseconds{ 80 } );
			events.dispatch( frame );
			const bool consumed = test.finished( ) && !test.passed( ) &&
			                      g_test_log.back( ).find( "didn't fire" ) != std::string::npos;
			test.remove( );

			return both && consumed;
		}

		// a state that doesn't match.
		bool fails_wrong_map( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			g_test_log.clear( );
			TestMode wrong_map;
			wrong_map.install_text( events, "p2sr_expect_state map sp_a2_bts1\n", &record_log, &record_command );

			for( int index = 0; index < 3; ++index )
				events.dispatch( frame );

			const bool mismatch = wrong_map.finished( ) && !wrong_map.passed( ) &&
			                      g_test_log.back( ).find( "expected \"sp_a2_bts1\"" ) != std::string::npos;
			wrong_map.remove( );

			return mismatch;
		}

		// demo playback, off in this state.
		bool fails_demo_playback( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			TestMode playback;
			playback.install_text( events, "p2sr_expect_state demo_playback 0\np2sr_expect_state demo_playback 1\n",
			                       &record_log, &record_command );

			for( int index = 0; index < 3; ++index )
				events.dispatch( frame );

			const bool playback_checked = playback.finished( ) && !playback.passed( ) &&
			                              g_test_log.back( ).find( "demo_playback is \"0\"" ) != std::string::npos;
			playback.remove( );

			return playback_checked;
		}

		// a coop guest whose partner isn't seen yet.
		bool fails_unseen_partner( Events& events ) {
			game_state_t guest_state{ };
			guest_state.m_coop_role = coop_role_t::guest;
			const frame_event_t guest_frame{ 1, 0.0f, &guest_state };
			TestMode            coop;
			coop.install_text(
			    events, "p2sr_expect_state coop_role guest\np2sr_expect_state partner 0\np2sr_expect_state partner 1\n",
			    &record_log, &record_command );

			for( int index = 0; index < 4; ++index )
				events.dispatch( guest_frame );

			const bool coop_checked = coop.finished( ) && !coop.passed( ) &&
			                          g_test_log.back( ).find( "partner is \"0\"" ) != std::string::npos;
			coop.remove( );

			return coop_checked;
		}

		// an event that never comes, with a short limit.
		bool fails_on_timeout( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			TestMode never;
			never.install_text( events, "p2sr_wait_event cm_flags 0.05\n", &record_log, &record_command );
			events.dispatch( frame );
			events.dispatch( frame );
			std::this_thread::sleep_for( std::chrono::milliseconds{ 80 } );
			events.dispatch( frame );
			const bool timeout = never.finished( ) && !never.passed( ) &&
			                     g_test_log.back( ).find( "didn't fire" ) != std::string::npos;
			never.remove( );

			return timeout;
		}

		// a script's own failure.
		bool fails_on_request( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			TestMode failing;
			failing.install_text( events, "p2sr_fail checked by hand\n", &record_log, &record_command );
			events.dispatch( frame );
			events.dispatch( frame );
			const bool explicit_fail = failing.finished( ) &&
			                           g_test_log.back( ).find( "checked by hand" ) != std::string::npos;
			failing.remove( );

			return explicit_fail;
		}

		// an engine that refuses commands.
		bool fails_without_engine( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			TestMode no_engine;
			no_engine.install_text( events, "map x\n", &record_log, []( const char* ) { return false; } );
			events.dispatch( frame );
			const bool engine = no_engine.finished( ) && !no_engine.passed( );
			no_engine.remove( );

			return engine;
		}

		// a script that can't be read.
		bool fails_missing_script( Events& events ) {
			TestMode   bad;
			const bool unreadable = !bad.install( events, "no/such/script.cfg", &record_log, &record_command ) &&
			                        g_test_log.back( ).find( "can't read" ) != std::string::npos;

			return unreadable;
		}

		// a full frame listener table: the test fails at once instead of waiting for frames it never sees.
		bool fails_without_listener_room( ) {
			Events full;
			int    contexts[ Events::max_listeners ]{ };

			for( int& context : contexts )
				full.add_listener< frame_event_t >( []( void*, const frame_event_t& ) {}, &context );

			TestMode   crowded;
			const bool no_room = !crowded.install_text( full, "p2sr_wait 1\n", &record_log, &record_command ) &&
			                     g_test_log.back( ) == "[p2sr] test FAIL: no room for the test's event listeners" &&
			                     full.listener_count( event_t::frame ) == Events::max_listeners &&
			                     full.listener_count( event_t::map_loaded ) == 0;

			return no_room;
		}

		bool test_test_mode_failures( ) {
			Events events;

			// each way a script fails, one after the other on the same events.
			if( !fails_wrong_map( events ) || !fails_demo_playback( events ) || !fails_unseen_partner( events ) )
				return false;

			if( !fails_on_timeout( events ) || !fails_on_request( events ) || !fails_without_engine( events ) )
				return false;

			return fails_missing_script( events ) && fails_without_listener_room( );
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
			       !parse_decimal( "1.5x", value );
		}

		// the numbers read and write '.' in any locale: the game may switch
		// the C library to one with a ',' decimal point.
		bool test_parse_whole( ) {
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
			if( !numbers_round_trip( ) || !test_parse_whole( ) )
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
			bool              ok = write_file( path, "hello" ) && read_file( path, text ) && text == "hello" &&
			          write_file( path, "bye" ) && read_text( path ) == "bye" &&
			          !fs::exists( fs::u8path( path + ".tmp" ), error );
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

			return ok;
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
			bool         ok = summary.m_frames == 1000 && about( summary.m_average_fps, 1000.0 * 1000.0 / 1180.0 ) &&
			          about( summary.m_low_1_fps, 1000.0 * 10.0 / 190.0 ) && about( summary.m_low_01_fps, 10.0 ) &&
			          about( summary.m_frame_sd_ms, sd );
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

			return ok && percentile( { }, 0.5 ) == 0.0 && percentile( { 1.0, 2.0, 3.0, 4.0 }, 0.5 ) == 2.0 &&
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
			bool                  ok = none && shown != 0 && summary.m_frames == 2 && summary.m_latency_frames == 1 &&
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

			return ok &&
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
			bool              ok      = on && count == 2 && readings[ 0 ].m_kind == latency_kind_t::to_present &&
			          readings[ 1 ].m_kind == latency_kind_t::to_screen &&
			          std::fabs( readings[ 0 ].m_ms - present ) < 0.5 && readings[ 0 ].m_ms >= 1.0f &&
			          readings[ 1 ].m_ms >= readings[ 0 ].m_ms + 1.0f &&
			          metrics->take_latencies( readings, FrameMetrics::live_readings ) == 0 && metrics->count( ) == 0;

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

			return ok && !metrics->collecting( ) &&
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
			using add_t   = int ( * )( void*, int );
			using drop_t  = void ( * )( void*, int );
			using total_t = int ( * )( void* );
			using empty_t = bool ( * )( void* );

			// callbacks to members of a member and behind an accessor.
			callback_outer_t outer{ };
			const add_t      add     = member_callback< &callback_outer_t::m_inner, &callback_inner_t::add >;
			const drop_t     drop    = member_callback< &callback_outer_t::m_inner, &callback_inner_t::add >;
			const total_t    total   = member_callback< &callback_outer_t::m_inner, &callback_inner_t::total >;
			const total_t    through = member_callback< &callback_outer_t::inner, &callback_inner_t::total >;

			// each call reaches the same object.
			const empty_t empty = member_callback< &callback_outer_t::empty >;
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
				else {
					std::this_thread::yield( );
				}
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
		    { "frame_metrics", test_metrics },
		    { "frame_metrics_dormant", test_metrics_dormant },
		    { "frame_metrics_latency", test_metrics_latency },
		    { "frame_metrics_live", test_metrics_live },
		    { "frame_summary", test_frame_summary },
		    { "text copy", test_text_copy },
		    { "text helpers", test_text_helpers },
		    { "text numbers", test_text_numbers },
		    { "test script", test_test_script },
		    { "test mode run", test_test_mode_run },
		    { "test mode same frame", test_test_mode_same_frame },
		    { "test mode failures", test_test_mode_failures },
		    { "version", test_version },
		    { "member_callback", test_member_callback },
		    { "feature_table", test_feature_table },
		    { "run_status", test_run_status },
		    { "run_minimum", test_run_minimum },
		    { "event_dispatch", test_event_dispatch },
		    { "client_lifecycle", test_client_lifecycle },
		    { "client_feature_command", test_client_feature_command },
		    { "client_newer_dxvk", test_client_newer_dxvk },
		    { "client_chat_always", test_client_chat_always },
		    { "client_invoked_tools_no_row", test_client_invoked_tools_no_row },
		    { "client_settings_rows", test_client_settings_rows },
		    { "client_console_details", test_client_console_details },
		    { "client_saves_settings", test_client_saves_settings },
		    { "client_skipped_setting_line", test_client_skipped_setting_line },
		    { "client_trigger_view_default", test_client_trigger_view_default },
		    { "client_challenge_run", test_client_challenge_run },
		    { "client_crosshair_attempt", test_client_crosshair_attempt },
		    { "client_load_delay_session", test_client_load_delay_session },
		    { "boot_split", test_boot_split },
		    { "boot_parse_launch", test_boot_parse_launch },
		    { "boot_launch_options", test_boot_launch_options },
		    { "boot_game_command_line", test_boot_game_command_line },
		    { "boot_direct_start", test_boot_direct_start },
		    { "boot_linux_command", test_boot_linux_command },
		    { "boot_steam_files", test_boot_steam_files },
		    { "boot_module_path", test_boot_module_path },
		    { "hex text", test_hex_text },
		};
	}

	test_table_t core_tests( ) noexcept {
		return make_table( tests );
	}
}
