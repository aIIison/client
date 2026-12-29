#include "partner_segments/picker.h"

#include "partner_segments.h"
#include "partner_sets/cache.h"
#include "test_demo_files.h"
#include "tests.h"

#include <algorithm>
#include <string>
#include <vector>

// synthetic runs exercise the choices without a network connection or any game files.
namespace p2sr::tests {
	namespace {
		using namespace picker;

		std::vector< load_t > recording( const std::string& id ) {
			std::vector< load_t > loads;
			for( const auto& level : route( ) ) {
				auto& pair    = loads.emplace_back( ).m_pair;
				pair.m_map    = level.m_map;
				pair.m_run_id = id;
				pair.m_blue   = "blue.dem";
				pair.m_orange = "orange.dem";
				pair.m_ticks  = 600;
			}

			return loads;
		}

		bool test_download_errors( ) {
			using os::http_status_t;
			os::http_response_t response;
			for( const auto failure : { http_status_t::network_error, http_status_t::timeout, http_status_t::unavailable } ) {
				response.m_status = failure;
				if( !transient_failure( response ) )
					return false;
			}

			// private and missing links can be skipped. throttling and server errors stop the scan.
			response.m_status = http_status_t::http_error;
			for( const int code : { 403, 404, 429, 499, 500, 503, 599, 600 } ) {
				response.m_code  = code;
				const bool retry = code == 429 || code == 500 || code == 503 || code == 599;
				if( transient_failure( response ) != retry )
					return false;
			}

			response.m_status = http_status_t::ok;
			response.m_code   = 200;
			return !transient_failure( response );
		}

		bool test_guest_exit( ) {
			// the guest's demo tick differs from the server tick of the host's transition.
			auto          bytes = demo_bytes( "mp_coop_doors", 10 );
			coop_packet_t packet{ };
			packet.m_tick        = 10;
			packet.m_server_tick = 720;
			add_coop_packet( bytes, packet );
			add_frame( bytes, sdk::dem_stop, 10 );

			return reaches_exit( bytes.data( ), bytes.size( ), 720 ) && !reaches_exit( bytes.data( ), bytes.size( ), 721 );
		}

		bool test_times( ) {
			auto loads = recording( "first" );
			if( loads.size( ) != 45 || !matches_board( loads, 450100 ) || !matches_board( loads, 449900 ) )
				return false;

			candidate_t run;
			run.m_download.m_run.m_time_ms = 450101;
			if( group_levels( loads, run ) || !run.m_choices.empty( ) )
				return false;

			// a matching time cannot make up for a missing or misplaced chamber.
			run.m_download.m_run.m_time_ms = 450000;
			std::swap( loads[ 2 ], loads[ 3 ] );
			return !group_levels( loads, run );
		}

		bool test_restarts( ) {
			// an empty opening drop still contributes to the level and to the board total.
			auto loads          = recording( "first" );
			auto drop           = loads[ 2 ];
			drop.m_pair.m_ticks = 90;
			drop.m_pair.m_blue  = "drop.dem";
			loads.insert( loads.begin( ) + 2, drop );

			candidate_t run;
			run.m_download.m_run.m_time_ms = 451500;
			if( !group_levels( loads, run ) || run.m_choices[ 2 ].ticks( ) != 690 ||
			    run.m_choices[ 2 ].m_first.m_blue != "blue.dem" )
				return false;

			// play or a death before the restart rules out both loads.
			loads[ 2 ].m_played = true;
			if( !group_levels( loads, run ) || run.m_choices[ 2 ].ticks( ) )
				return false;

			loads[ 2 ].m_played        = false;
			loads[ 2 ].m_deaths.m_blue = 1;
			return group_levels( loads, run ) && !run.m_choices[ 2 ].ticks( );
		}

		bool test_late_restart( ) {
			auto loads          = recording( "first" );
			auto drop           = loads[ 2 ];
			drop.m_pair.m_ticks = 120;
			loads.insert( loads.begin( ) + 2, drop );

			candidate_t run;
			run.m_download.m_run.m_time_ms = 452000;
			if( !group_levels( loads, run ) || run.m_choices[ 2 ].ticks( ) != 720 )
				return false;

			// one tick beyond the opening drop rules the level out.
			++loads[ 2 ].m_pair.m_ticks;
			run.m_download.m_run.m_time_ms = 452017;
			return group_levels( loads, run ) && !run.m_choices[ 2 ].ticks( );
		}

		bool test_hub( ) {
			// an especially quick first load cannot win the visit on its own.
			auto       loads     = recording( "first" );
			const auto hub       = loads.end( ) - 9;  // the visit before the eight levels of Course 5
			auto       skip      = *hub;
			skip.m_pair.m_ticks  = 90;
			skip.m_pair.m_blue   = "skip_blue.dem";
			skip.m_pair.m_orange = "skip_orange.dem";
			loads.insert( hub, skip );

			candidate_t run;
			run.m_download.m_run.m_time_ms = 451500;
			if( !group_levels( loads, run ) )
				return false;

			const auto  index = run.m_choices.size( ) - 9;
			const auto& visit = run.m_choices[ index ];
			if( visit.m_first.m_visit != 5 || visit.m_restart.m_visit != 6 || visit.ticks( ) != 690 )
				return false;

			if( visit.m_first.m_blue != "skip_blue.dem" || visit.m_first.m_orange != "skip_orange.dem" )
				return false;

			if( visit.m_restart.m_blue != "blue.dem" || visit.m_restart.m_orange != "orange.dem" )
				return false;

			// a gap cannot be filled by a partial list.
			run.m_choices[ index ] = { };
			const auto result      = choose( { run } );
			return result.m_levels.empty( ) && source( result ).empty( );
		}

		bool test_downloads( ) {
			candidate_t first;
			first.m_download.m_run.m_id = "first";
			first.m_download.m_run.m_runners.resize( 2 );
			first.m_download.m_run.m_time_ms = 450000;
			candidate_t second;
			second.m_download.m_run.m_id = "second";
			second.m_download.m_run.m_runners.resize( 2 );
			second.m_download.m_run.m_time_ms = 450000;

			if( !group_levels( recording( "first" ), first ) || !group_levels( recording( "second" ), second ) )
				return false;

			// two half-second savings together justify the download. one tick less does not.
			second.m_choices[ 0 ].m_first.m_ticks -= 30;
			second.m_choices[ 1 ].m_first.m_ticks -= 29;
			second.m_choices[ 2 ].m_first.m_ticks += 120;
			const auto single = choose( { first, second } );
			if( single.m_downloads.size( ) != 1 || single.m_downloads.front( ).m_run.m_id != "first" )
				return false;

			--second.m_choices[ 1 ].m_first.m_ticks;
			const auto both = choose( { first, second } );
			if( both.m_downloads.size( ) != 2 || both.m_levels[ 0 ].m_first.m_run_id != "second" )
				return false;

			// one route death beats two, even when the latter pair is much faster.
			first.m_choices[ 2 ].m_deaths.m_orange = 2;
			second.m_choices[ 2 ].m_deaths.m_blue  = 1;
			const auto fewer                       = choose( { first, second } );
			if( fewer.m_levels.size( ) != 45 || fewer.m_levels[ 2 ].m_first.m_run_id != "second" )
				return false;

			const auto generated = source( fewer );
			const auto again     = choose( { first, second } );
			return !generated.empty( ) && generated == source( again );
		}

		bool test_generated_row( ) {
			list_t list;
			auto&  choice            = list.m_levels.emplace_back( );
			choice.m_first           = recording( "first" )[ 1 ].m_pair;
			choice.m_first.m_visit   = 1;
			choice.m_deaths.m_orange = 1;

			const std::string expected =
			    "\t\t    { \"mp_coop_lobby_3\", 1, \"first\", \"blue.dem\", \"orange.dem\", 600 },  // deaths: Blue 0, Orange 1\n";
			return source( list ).find( expected ) != std::string::npos;
		}

		bool test_list( ) {
			const auto  set = partner_sets::amc_sources( );
			std::size_t index{ };
			for( const auto& level : route( ) ) {
				if( index >= set.m_segments.size( ) )
					return false;

				const auto& pair = set.m_segments[ index++ ];
				if( pair.m_map != level.m_map || pair.m_visit != level.m_visit )
					return false;

				if( level.m_visit == 5 ) {
					if( index >= set.m_segments.size( ) )
						return false;

					const auto& again = set.m_segments[ index++ ];
					if( again.m_map != pair.m_map || again.m_visit != 6 || again.m_run_id != pair.m_run_id )
						return false;
				}
			}

			// every row names an actual download with both runners credited.
			for( const auto& pair : set.m_segments ) {
				if( !partner_sets::valid_segment( pair ) || pair.m_ticks <= 0 )
					return false;

				const auto item = std::find_if( set.m_downloads.begin( ), set.m_downloads.end( ),
				                                [ & ]( const auto& download ) { return download.m_run.m_id == pair.m_run_id; } );
				if( item == set.m_downloads.end( ) || !item->m_bytes || item->m_run.m_runners.size( ) != 2 )
					return false;

				if( run_demos::find_links( item->m_run.m_comment ).empty( ) )
					return false;
			}

			return index == 46 && index == set.m_segments.size( );
		}

		const test_t tests[]{
		    { "AMC segments download errors", test_download_errors },
		    { "AMC segments guest reaches exit", test_guest_exit },
		    { "AMC segments board times", test_times },
		    { "AMC segments opening restarts", test_restarts },
		    { "AMC segments late restart", test_late_restart },
		    { "AMC segments Hub 5 pair", test_hub },
		    { "AMC segments download choices", test_downloads },
		    { "AMC segments generated row", test_generated_row },
		    { "AMC segments shipped list", test_list },
		};
	}

	test_table_t partner_segments_tests( ) noexcept {
		return make_table( tests );
	}
}
