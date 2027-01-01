#include "cm_maps.h"
#include "coop/coop_link.h"
#include "coop_test_support.h"
#include "events.h"
#include "run/timer.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <cstdio>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// ---- fullgame runs ----------------------------------------------------

		// each fullgame kind parses back with its fields.
		bool fullgame_lines_round_trip( ) {
			coop::sync_line_t line{ };
			const bool        round_trip =
			    parses( { "fullgame_start", "7", "2", "4410", "coop_amc" }, line ) &&
			    line.m_kind == coop::sync_kind_t::fullgame_start && line.m_tick == 4410 &&
			    text_is( line.m_name, "coop_amc" ) &&
			    parses( { "fullgame_split", "7", "2", "3", "9000", "Doors%20%282%29" }, line ) &&
			    line.m_kind == coop::sync_kind_t::fullgame_split && line.m_index == 3 &&
			    text_is( line.m_name, "Doors (2)" ) &&
			    parses( { "fullgame_level", "7", "2", "4", "9000", "12", "mp_coop_race_2" }, line ) &&
			    line.m_kind == coop::sync_kind_t::fullgame_level && line.m_splits == 4 && line.m_ticks == 9000 &&
			    line.m_tick == 12 && text_is( line.m_map, "mp_coop_race_2" ) &&
			    parses( { "fullgame_stop", "7", "2", "99000", "0", "40" }, line ) &&
			    line.m_kind == coop::sync_kind_t::fullgame_stop && !line.m_finished &&
			    parses( { "fullgame_resume", "7", "2", "4", "9000", "40", "mp_coop_race_2" }, line ) &&
			    line.m_kind == coop::sync_kind_t::fullgame_resume && line.m_splits == 4 && line.m_ticks == 9000 &&
			    line.m_tick == 40 && text_is( line.m_map, "mp_coop_race_2" ) &&
			    parses( { "fullgame_reconnected", "7", "2" }, line ) &&
			    line.m_kind == coop::sync_kind_t::fullgame_reconnected;
			return round_trip;
		}

		// short lines and wrong values are refused.
		bool bad_fullgame_lines_refused( ) {
			coop::sync_line_t line{ };
			const bool        strict = !parses( { "fullgame_resume", "7", "2", "4", "9000", "40" }, line ) &&
			                    !parses( { "fullgame_start", "7", "2", "4410" }, line ) &&
			                    !parses( { "fullgame_start", "7", "2", "4410", "" }, line ) &&
			                    !parses( { "fullgame_level", "7", "2", "1", "1", "-1", "m" }, line ) &&
			                    !parses( { "fullgame_stop", "7", "2", "1", "2", "0" }, line ) &&
			                    !parses( { "fullgame_reconnected", "7", "2", "1" }, line ) &&
			                    !parses( { "fullgame_pause", "7", "2", "1" }, line );

			return strict;
		}

		// a line names any split a run keeps, and counts all of them; one more is refused.
		bool fullgame_split_numbers_bounded( ) {
			const std::string last = std::to_string( max_store_splits - 1 );
			const std::string all  = std::to_string( max_store_splits );
			const std::string more = std::to_string( max_store_splits + 1 );
			coop::sync_line_t line{ };

			return parses( { "fullgame_split", "7", "2", last.c_str( ), "1", "a" }, line ) && line.m_index == 255 &&
			       parses( { "fullgame_level", "7", "2", all.c_str( ), "1", "1", "m" }, line ) &&
			       line.m_splits == 256 &&
			       !parses( { "fullgame_split", "7", "2", all.c_str( ), "1", "a" }, line ) &&
			       !parses( { "fullgame_level", "7", "2", more.c_str( ), "1", "1", "m" }, line ) &&
			       !parses( { "fullgame_resume", "7", "2", more.c_str( ), "1", "1", "m" }, line ) &&
			       !parses( { "fullgame_stop", "7", "2", "1", "1", more.c_str( ) }, line );
		}

		// the fullgame line kinds round-trip, and anything off their format
		// is refused, as an older client refuses them all.
		bool test_coop_fullgame_lines( ) {
			// a start line.
			coop::sync_line_t start{ };
			start.m_kind    = coop::sync_kind_t::fullgame_start;
			start.m_session = 7;
			start.m_attempt = 2;
			start.m_tick    = 4410;
			copy_text( start.m_name, "coop_amc" );

			// a fullgame split line.
			coop::sync_line_t split{ };
			split.m_kind    = coop::sync_kind_t::fullgame_split;
			split.m_session = 7;
			split.m_attempt = 2;
			split.m_index   = 3;
			split.m_ticks   = 9000;
			copy_text( split.m_name, "Doors (2)" );

			// a level line.
			coop::sync_line_t level{ };
			level.m_kind    = coop::sync_kind_t::fullgame_level;
			level.m_session = 7;
			level.m_attempt = 2;
			level.m_splits  = 4;
			level.m_ticks   = 9000;
			level.m_tick    = 12;
			copy_text( level.m_map, "mp_coop_race_2" );

			// a stop line.
			coop::sync_line_t stop{ };
			stop.m_kind     = coop::sync_kind_t::fullgame_stop;
			stop.m_session  = 7;
			stop.m_attempt  = 2;
			stop.m_ticks    = 99000;
			stop.m_finished = true;
			stop.m_splits   = 40;

			// and a resume.
			coop::sync_line_t resume = level;
			resume.m_kind            = coop::sync_kind_t::fullgame_resume;
			resume.m_tick            = 40;

			// the run's id.
			coop::sync_line_t id{ };
			id.m_kind        = coop::sync_kind_t::fullgame_id;
			id.m_session     = 7;
			id.m_attempt     = 2;
			id.m_run_id[ 0 ] = 0xab;

			// a mark line.
			coop::sync_line_t reconnected{ };
			reconnected.m_kind    = coop::sync_kind_t::fullgame_reconnected;
			reconnected.m_session = 7;
			reconnected.m_attempt = 2;

			// each line's text.
			const bool formatted = line_is( reconnected, "fullgame_reconnected 7 2" ) &&
			                       line_is( id, "fullgame_id 7 2 ab000000000000000000000000000000" ) &&
			                       line_is( start, "fullgame_start 7 2 4410 coop_amc" ) &&
			                       line_is( split, "fullgame_split 7 2 3 9000 Doors%20%282%29" ) &&
			                       line_is( level, "fullgame_level 7 2 4 9000 12 mp_coop_race_2" ) &&
			                       line_is( stop, "fullgame_stop 7 2 99000 1 40" ) &&
			                       line_is( resume, "fullgame_resume 7 2 4 9000 40 mp_coop_race_2" );

			// it parses back, and short lines don't.
			const bool round_trip = fullgame_lines_round_trip( );
			const bool strict     = bad_fullgame_lines_refused( ) && fullgame_split_numbers_bounded( );

			return formatted && round_trip && strict;
		}

		bool fullgame_run_follows( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the host picks a category.
			if( !host.m_fullgame.set_category( "coop_any", false ) )
				return false;

			// both load the first map.
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );

			// the guest follows the host's start and category.
			host.frame( 100 );
			host.m_fullgame.start( 100 );  // the start rule, which only the host sees
			pair.deliver_all( );
			guest.frame( 130 );
			const bool started = guest.m_fullgame.following( ) &&
			                     guest.m_fullgame.state( ) == timer::timer_state_t::running &&
			                     text_is( guest.m_fullgame.category( ).m_id, "coop_any" ) &&
			                     guest.m_fullgame.ticks( ) == 30;

			// the next map: the host is back at tick 5, the guest only at 40.
			host.frame( 400 );
			guest.frame( 400 );
			host.level_end( );
			guest.level_end( );
			host.m_state.m_tick = 5;
			host.load( "mp_coop_doors" );
			guest.m_state.m_tick = 40;
			guest.load( "mp_coop_doors" );
			guest.frame( 70 );
			const bool own = guest.m_fullgame.ticks( ) == 330 && guest.m_fullgame.split_count( ) == 0;
			pair.deliver_all( );
			host.frame( 70 );
			guest.frame( 70 );
			const bool synced = host.m_fullgame.ticks( ) == 365 && guest.m_fullgame.ticks( ) == 365 &&
			                    guest.m_fullgame.split_count( ) == 1 &&
			                    text_is( guest.m_fullgame.splits( )[ 0 ].m_split.m_name,
			                             host.m_fullgame.splits( )[ 0 ].m_split.m_name ) &&
			                    guest.m_fullgame.splits( )[ 0 ].m_split.m_ticks == 300;

			if( !( started && own && synced ) )
				std::printf( "  started=%d own=%d synced=%d guest=%d host=%d\n", started, own, synced,
				             guest.m_fullgame.ticks( ), host.m_fullgame.ticks( ) );

			return started && own && synced;
		}

		bool fullgame_run_finishes( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the end rule fires on the host.
			host.m_fullgame.end_rule( 0, 200 );
			pair.deliver_all( );
			chamber_stats_t stats{ };
			const bool      finished = guest.m_fullgame.state( ) == timer::timer_state_t::finished &&
			                      guest.m_fullgame.ticks( ) == 495 && guest.m_fullgame.split_count( ) == 2 &&
			                      guest.m_fullgame.splits( )[ 1 ].m_split.m_ticks == 495 && guest.flush( ) &&
			                      guest.m_store.chamber( "mp_coop_start", "fullgame:coop_any", stats ) &&
			                      stats.m_attempts == 1 && stats.m_finished == 1 && stats.m_pb_ticks == 495;

			// what crossed.
			const bool counted = host.m_sent.size( ) == 6 && guest.m_link.dropped( ) == 0;

			if( !( finished && counted ) )
				std::printf( "  finished=%d counted=%d sent=%u\n", finished, counted,
				             static_cast< unsigned >( host.m_sent.size( ) ) );

			return finished && counted;
		}

		// the host's coop fullgame run on a guest: it follows the host's start and category, counts through
		// its own longer load until the host's level line sets the time, and records the run and final time.
		bool test_coop_fullgame_run( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			return fullgame_run_follows( pair ) && fullgame_run_finishes( pair );
		}

		// both players finish the map and load the next one, the guest 35 ticks after the host.
		void next_map( pair_t& pair, const char* map ) {
			for( player_t* player : { &pair.m_host, &pair.m_guest } ) {
				player->frame( player->m_state.m_tick + 100 );
				player->level_end( );
			}

			pair.m_host.m_state.m_tick = 5;
			pair.m_host.load( map );
			pair.m_guest.m_state.m_tick = 40;
			pair.m_guest.load( map );
		}

		// jumping from the hub to the outro leaves no saved result for either player.
		bool test_coop_incomplete_run( ) {
			pair_t pair;
			if( !pair.install( ) || !pair.m_host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			pair.m_host.load( "mp_coop_start" );
			pair.m_guest.load( "mp_coop_start" );
			pair.m_host.m_fullgame.start( 0 );
			pair.deliver_all( );
			next_map( pair, "mp_coop_lobby_3" );
			pair.deliver_all( );
			next_map( pair, "mp_coop_paint_longjump_intro" );
			pair.deliver_all( );
			pair.m_host.m_fullgame.end_rule( 0, 200 );
			pair.deliver_all( );

			for( player_t* player : { &pair.m_host, &pair.m_guest } ) {
				chamber_stats_t stats{ };
				if( player->m_fullgame.state( ) != timer::timer_state_t::finished || !player->m_fullgame.skipped_map( ) ||
				    !player->flush( ) || player->m_store.chamber( "mp_coop_start", "fullgame:coop_amc", stats ) )
					return false;
			}

			return true;
		}

		// the host's run of 71 splits on a guest of protocol: every line the host sends is one the guest reads. it has
		// the host's time on each map, and finishes with the host's time and kept splits.
		bool long_run_follows( std::int32_t protocol, std::size_t kept ) {
			pair_t    pair;
			player_t& host   = pair.m_host;
			player_t& guest  = pair.m_guest;
			guest.m_protocol = protocol;

			if( !pair.install( ) || !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );
			host.frame( 100 );
			guest.frame( 100 );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );

			// 70 more maps, including every chamber of the main courses. revisit the hub
			// and Doors before continuing to the last map.
			std::vector< const char* > route;
			for( const cm_map_t& map : cm_maps ) {
				if( map.m_mode == cm_mode_t::coop && map.m_chapter <= 5 )
					route.push_back( map.m_file );
			}

			while( route.size( ) < 70 )
				route.insert( route.begin( ), route.size( ) % 2 ? "mp_coop_lobby_3" : "mp_coop_doors" );

			bool same{ true };
			for( const char* map : route ) {
				next_map( pair, map );
				pair.deliver_all( );
				host.frame( 70 );
				guest.frame( 70 );
				same = same && guest.m_fullgame.ticks( ) == host.m_fullgame.ticks( );
			}

			// the end rule fires on the host.
			host.m_fullgame.end_rule( 0, 200 );
			pair.deliver_all( );

			chamber_stats_t stats{ };
			const bool      read     = guest.m_link.lines( ) == host.m_sent.size( );
			const bool      finished = guest.m_fullgame.state( ) == timer::timer_state_t::finished &&
			                      guest.m_fullgame.split_count( ) == kept && guest.flush( ) &&
			                      guest.m_store.chamber( "mp_coop_start", "fullgame:coop_amc", stats ) &&
			                      stats.m_finished == 1 && stats.m_pb_ticks == host.m_fullgame.ticks( );

			if( !( same && read && finished ) )
				std::printf( "  protocol=%d same=%d read=%d finished=%d guest=%d host=%d splits=%u\n", protocol, same,
				             read, finished, guest.m_fullgame.ticks( ), host.m_fullgame.ticks( ),
				             static_cast< unsigned >( guest.m_fullgame.split_count( ) ) );

			return same && read && finished;
		}

		bool test_coop_fullgame_long_run( ) {
			return long_run_follows( coop_protocol, 71 ) && long_run_follows( coop_splits_protocol - 1, 64 );
		}

		// lines with a split number the guest can't read change nothing, and the ones after them still count.
		bool test_coop_fullgame_unreadable( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !pair.install( ) || !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			// one map into a run.
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );
			host.frame( 100 );
			guest.frame( 100 );
			host.m_fullgame.start( 100 );
			next_map( pair, "mp_coop_doors" );
			pair.deliver_all( );
			host.frame( 70 );
			guest.frame( 70 );

			// one of each kind past the last split.
			const std::string past    = std::to_string( max_store_splits );
			const std::string more    = std::to_string( max_store_splits + 1 );
			const bool        refused = !pair.deliver_text( "fullgame_split 7 1 " + past + " 5000 Late" ) &&
			                     !pair.deliver_text( "fullgame_level 7 1 " + more + " 5000 12 mp_coop_doors" ) &&
			                     !pair.deliver_text( "fullgame_resume 7 1 " + more + " 5000 12 mp_coop_doors" ) &&
			                     !pair.deliver_text( "fullgame_stop 7 1 5000 1 " + more );
			const bool unchanged = guest.m_fullgame.state( ) == timer::timer_state_t::running &&
			                       guest.m_fullgame.ticks( ) == host.m_fullgame.ticks( ) &&
			                       guest.m_fullgame.split_count( ) == 1 && guest.m_link.dropped( ) == 0;

			// the host's own next lines.
			next_map( pair, "mp_coop_race_2" );
			host.m_fullgame.end_rule( 0, 200 );
			pair.deliver_all( );

			return refused && unchanged && guest.m_fullgame.state( ) == timer::timer_state_t::finished &&
			       guest.m_fullgame.ticks( ) == host.m_fullgame.ticks( ) && guest.m_fullgame.split_count( ) == 3;
		}

		bool fullgame_lines_backwards( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// a whole run on the host, in a category the guest hasn't picked.
			host.frame( 100 );
			host.m_fullgame.set_category( "coop_any", false );
			host.m_fullgame.start( 100 );  // lines 0 (id) and 1 (start)
			host.frame( 300 );
			host.level_end( );
			host.m_state.m_tick = 5;
			host.load( "mp_coop_doors" );        // lines 2 (split) and 3 (level)
			host.m_fullgame.end_rule( 0, 105 );  // lines 4 (split) and 5 (stop)
			guest.level_end( );
			guest.m_state.m_tick = 8;
			guest.load( "mp_coop_doors" );

			// lines arrive in reverse.
			for( std::size_t index = 5; index > 1; --index )
				pair.deliver( index );

			// all but the id and the start: the guest waits.
			const bool waiting = guest.m_fullgame.state( ) == timer::timer_state_t::idle;
			pair.deliver( 0 );
			pair.deliver( 1 );
			const bool applied = guest.m_fullgame.run_id( ) == host.m_fullgame.run_id( ) &&
			                     guest.m_fullgame.state( ) == timer::timer_state_t::finished &&
			                     guest.m_fullgame.ticks( ) == 300 && guest.m_fullgame.split_count( ) == 2 &&
			                     guest.m_fullgame.splits( )[ 1 ].m_split.m_ticks == 300 &&
			                     text_is( guest.m_fullgame.category( ).m_id, "coop_any" );

			if( !( waiting && applied ) )
				std::printf( "  waiting=%d applied=%d\n", waiting, applied );

			return waiting && applied;
		}

		bool fullgame_old_run_dropped( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the host's next run, a new game; the first one's lines are stale now.
			host.level_end( );
			guest.level_end( );
			host.m_state.m_tick  = 0;
			guest.m_state.m_tick = 0;
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );
			host.frame( 200 );
			host.m_fullgame.start( 200 );  // lines 6 (id) and 7 (start)
			pair.deliver( 6 );
			pair.deliver( 7 );
			const bool second = guest.m_fullgame.state( ) == timer::timer_state_t::running &&
			                    guest.m_fullgame.following( ) && guest.m_fullgame.split_count( ) == 0;
			const bool stale = !pair.deliver( 2 ) && !pair.deliver( 5 ) && guest.m_link.dropped( ) == 2 &&
			                   guest.m_fullgame.split_count( ) == 0;

			if( !( second && stale ) )
				std::printf( "  second=%d stale=%d\n", second, stale );

			return second && stale;
		}

		bool fullgame_level_waits( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the next map's level line comes before its split: it waits.
			host.frame( 260 );
			host.level_end( );
			guest.frame( 262 );
			guest.level_end( );
			host.m_state.m_tick = 3;
			host.load( "mp_coop_race_2" );  // lines 8 (split) and 9 (level)
			guest.m_state.m_tick = 30;
			guest.load( "mp_coop_race_2" );
			pair.deliver( 9 );
			guest.frame( 40 );
			const bool held = guest.m_fullgame.split_count( ) == 0 &&
			                  guest.m_fullgame.ticks( ) == 72;  // its own count: 62 + 10
			pair.deliver( 8 );
			guest.frame( 40 );

			// then the split arrives and the guest catches up.
			const bool caught_up = guest.m_fullgame.split_count( ) == 1 &&
			                       guest.m_fullgame.splits( )[ 0 ].m_split.m_ticks == 60 &&
			                       guest.m_fullgame.ticks( ) == 97;

			if( !( held && caught_up ) )
				std::printf( "  held=%d caught_up=%d ticks=%d sent=%u\n", held, caught_up, guest.m_fullgame.ticks( ),
				             static_cast< unsigned >( host.m_sent.size( ) ) );

			return held && caught_up;
		}

		// fullgame lines that come out of order apply in order, an older
		// run's lines are dropped, and a level line waits for the splits
		// before it.
		bool test_coop_fullgame_reorder( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );

			return fullgame_lines_backwards( pair ) && fullgame_old_run_dropped( pair ) && fullgame_level_waits( pair );
		}

		bool fullgame_resume_starts( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// a run on the first map.
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );
			host.resume( 20 );
			guest.resume( 20 );
			host.frame( 100 );
			host.m_fullgame.start( 100 );  // lines 0 (id) and 1 (start): the start input, after the resume
			pair.deliver_all( );
			guest.frame( 130 );
			const bool started = host.m_fullgame.coop_rules( ) && guest.m_fullgame.following( ) &&
			                     guest.m_fullgame.ticks( ) == 30;

			// the end video holds both at 300 through the load.
			host.transition( 400 );
			guest.transition( 400 );
			host.level_end( );
			guest.level_end( );

			return started;
		}

		bool fullgame_resume_line( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the next map starts at tick 5 on the host (lines 2, the split, and
			// 3, the level), at 8 on the guest; the level resumes at 40.
			host.m_state.m_tick = 5;
			host.load( "mp_coop_doors" );
			pair.deliver_all( );
			guest.m_state.m_tick = 8;
			guest.load( "mp_coop_doors" );
			host.frame( 39 );
			guest.frame( 39 );
			const bool held = host.m_fullgame.ticks( ) == 300 && guest.m_fullgame.ticks( ) == 300 &&
			                  host.m_sent.size( ) == 4;

			// the host's resume line (4) comes before the guest's own resume.
			host.resume( 40 );
			guest.frame( 41 );
			const bool waiting = guest.m_fullgame.ticks( ) == 300;
			pair.deliver_all( );
			host.frame( 50 );
			guest.frame( 50 );
			const bool counting = host.m_sent.size( ) == 5 && host.m_fullgame.ticks( ) == 310 &&
			                      guest.m_fullgame.ticks( ) == 310;
			guest.resume( 43 );
			host.frame( 60 );
			guest.frame( 60 );
			const bool same = host.m_fullgame.ticks( ) == 320 && guest.m_fullgame.ticks( ) == 320;

			if( !( held && waiting && counting && same ) )
				std::printf( "  held=%d waiting=%d counting=%d same=%d guest=%d host=%d\n", held, waiting, counting,
				             same, guest.m_fullgame.ticks( ), host.m_fullgame.ticks( ) );

			return held && waiting && counting && same;
		}

		bool fullgame_resume_own( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// a host without resume lines: the guest's own resume starts the level.
			host.transition( 100 );
			guest.transition( 100 );
			host.level_end( );
			guest.level_end( );
			host.m_state.m_tick = 5;
			host.load( "mp_coop_race_2" );  // lines 5 (split) and 6 (level)
			pair.deliver_all( );
			guest.m_state.m_tick = 8;
			guest.load( "mp_coop_race_2" );
			host.resume( 30 );  // line 7, never delivered
			guest.frame( 30 );
			const bool old_held = guest.m_fullgame.ticks( ) == 360;
			guest.resume( 30 );
			host.frame( 80 );
			guest.frame( 80 );
			const bool old_host = host.m_sent.size( ) == 8 && host.m_fullgame.ticks( ) == 410 &&
			                      guest.m_fullgame.ticks( ) == 410 && guest.m_link.dropped( ) == 0;

			if( !( old_held && old_host ) )
				std::printf( "  old_held=%d old_host=%d guest=%d host=%d sent=%u\n", old_held, old_host,
				             guest.m_fullgame.ticks( ), host.m_fullgame.ticks( ),
				             static_cast< unsigned >( host.m_sent.size( ) ) );

			return old_held && old_host;
		}

		// a level counts from its resume to its transition, as in the game.
		void time_by_resume( pair_t& pair ) {
			for( player_t* player : { &pair.m_host, &pair.m_guest } ) {
				player->m_events.set_available( event_t::coop_level_resume, true );
				player->m_events.set_available( event_t::coop_level_transition, true );
			}
		}

		// a coop run timed by the rules: the host counts a level only from its resume a few ticks after it
		// starts, so the guest holds its time until the host's resume line, or its own from a host without one.
		bool test_coop_fullgame_resume( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host                 = pair.m_host;
			player_t& guest                = pair.m_guest;
			host.m_state.m_challenge_mode  = false;
			guest.m_state.m_challenge_mode = false;
			time_by_resume( pair );

			// the host's category.
			if( !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			return fullgame_resume_starts( pair ) && fullgame_resume_line( pair ) && fullgame_resume_own( pair );
		}

		// the fullgame timer sees the game's state too, as it does in the client.
		bool follow_state( player_t& player ) {
			fullgame::fullgame_sources_t sources{ &player.m_events, &player.m_store, nullptr, &fixed_clock };
			sources.m_state                 = &player.m_state;
			player.m_state.m_challenge_mode = false;

			return player.m_fullgame.install( sources );
		}

		// both go on to the map, a chamber's attempt or the run's.
		void both_load( pair_t& pair, const char* map, bool challenge ) {
			for( player_t* player : { &pair.m_host, &pair.m_guest } ) {
				player->level_end( );
				player->m_state.m_challenge_mode = challenge;
				player->m_state.m_tick           = 10;
				player->load( map );
			}
		}

		// a chamber in challenge mode in the middle of a run: the host sends nothing about it and the guest's time
		// holds, then both go on with the run's next map.
		bool test_coop_fullgame_foreign( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !pair.install( ) || !follow_state( host ) || !follow_state( guest ) ||
			    !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			// a run, 300 ticks in.
			both_load( pair, "mp_coop_start", false );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );
			host.frame( 400 );
			guest.frame( 400 );
			const std::size_t sent = host.m_sent.size( );

			// the chamber.
			both_load( pair, "mp_coop_doors", true );
			host.frame( 500 );
			guest.frame( 500 );
			const bool silent = host.m_sent.size( ) == sent;
			const bool held   = host.m_fullgame.ticks( ) == 300 && guest.m_fullgame.ticks( ) == 300 &&
			                  guest.m_fullgame.following( ) && guest.m_fullgame.split_count( ) == 0;

			// the run's next map.
			both_load( pair, "mp_coop_doors", false );
			pair.deliver_all( );
			host.frame( 60 );
			guest.frame( 60 );
			const bool on = host.m_fullgame.ticks( ) == 350 && guest.m_fullgame.ticks( ) == 350 &&
			                host.m_fullgame.split_count( ) == 1 && guest.m_fullgame.split_count( ) == 1;

			if( !( silent && held && on ) )
				std::printf( "  silent=%d held=%d on=%d guest=%d host=%d\n", silent, held, on,
				             guest.m_fullgame.ticks( ), host.m_fullgame.ticks( ) );

			return silent && held && on;
		}

		// the level restarts in the middle of a run: both keep the run, its splits and its id, and the time goes on from
		// what it was.
		bool test_coop_fullgame_level_restart( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !pair.install( ) || !follow_state( host ) || !follow_state( guest ) ||
			    !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			time_by_resume( pair );

			// a run, 300 ticks in.
			both_load( pair, "mp_coop_start", false );
			host.resume( 20 );
			guest.resume( 20 );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );
			host.frame( 400 );
			guest.frame( 400 );
			const run_id_t id = host.m_fullgame.run_id( );

			// the second map, and the same one again 50 ticks after its resume.
			for( std::int32_t visit = 0; visit < 2; ++visit ) {
				both_load( pair, "mp_coop_doors", false );
				host.resume( 30 );
				guest.resume( 30 );
				pair.deliver_all( );
				host.frame( 80 );
				guest.frame( 80 );
			}

			bool kept = true;

			for( const player_t* player : { &host, &guest } ) {
				const fullgame::Timer& timer = player->m_fullgame;

				kept = kept && timer.state( ) == timer::timer_state_t::running && timer.run_id( ) == id &&
				       timer.split_count( ) == 1 && timer.ticks( ) == 300 + 50 + 50;
			}

			if( !kept )
				std::printf( "  guest=%d host=%d\n", guest.m_fullgame.ticks( ), host.m_fullgame.ticks( ) );

			return kept;
		}

		// an older host counts that chamber as its run's: the guest still goes by the host's count.
		bool test_coop_fullgame_old_host( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !pair.install( ) || !follow_state( host ) || !follow_state( guest ) ||
			    !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			both_load( pair, "mp_coop_start", false );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );
			guest.frame( 400 );
			both_load( pair, "mp_coop_doors", true );

			// what such a host sends about it.
			const bool taken = pair.deliver_text( "fullgame_split 7 1 0 300 Calibration%20Course" ) &&
			                   pair.deliver_text( "fullgame_level 7 1 1 300 10 mp_coop_doors" );
			guest.frame( 60 );

			return taken && guest.m_fullgame.ticks( ) == 350 && guest.m_fullgame.split_count( ) == 1;
		}

		// a workshop map resumes like the game's own: with coop timed by the rules the guest holds its time there too,
		// but still goes by what an older host sends about it.
		bool test_coop_fullgame_foreign_resume( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !pair.install( ) || !follow_state( host ) || !follow_state( guest ) ||
			    !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			time_by_resume( pair );

			// a run, 300 ticks in at its level's end.
			both_load( pair, "mp_coop_start", false );
			host.resume( 20 );
			guest.resume( 20 );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );
			host.transition( 400 );
			guest.transition( 400 );

			// the workshop map.
			const std::size_t sent = host.m_sent.size( );
			both_load( pair, "workshop/123/some_map", false );
			host.resume( 30 );
			guest.resume( 30 );
			host.frame( 500 );
			guest.frame( 500 );
			const bool held = host.m_sent.size( ) == sent && host.m_fullgame.ticks( ) == 300 &&
			                  guest.m_fullgame.ticks( ) == 300;

			// the run's next map: the guest's own resume counts until the host's lines come.
			both_load( pair, "mp_coop_doors", false );
			host.resume( 30 );
			guest.resume( 30 );
			guest.frame( 50 );
			const bool own = guest.m_fullgame.ticks( ) == 320;
			pair.deliver_all( );
			host.frame( 80 );
			guest.frame( 80 );
			const bool on = host.m_fullgame.ticks( ) == 350 && guest.m_fullgame.ticks( ) == 350;

			// an older host's count for a workshop map.
			both_load( pair, "workshop/123/some_map", false );
			const bool taken = pair.deliver_text( "fullgame_split 7 1 1 350 Doors" ) &&
			                   pair.deliver_text( "fullgame_level 7 1 2 350 10 workshop%2F123%2Fsome_map" );
			guest.resume( 30 );
			guest.frame( 90 );
			const bool older = taken && guest.m_fullgame.ticks( ) == 410;

			if( !( held && own && on && older ) )
				std::printf( "  held=%d own=%d on=%d older=%d guest=%d host=%d\n", held, own, on, older,
				             guest.m_fullgame.ticks( ), host.m_fullgame.ticks( ) );

			return held && own && on && older;
		}

		// a disconnect mid-run ends the guest's followed run as a reset, and
		// nothing of the host's comes in after it.
		bool test_coop_fullgame_disconnect( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			// the guest follows a run.
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );
			host.m_fullgame.set_category( "coop_amc", false );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );
			guest.frame( 250 );
			const bool following = guest.m_fullgame.following( ) && guest.m_fullgame.ticks( ) == 150;

			// the guest is gone.
			guest.m_role = coop_role_t::none;
			guest.level_end( );
			chamber_stats_t stats{ };
			const bool      ended = guest.m_fullgame.state( ) == timer::timer_state_t::idle && guest.flush( ) &&
			                   guest.m_store.chamber( "mp_coop_start", "fullgame:coop_amc", stats ) &&
			                   stats.m_attempts == 1 && stats.m_finished == 0;

			// a line to nobody is refused.
			host.m_fullgame.end_rule( 0, 300 );
			const bool refused = !pair.deliver( host.m_sent.size( ) - 1 ) &&
			                     guest.m_fullgame.state( ) == timer::timer_state_t::idle;

			return following && ended && refused;
		}

		// the connection is lost, both go on from the menu: the run has its mark on either side.
		bool test_coop_fullgame_reconnect( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the guest follows a run.
			host.load( "mp_coop_doors" );
			guest.load( "mp_coop_doors" );
			host.m_fullgame.set_category( "coop_c1", false );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );
			const bool follows = guest.m_fullgame.following( ) && guest.m_fullgame.counts( );

			// both are at the menu.
			for( player_t* player : { &host, &guest } ) {
				const coop_role_t role = player->m_role;
				player->level_end( );
				player->m_role             = coop_role_t::none;
				player->m_state.m_map[ 0 ] = '\0';
				player->frame( 0 );
				player->m_role = role;
			}

			// and in the level again.
			host.load( "mp_coop_doors" );
			guest.load( "mp_coop_doors" );
			host.frame( 0 );
			pair.deliver_all( );
			const bool same = guest.m_fullgame.following( ) && guest.m_fullgame.run_id( ) == host.m_fullgame.run_id( );

			if( !( follows && same && host.m_fullgame.reconnected( ) && guest.m_fullgame.reconnected( ) ) )
				std::printf( "  follows=%d same=%d host=%d guest=%d\n", follows, same, host.m_fullgame.reconnected( ),
				             guest.m_fullgame.reconnected( ) );

			return follows && same && host.m_fullgame.reconnected( ) && guest.m_fullgame.reconnected( );
		}

		// what the host sent so far, to a guest outside a pair.
		void give_lines( player_t& host, player_t& guest ) {
			for( const std::string& line : host.m_sent ) {
				const std::vector< std::string > words     = split_words( line );
				std::vector< const char* >       arguments = as_arguments( words );
				guest.m_link.receive( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ) );
			}

			host.m_sent.clear( );
		}

		// the guest's game was started again meanwhile: it gets the mark from the host, and loses it with the next run.
		bool test_coop_fullgame_reconnect_fresh_guest( ) {
			pair_t    pair;
			player_t  again;
			player_t& host = pair.m_host;
			if( !pair.install( ) || !host.m_fullgame.set_category( "coop_any", false ) )
				return false;

			// a run that got to its second map.
			host.load( "mp_coop_start" );
			pair.m_guest.load( "mp_coop_start" );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );
			next_map( pair, "mp_coop_doors" );

			// the host is at the menu.
			host.level_end( );
			host.m_role             = coop_role_t::none;
			host.m_partner          = coop_partner_t::unknown;
			host.m_state.m_map[ 0 ] = '\0';
			host.frame( 0 );

			// and in the level again, with the new guest.
			again.m_other = &host;
			host.m_other  = &again;
			host.m_role   = coop_role_t::host;
			host.m_sent.clear( );
			if( !again.install( coop_role_t::guest ) )
				return false;

			host.load( "mp_coop_doors" );
			again.load( "mp_coop_doors" );
			host.find_guest( 0 );
			give_lines( host, again );
			const bool same   = again.m_fullgame.following( ) && again.m_fullgame.run_id( ) == host.m_fullgame.run_id( );
			const bool marked = host.m_fullgame.reconnected( ) && again.m_fullgame.reconnected( ) &&
			                    !host.m_fullgame.counts( ) && !again.m_fullgame.counts( );

			// a new run has no mark.
			host.m_fullgame.reset_run( );
			host.m_fullgame.start( 200 );
			give_lines( host, again );
			const bool clean = again.m_fullgame.following( ) && !host.m_fullgame.reconnected( ) &&
			                   !again.m_fullgame.reconnected( );

			if( !( same && marked && clean ) )
				std::printf( "  same=%d marked=%d clean=%d\n", same, marked, clean );

			return same && marked && clean;
		}

		// the host's role is gone for a moment, as at each map change of a real game.
		void host_reconnects( player_t& host ) {
			host.m_role = coop_role_t::none;
			host.frame( 0 );
			host.level_end( );
			host.m_role = coop_role_t::host;
		}

		// a run goes on being sent after the host's map change, and so is the end of one that is over by then.
		bool test_coop_fullgame_map_change( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the guest follows a run.
			host.load( "mp_coop_doors" );
			guest.load( "mp_coop_doors" );
			host.m_fullgame.set_category( "coop_c1", false );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );
			guest.frame( 250 );
			const bool following = guest.m_fullgame.following( );

			// the next map: its split and its level come through.
			host_reconnects( host );
			guest.level_end( );
			host.load( "mp_coop_race_2" );
			guest.load( "mp_coop_race_2" );
			pair.deliver_all( );
			const bool goes_on = guest.m_fullgame.following( ) && host.m_fullgame.split_count( ) == 1 &&
			                     guest.m_fullgame.split_count( ) == 1 &&
			                     guest.m_fullgame.run_id( ) == host.m_fullgame.run_id( );

			// the run ends while the host is away: the guest gets its end afterwards.
			host.m_role = coop_role_t::none;
			host.frame( 0 );
			host.m_fullgame.end_rule( 0, 300 );
			host.m_role = coop_role_t::host;
			host.frame( 0 );
			pair.deliver_all( );
			const bool over = guest.m_fullgame.state( ) == timer::timer_state_t::finished &&
			                  guest.m_fullgame.ticks( ) == host.m_fullgame.ticks( ) && host.m_fullgame.counts( ) &&
			                  guest.m_fullgame.counts( );

			if( !( following && goes_on && over ) )
				std::printf( "  following=%d goes_on=%d over=%d host=%zu guest=%zu\n", following, goes_on, over,
				             host.m_fullgame.split_count( ), guest.m_fullgame.split_count( ) );

			return following && goes_on && over;
		}

		// a coop run by the rules, which the guest follows on its first map.
		bool follow_by_the_rules( pair_t& pair ) {
			if( !pair.install( ) )
				return false;

			time_by_resume( pair );

			for( player_t* player : { &pair.m_host, &pair.m_guest } ) {
				player->m_state.m_challenge_mode = false;
				player->load( "mp_coop_start" );
				player->resume( 20 );
			}

			if( !pair.m_host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			pair.m_host.frame( 100 );
			pair.m_host.m_fullgame.start( 100 );
			pair.deliver_all( );
			pair.m_guest.frame( 130 );

			return pair.m_guest.m_fullgame.following( );
		}

		// the host finds its guest again only after the next level resumed: the guest gets all of that at once, without
		// another event, and has the host's time.
		bool test_coop_fullgame_late_guest( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !follow_by_the_rules( pair ) )
				return false;

			// the next map, 300 ticks in.
			host.transition( 400 );
			guest.transition( 400 );
			const std::size_t sent = host.m_sent.size( );
			host.change_map( "mp_coop_doors", 5 );
			guest.level_end( );
			guest.m_state.m_tick = 8;
			guest.load( "mp_coop_doors" );
			host.resume( 40 );
			guest.resume( 43 );
			const bool silent = host.m_sent.size( ) == sent;

			// the host's check.
			host.find_guest( 60 );
			pair.deliver_all( );
			guest.frame( 60 );
			const bool caught_up = guest.m_fullgame.split_count( ) == 1 && host.m_fullgame.ticks( ) == 320 &&
			                       guest.m_fullgame.ticks( ) == 320;

			// nothing waits any more, so nothing is tried.
			const std::size_t sends = host.m_sends;
			host.frame( 61 );

			return silent && caught_up && host.m_sends == sends;
		}

		// a run that ends before the host finds its guest again ends on the guest's side, too.
		bool late_end_arrives( ) {
			pair_t pair;
			if( !follow_by_the_rules( pair ) )
				return false;

			pair.m_host.change_map( "mp_coop_start", 5 );
			pair.m_host.m_fullgame.reset_run( );
			pair.deliver_all( );
			const bool runs_on = pair.m_guest.m_fullgame.state( ) == timer::timer_state_t::running;

			pair.m_host.find_guest( 30 );
			pair.deliver_all( );

			return runs_on && pair.m_guest.m_fullgame.state( ) == timer::timer_state_t::idle;
		}

		// a run the guest never heard of has no end for it.
		bool unheard_end_stays( ) {
			pair_t pair;
			if( !follow_by_the_rules( pair ) )
				return false;

			player_t& host = pair.m_host;
			host.m_fullgame.reset_run( );
			pair.deliver_all( );
			const std::size_t sent = host.m_sent.size( );

			host.change_map( "mp_coop_start", 5 );
			host.resume( 10 );
			host.m_fullgame.start( 20 );
			host.m_fullgame.reset_run( );
			host.find_guest( 30 );

			return host.m_sent.size( ) == sent;
		}

		// the guest left, in the middle of a level or while the next one loads: whoever comes then gets no end.
		bool next_guest_gets_no_end( bool level_changes ) {
			pair_t pair;
			if( !follow_by_the_rules( pair ) )
				return false;

			player_t&         host = pair.m_host;
			const std::size_t sent = host.m_sent.size( );

			if( level_changes ) {
				host.change_map( "mp_coop_start", 5 );
				host.m_partner_id = 8;
			}
			else {
				host.m_partner = coop_partner_t::unknown;
				host.frame( 140 );
			}

			host.m_fullgame.reset_run( );
			host.find_guest( 200 );

			return host.m_sent.size( ) == sent;
		}

		bool test_coop_fullgame_late_end( ) {
			return late_end_arrives( ) && unheard_end_stays( ) && next_guest_gets_no_end( false ) && next_guest_gets_no_end( true );
		}

		// with a stock partner nothing of a fullgame run is sent, and a guest
		// without the hello takes no fullgame line: its timer stays its own.
		bool test_coop_fullgame_stock( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			host.m_partner  = coop_partner_t::stock;
			guest.m_partner = coop_partner_t::unknown;
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );

			// the host's run sends nothing, and the guest ignores a line.
			host.m_fullgame.set_category( "coop_amc", false );
			host.m_fullgame.start( 100 );
			host.m_fullgame.end_rule( 0, 200 );
			const bool silent  = host.m_sends == 0 && host.m_sent.empty( );
			const bool ignored = !pair.deliver_text( "fullgame_start 7 1 100 coop_amc" ) &&
			                     guest.m_link.lines( ) == 0 &&
			                     guest.m_fullgame.state( ) == timer::timer_state_t::idle &&
			                     !guest.m_fullgame.following( );

			return silent && ignored;
		}

		constexpr test_t tests[]{
		    { "coop fullgame lines", test_coop_fullgame_lines },
		    { "coop fullgame run", test_coop_fullgame_run },
		    { "coop fullgame long run", test_coop_fullgame_long_run },
		    { "coop fullgame incomplete run", test_coop_incomplete_run },
		    { "coop fullgame unreadable", test_coop_fullgame_unreadable },
		    { "coop fullgame reorder", test_coop_fullgame_reorder },
		    { "coop fullgame resume", test_coop_fullgame_resume },
		    { "coop fullgame foreign map", test_coop_fullgame_foreign },
		    { "coop fullgame level restart", test_coop_fullgame_level_restart },
		    { "coop fullgame old host", test_coop_fullgame_old_host },
		    { "coop fullgame foreign resume", test_coop_fullgame_foreign_resume },
		    { "coop fullgame disconnect", test_coop_fullgame_disconnect },
		    { "coop fullgame reconnect", test_coop_fullgame_reconnect },
		    { "coop fullgame reconnect fresh guest", test_coop_fullgame_reconnect_fresh_guest },
		    { "coop fullgame map change", test_coop_fullgame_map_change },
		    { "coop fullgame late guest", test_coop_fullgame_late_guest },
		    { "coop fullgame late end", test_coop_fullgame_late_end },
		    { "coop fullgame stock", test_coop_fullgame_stock },
		};
	}

	const add_tests_t add{ tests };
}
