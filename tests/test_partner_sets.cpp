#include "partner_sets/partner_sets.h"

#include "callback.h"
#include "fake_game/test_client.h"
#include "private_member.h"
#include "recorded_partner/run_demo.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <thread>
#include <vector>

// two loads of the same hub, downloaded together and played one after the other.
namespace p2sr::tests {
	using partner_sets::PartnerSets;

	namespace {
		// the shipped list, for a shorter one in its place.
		partner_sets::list_t PartnerSets::* g_list{ };
	}

	template struct private_member_t< g_list, &PartnerSets::m_list >;

	namespace {
		using namespace partner_sets;
		using namespace std::chrono_literals;
		constexpr const char* hub{ "mp_coop_lobby_3" };

		struct web_t {
			std::thread::id                      m_caller{ std::this_thread::get_id( ) };
			std::map< std::string, std::string > m_files;
			std::atomic_int                      m_requests{ };
			std::atomic_bool                     m_on_caller{ };
			std::atomic_bool                     m_stall{ };
			std::string                          m_stalled;  // the only file that does; empty: all of them

			os::http_response_t get( const os::http_request_t& request ) {
				if( std::this_thread::get_id( ) == m_caller )
					m_on_caller = true;

				++m_requests;
				os::http_response_t response{ };
				const auto          found = m_files.find( run_demos::url_file_name( request.m_url ) );
				if( found == m_files.end( ) ) {
					response.m_status = os::http_status_t::http_error;
					response.m_code   = 404;
					return response;
				}

				if( found->second.empty( ) )
					return response;

				const auto& bytes = found->second;
				request.m_progress( request.m_progress_context, 1, bytes.size( ) );
				const auto end    = std::chrono::steady_clock::now( ) + 5s;
				const bool stalls = m_stalled.empty( ) || found->first == m_stalled;
				while( stalls && m_stall && !request.m_cancel->load( ) && std::chrono::steady_clock::now( ) < end ) {
					request.m_progress( request.m_progress_context, 1, bytes.size( ) );
					std::this_thread::sleep_for( 1ms );
				}

				if( request.m_cancel->load( ) )
					response.m_status = os::http_status_t::cancelled;
				else if( request.m_sink( request.m_sink_context, bytes.data( ), bytes.size( ) ) )
					response.m_status = os::http_status_t::ok;

				return response;
			}
		};

		list_t hub_list( web_t& web ) {
			list_t list;

			download_t download{ };
			download.m_bytes    = 12345;
			download.m_run.m_id = "run1";
			download.m_run.m_runners.resize( 2 );
			download.m_run.m_runners.front( ).m_name = "Atlas";
			for( int visit : { 5, 6 } ) {
				segment_t segment{ };
				segment.m_map                   = hub;
				segment.m_visit                 = visit;
				segment.m_run_id                = download.m_run.m_id;
				segment.m_blue                  = "blue" + std::to_string( visit ) + ".dem";
				segment.m_orange                = "orange" + std::to_string( visit ) + ".dem";
				segment.m_ticks                 = visit * 2;
				web.m_files[ segment.m_blue ]   = robot_demo( 0, visit * 100, hub );
				web.m_files[ segment.m_orange ] = robot_demo( 1, visit * 100, hub );
				list.m_segments.push_back( segment );
			}

			web.m_files[ "unused.dem" ] = robot_demo( 0, 100, hub );
			for( const auto& file : web.m_files )
				download.m_run.m_comment += "https://www.dropbox.com/s/demo/" + file.first + "\n";

			list.m_downloads.push_back( download );
			return list;
		}

		// a second run in the set, for the level after the hub.
		segment_t add_doors( list_t& list, web_t& web ) {
			download_t download{ };
			download.m_bytes         = 500;
			download.m_run.m_id      = "run2";
			download.m_run.m_comment = "https://www.dropbox.com/s/demo/b.dem https://www.dropbox.com/s/demo/o.dem";
			list.m_downloads.push_back( download );

			segment_t doors{ };
			doors.m_map    = "mp_coop_doors";
			doors.m_run_id = download.m_run.m_id;
			doors.m_blue   = "b.dem";
			doors.m_orange = "o.dem";
			list.m_segments.push_back( doors );
			web.m_files[ doors.m_blue ]   = robot_demo( 0, 700, doors.m_map.c_str( ) );
			web.m_files[ doors.m_orange ] = robot_demo( 1, 700, doors.m_map.c_str( ) );

			return doors;
		}

		template < typename condition_t >
		bool until( condition_t done ) {
			const auto end = std::chrono::steady_clock::now( ) + 5s;
			while( !done( ) ) {
				if( std::chrono::steady_clock::now( ) >= end )
					return false;

				std::this_thread::sleep_for( 1ms );
			}

			return true;
		}

		bool idle( const PartnerSets& sets ) {
			return until( [ &sets ] { return sets.state( ).m_phase == phase_t::idle; } );
		}

		// a client whose demos come from the fake web.
		struct sets_rig_t {
			explicit sets_rig_t( const char* name ) : m_folder( name ) {
				m_client.set_user_data( m_folder.path( ) );
				m_sets.set_transport( member_callback< &web_t::get >, &m_web );
			}

			// with this list, until it knows which of its demos are there.
			bool start( const list_t& list ) {
				m_client.stop( );
				m_sets.*g_list = list;

				return m_client.start< PartnerSets >( ) && idle( m_sets );
			}

			TempFolder   m_folder;
			web_t        m_web;
			TestClient   m_client;
			PartnerSets& m_sets{ m_client.get< PartnerSets >( ) };
		};

		bool plays_hub( PartnerSets& sets ) {
			if( !sets.read_ahead( hub, 5 ) || !until( [ &sets ] { return sets.level( hub, 6 ).m_ready; } ) )
				return false;

			recorded_partner::replay_demo_t blue, orange;
			for( int visit : { 5, 6 } ) {
				if( !sets.take( hub, visit, blue, orange ) || sets.take( hub, visit, blue, orange ) ||
				    blue.m_robot != robot_t::blue || orange.m_robot != robot_t::orange ||
				    blue.m_last_server != visit * 100 + 10 || orange.m_last_server != blue.m_last_server )
					return false;
			}

			return sets.read_ahead( hub, 6 ) && until( [ &sets ] { return sets.level( hub, 6 ).m_ready; } );
		}

		bool test_set( ) {
			sets_rig_t rig{ "partner_sets" };
			auto&      sets = rig.m_sets;
			auto&      web  = rig.m_web;
			auto       list = hub_list( web );
			if( !put_file( rig.m_folder.file( "run_demos/run1/unused.dem" ), "watched" ) ||
			    !put_file( rig.m_folder.file( "partner_sets/run1/mine.dem" ), "mine" ) ||
			    !rig.start( list ) )
				return false;

			const auto before = sets.state( );
			const auto level  = sets.level( hub, 5 );
			if( before.m_runs != 1 || before.m_bytes != 12345 || before.m_levels != 2 || !level.m_segment ||
			    level.m_segment->m_ticks != 10 || !level.m_run || level.m_run->m_runners.front( ).m_name != "Atlas" ||
			    sets.level( hub, 4 ).m_segment || sets.read_ahead( hub, 5 ) )
				return false;

			if( !sets.download( ) || !idle( sets ) || sets.state( ).m_downloaded != 2 || web.m_requests != 5 ||
			    web.m_on_caller || !plays_hub( sets ) )
				return false;

			// a fresh start uses both pairs without fetching the run again.
			if( !rig.start( list ) || sets.download( ) || sets.state( ).m_bytes ||
			    sets.state( ).m_downloaded != 2 || !plays_hub( sets ) || web.m_requests != 5 )
				return false;

			const auto                       files = files_below( std::filesystem::u8path( rig.m_folder.path( ) ) );
			const std::vector< std::string > expected{
			    "partner_sets/run1/blue5.dem",
			    "partner_sets/run1/blue6.dem",
			    "partner_sets/run1/mine.dem",
			    "partner_sets/run1/orange5.dem",
			    "partner_sets/run1/orange6.dem",
			    "run_demos/run1/unused.dem",
			};

			return files == expected;
		}

		bool test_missing( ) {
			sets_rig_t rig{ "partner_missing" };
			auto&      sets = rig.m_sets;
			auto&      web  = rig.m_web;
			auto       list = hub_list( web );
			web.m_files.erase( "orange6.dem" );

			if( !rig.start( list ) || !sets.download( ) || !idle( sets ) )
				return false;

			const auto missing = sets.level( hub, 6 );
			if( !missing.m_problem || !std::strstr( missing.m_problem, "link" ) || missing.m_downloaded ||
			    sets.read_ahead( hub, 6 ) ||
			    !sets.read_ahead( hub, 5 ) || !until( [ &sets ] { return sets.level( hub, 5 ).m_ready; } ) )
				return false;

			web.m_files[ "orange6.dem" ] = robot_demo( 1, 600, hub );
			return sets.download( ) && idle( sets ) && !sets.level( hub, 6 ).m_problem && plays_hub( sets );
		}

		// a second run is offline. retrying it leaves the first run on disk and out of the requests.
		bool test_offline( ) {
			sets_rig_t rig{ "partner_offline" };
			auto&      sets               = rig.m_sets;
			auto&      web                = rig.m_web;
			auto       list               = hub_list( web );
			const auto doors              = add_doors( list, web );
			const auto online             = web.m_files;
			web.m_files[ doors.m_blue ]   = { };
			web.m_files[ doors.m_orange ] = { };

			if( !rig.start( list ) || !sets.download( ) || !idle( sets ) )
				return false;

			const auto* map   = doors.m_map.c_str( );
			const auto  level = sets.level( map );
			if( !level.m_problem || !std::strstr( level.m_problem, "connect" ) ||
			    sets.state( ).m_bytes != 500 || sets.state( ).m_downloaded != 2 || web.m_requests != 7 )
				return false;

			web.m_files = online;
			return sets.download( ) && idle( sets ) && web.m_requests == 9 && sets.read_ahead( hub, 6 ) &&
			       until( [ &sets, map ] { return sets.level( map ).m_ready; } );
		}

		// the second run comes while the first one stalls, and only counts after it.
		bool test_side_by_side( ) {
			sets_rig_t rig{ "partner_side_by_side" };
			auto&      sets  = rig.m_sets;
			auto&      web   = rig.m_web;
			auto       list  = hub_list( web );
			const auto doors = add_doors( list, web );
			web.m_stalled    = "blue5.dem";
			web.m_stall      = true;

			if( !rig.start( list ) || !sets.download( ) ||
			    !until( [ &sets ] { return sets.state( ).m_downloaded == 1; } ) )
				return false;

			const auto during = sets.state( );
			if( during.m_phase != phase_t::downloading || during.m_finished != 0 ||
			    !sets.level( doors.m_map.c_str( ) ).m_downloaded || sets.level( hub, 5 ).m_downloaded )
				return false;

			web.m_stall = false;

			return idle( sets ) && sets.state( ).m_finished == 2 && sets.state( ).m_downloaded == 3 && web.m_requests == 7;
		}

		bool test_existing_file( ) {
			sets_rig_t rig{ "partner_existing" };
			auto&      sets = rig.m_sets;
			auto&      web  = rig.m_web;
			const auto path = rig.m_folder.file( "partner_sets/run1/blue5.dem" );
			if( !put_file( path, "mine" ) || !rig.start( hub_list( web ) ) ||
			    !sets.download( ) || !idle( sets ) )
				return false;

			std::string contents;
			return read_file( path, contents ) && contents == "mine" && sets.level( hub, 5 ).m_problem &&
			       !sets.level( hub, 5 ).m_downloaded && sets.level( hub, 6 ).m_downloaded;
		}

		bool test_cancel( ) {
			sets_rig_t rig{ "partner_cancel" };
			auto&      sets = rig.m_sets;
			auto&      web  = rig.m_web;
			web.m_stall     = true;
			if( !rig.start( hub_list( web ) ) || !sets.download( ) ||
			    !until( [ &sets ] { return sets.state( ).m_received == 1; } ) || sets.download( ) )
				return false;

			sets.cancel( );
			if( !until( [ &sets ] { return sets.state( ).m_phase == phase_t::cancelled; } ) ||
			    !files_below( std::filesystem::u8path( rig.m_folder.path( ) ) ).empty( ) )
				return false;

			// the next download starts from nothing.
			if( sets.state( ).m_received != 0 || sets.state( ).m_total != 0 )
				return false;

			web.m_stall = false;
			return sets.download( ) && idle( sets ) && sets.state( ).m_downloaded == 2;
		}

		bool test_invalid_set( ) {
			sets_rig_t rig{ "partner_invalid" };
			auto&      sets                 = rig.m_sets;
			auto&      web                  = rig.m_web;
			auto       list                 = hub_list( web );
			list.m_segments.back( ).m_visit = 5;
			if( rig.start( list ) )
				return false;

			list.m_segments.back( ).m_visit = 6;
			list.m_segments.back( ).m_blue  = "../outside.dem";
			return !rig.start( list ) && !sets.download( ) && !web.m_requests;
		}

		// a level that is there plays while the others still download.
		bool test_read_in_download( ) {
			sets_rig_t rig{ "partner_read_in_download" };
			auto&      sets = rig.m_sets;
			auto&      web  = rig.m_web;
			auto       list = hub_list( web );

			if( !rig.start( list ) || !sets.download( ) || !idle( sets ) )
				return false;

			rig.m_client.stop( );
			std::filesystem::remove( std::filesystem::u8path( rig.m_folder.file( "partner_sets/run1/blue6.dem" ) ) );
			web.m_stall = true;

			if( !rig.start( list ) || !sets.download( ) ||
			    !until( [ &sets ] { return sets.state( ).m_received == 1; } ) )
				return false;

			const bool read = sets.read_ahead( hub, 5 ) && until( [ &sets ] { return sets.level( hub, 5 ).m_ready; } );
			const bool busy = sets.state( ).m_phase == phase_t::downloading;
			sets.cancel( );

			return read && busy;
		}

		// a failed read's reason goes with the next try.
		bool test_read_again( ) {
			sets_rig_t rig{ "partner_read_again" };
			auto&      sets = rig.m_sets;
			auto&      web  = rig.m_web;
			if( !rig.start( hub_list( web ) ) || !sets.download( ) || !idle( sets ) )
				return false;

			const std::string path = rig.m_folder.file( "partner_sets/run1/blue5.dem" );
			std::string       demo;
			if( !read_file( path, demo ) || !put_file( path, "broken" ) || !sets.read_ahead( hub, 5 ) ||
			    !until( [ &sets ] { return sets.level( hub, 5 ).m_problem && sets.level( hub, 6 ).m_ready; } ) )
				return false;

			return put_file( path, demo ) && sets.read_ahead( hub, 5 ) &&
			       until( [ &sets ] { return sets.level( hub, 5 ).m_ready; } ) && !sets.level( hub, 5 ).m_problem;
		}

		const test_t tests[]{
		    { "partner sets download and read ahead", test_set },
		    { "partner sets missing link", test_missing },
		    { "partner sets offline", test_offline },
		    { "partner sets side by side", test_side_by_side },
		    { "partner sets existing file", test_existing_file },
		    { "partner sets cancel", test_cancel },
		    { "partner sets invalid list", test_invalid_set },
		    { "partner sets read during a download", test_read_in_download },
		    { "partner sets read again", test_read_again },
		};
	}

	const add_tests_t add{ tests };
}
