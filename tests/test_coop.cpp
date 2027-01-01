#include "coop/coop_link.h"
#include "coop/host_swap.h"
#include "coop_test_support.h"
#include "events.h"
#include "run/timer.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// each kind parses back with its fields.
		bool lines_round_trip( ) {
			coop::sync_line_t line{ };
			const bool        round_trip =
			    parses( { "split", "7", "3", "1", "612", "650", "Door%20%28left%29%3A%2050%25" }, line ) &&
			    line.m_kind == coop::sync_kind_t::split && line.m_index == 1 && line.m_ticks == 612 &&
			    line.m_pb_ticks == 650 && text_is( line.m_name, "Door (left): 50%" ) &&
			    parses( { "start", "7", "3", "41250", "-1" }, line ) && line.m_tick == 41250 &&
			    line.m_pb_ticks == no_time && parses( { "stop", "4294967295", "3", "1054", "0", "2" }, line ) &&
			    line.m_session == 4294967295u && !line.m_finished && line.m_splits == 2;

			return round_trip;
		}

		// a line names any split a run keeps, and counts all of them; one more is refused.
		bool split_numbers_bounded( ) {
			const std::string last = std::to_string( max_store_splits - 1 );
			const std::string all  = std::to_string( max_store_splits );
			const std::string more = std::to_string( max_store_splits + 1 );
			coop::sync_line_t line{ };

			return parses( { "split", "7", "3", last.c_str( ), "1", "1", "a" }, line ) && line.m_index == 255 &&
			       parses( { "stop", "7", "3", "1", "1", all.c_str( ) }, line ) && line.m_splits == 256 &&
			       !parses( { "split", "7", "3", all.c_str( ), "1", "1", "a" }, line ) &&
			       !parses( { "stop", "7", "3", "1", "1", more.c_str( ) }, line );
		}

		// anything off the format is refused.
		bool bad_lines_refused( ) {
			coop::sync_line_t line{ };
			const bool        strict = !parses( { "start", "7", "3", "41250" }, line ) &&
			                    !parses( { "start", "0", "3", "1", "-1" }, line ) &&
			                    !parses( { "start", "7", "3", "-5", "-1" }, line ) &&
			                    !parses( { "start", "7", "3", "1x", "-1" }, line ) &&
			                    !parses( { "split", "7", "3", "0", "1", "1", "a b" }, line ) &&
			                    !parses( { "split", "7", "3", "0", "1", "1", "%2" }, line ) &&
			                    !parses( { "split", "7", "3", "0", "1", "1", "%00" }, line ) &&
			                    !parses( { "stop", "7", "3", "1", "2", "0" }, line ) &&
			                    !parses( { "pause", "7", "3", "1" }, line ) &&
			                    !parses( { "start", "7", "3", "99999999999", "-1" }, line );

			return strict;
		}

		// every line kind round-trips, names stay one token, and anything off
		// the format is refused.
		bool test_coop_lines( ) {
			// a start line.
			coop::sync_line_t start{ };
			start.m_kind     = coop::sync_kind_t::start;
			start.m_session  = 7;
			start.m_attempt  = 3;
			start.m_tick     = 41250;
			start.m_pb_ticks = no_time;

			// a split line.
			coop::sync_line_t split{ };
			split.m_kind     = coop::sync_kind_t::split;
			split.m_session  = 7;
			split.m_attempt  = 3;
			split.m_index    = 1;
			split.m_ticks    = 612;
			split.m_pb_ticks = 650;
			copy_text( split.m_name, "Door (left): 50%" );

			// a stop line.
			coop::sync_line_t stop{ };
			stop.m_kind     = coop::sync_kind_t::stop;
			stop.m_session  = 7;
			stop.m_attempt  = 3;
			stop.m_ticks    = 1054;
			stop.m_finished = true;
			stop.m_splits   = 2;

			// each line's text.
			const bool formatted = line_is( start, "start 7 3 41250 -1" ) &&
			                       line_is( split, "split 7 3 1 612 650 Door%20%28left%29%3A%2050%25" ) &&
			                       line_is( stop, "stop 7 3 1054 1 2" );

			// it parses back, and nothing else does.
			const bool round_trip = lines_round_trip( );
			const bool strict     = bad_lines_refused( ) && split_numbers_bounded( );

			// a long name is cut at a whole character to fit the channel.
			std::memset( split.m_name, ' ', sizeof( split.m_name ) - 1 );
			split.m_name[ sizeof( split.m_name ) - 1 ] = '\0';
			char              text[ max_coop_line + 1 ];
			const std::size_t length = coop::format_sync_line( split, text, sizeof( text ) );
			const bool        cut    = length > 0 && length <= max_coop_line && coop_line_safe( text ) &&
			                 ( length - std::strlen( "split 7 3 1 612 650 " ) ) % 3 == 0;

			return formatted && round_trip && strict && cut;
		}

		// a guest of protocol 3 set every link setting before it connected,
		// so its host reads them without the engine's "unknown" line; an
		// older guest's or a stock one's are never read.
		bool test_coop_settings_known( ) {
			// every setting the link writes is on the known list.
			for( const char* name : { coop::pb_setting, coop::reset_setting, coop::spawn_setting, coop::restart_setting,
			                          coop::swap_setting } ) {
				if( std::none_of( coop_link_settings.begin( ), coop_link_settings.end( ),
				                  [ name ]( const char* known ) { return std::strcmp( known, name ) == 0; } ) )
					return false;
			}

			// the host reads them only from a partner of protocol 3 or up heard this session.
			CoopPartnerTracker coop;
			coop.frame( coop_role_t::host, false, true, 0.0f );
			const bool unknown = !coop.host_reads_settings( );
			coop.host_setting( "2" );
			const bool older = !coop.host_reads_settings( );
			coop.host_setting( "3" );
			const bool current = coop.host_reads_settings( );
			coop.frame( coop_role_t::host, false, true, 1.0f );
			coop.host_setting( "" );
			const bool cleared = !coop.host_reads_settings( );
			coop.frame( coop_role_t::guest, false, true, 2.0f );
			coop.guest_hello( coop_protocol );
			const bool guest = !coop.host_reads_settings( );

			// "0" is none to every reader: no PB, no swap message.
			std::int32_t         pb{ };
			std::int32_t         times[ 1 ]{ };
			std::size_t          count{ };
			coop::swap_message_t message{ };
			const bool           none = !coop::parse_pb_setting( coop_setting_none, coop_map, pb, times, 1, count ) &&
			                  !coop::parse_swap_setting( coop_setting_none, message );

			return coop_protocol >= coop_settings_protocol && unknown && older && current && cleared && guest && none;
		}

		// the PB setting carries the map and the times, and is only taken
		// for the chamber it names.
		bool test_coop_pb_setting( ) {
			// the map's name is escaped, so it stays one field.
			const split_t splits[]{ { "a", 300 }, { "b", no_time }, { "c", 900 } };
			char          value[ coop::max_pb_setting + 1 ];
			const bool    formatted = coop::format_pb_setting( "workshop/12/mp,x", 1200, splits, 3, value,
			                                                   sizeof( value ) ) > 0 &&
			                       text_is( value, "workshop%2F12%2Fmp%2Cx,1200,300,-1,900" );

			// it reads back, only for its own map, and broken values don't.
			std::int32_t pb{ };
			std::int32_t times[ 4 ]{ };
			std::size_t  count{ };
			const bool   parsed = coop::parse_pb_setting( value, "workshop/12/mp,x", pb, times, 4, count ) &&
			                    pb == 1200 && count == 3 && times[ 0 ] == 300 && times[ 1 ] == no_time &&
			                    times[ 2 ] == 900 &&
			                    !coop::parse_pb_setting( value, "mp_coop_doors", pb, times, 4, count ) &&
			                    coop::parse_pb_setting( "mp_coop_doors,-1", "mp_coop_doors", pb, times, 4, count ) &&
			                    pb == no_time && count == 0 &&
			                    !coop::parse_pb_setting( "", "mp_coop_doors", pb, times, 4, count ) &&
			                    !coop::parse_pb_setting( "mp_coop_doors,", "mp_coop_doors", pb, times, 4, count ) &&
			                    !coop::parse_pb_setting( "mp_coop_doors,1,x", "mp_coop_doors", pb, times, 4, count );

			// the longest setting: every split with a long time.
			split_t many[ max_store_splits ]{ };

			for( split_t& split : many )
				split.m_ticks = 1234567;

			// it still fits, and reads back as many splits as asked for.
			const std::size_t length = coop::format_pb_setting( coop_map, 1234567, many, max_store_splits, value,
			                                                    sizeof( value ) );
			const bool        fits   = length > 0 && length <= coop::max_pb_setting &&
			                  coop::parse_pb_setting( value, coop_map, pb, times, 4, count ) && count == 4;

			return formatted && parsed && fits;
		}

		bool coop_run_first_attempt( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the guest starts early and splits on its own; the host's lines then correct it.
			guest.start( 996 );  // a snapshot early: its own count rebuilt a few ticks off
			host.start( 1000 );
			host.m_timer.split( "door", 1300 );
			guest.m_timer.split( "door", 1302 );  // before the host's start arrived: its own
			const bool local = guest.m_timer.split_count( ) == 1 && !guest.m_timer.following( );
			pair.deliver_all( );
			guest.frame( 1400 );
			const bool corrected = guest.m_timer.following( ) && guest.m_timer.ticks( ) == 400 &&
			                       guest.m_timer.split_count( ) == 1 &&
			                       guest.m_timer.splits( )[ 0 ].m_split.m_ticks == 300 &&
			                       !guest.m_timer.split( "door", 1500 );

			// both split; the guest's finish waits for the host's stop.
			host.m_timer.split( "button", 1600 );
			guest.stop( 1610, 650, true );  // the guest's own ScoreboardTempUpdate comes first
			guest.frame( 1620 );
			const bool held = guest.m_timer.state( ) == timer::timer_state_t::running && guest.m_timer.ticks( ) == 650;
			host.stop( 1650, 650, true );
			pair.deliver_all( );
			const bool finished = guest.m_timer.state( ) == timer::timer_state_t::finished &&
			                      guest.m_timer.ticks( ) == 650 && guest.m_timer.split_count( ) == 2 &&
			                      text_is( guest.m_timer.splits( )[ 1 ].m_split.m_name, "button" ) &&
			                      guest.m_timer.splits( )[ 1 ].m_split.m_ticks == 600;

			// only four lines cross, none dropped.
			const bool few = host.m_sent.size( ) == 4 && host.m_link.lines( ) == 4 && guest.m_link.lines( ) == 4 &&
			                 guest.m_link.dropped( ) == 0;

			return local && corrected && held && finished && few;
		}

		bool coop_run_second_attempt( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the second attempt: the host's lines bring its PB, the guest's
			// setting brings the guest's to the host.
			host.level_end( );
			guest.level_end( );

			// both write the first attempt before the next.
			if( !host.flush( ) || !guest.flush( ) )
				return false;

			// each side now knows the other's PB.
			host.load( coop_map );
			guest.load( coop_map );
			host.start( 5000 );
			pair.deliver_all( );
			guest.frame( 5001 );  // its PB goes out after the line
			host.m_timer.split( "door", 5280 );
			pair.deliver_all( );
			const bool pbs = guest.m_link.partner_pb_ticks( ) == 650 && guest.m_link.partner_pb_split( 0 ) == 300 &&
			                 guest.m_link.partner_delta( 0 ) == -20 && host.m_link.partner_pb_ticks( ) == 650 &&
			                 host.m_link.partner_pb_split( 1 ) == 600 && host.m_link.partner_delta( 0 ) == -20 &&
			                 text_is( guest.m_setting.c_str( ), "mp_coop_doors,650,300,600" ) &&
			                 guest.m_timer.splits( )[ 0 ].m_pb_delta == -20;
			host.stop( 5600, 600, true );
			guest.stop( 5600, 600, true );
			pair.deliver_all( );

			// each store keeps the run, the guest's with the host's splits and time.
			chamber_stats_t host_stats{ };
			chamber_stats_t guest_stats{ };
			split_t         guest_splits[ max_store_splits ]{ };
			const bool      stored =
			    host.stats( host_stats ) && guest.stats( guest_stats ) && guest_stats.m_attempts == 2 &&
			    guest_stats.m_finished == 2 && guest_stats.m_pb_ticks == 600 && host_stats.m_pb_ticks == 600 &&
			    guest.m_store.pb_splits( coop_map, timer::cm_category, guest_splits, max_store_splits ) == 1 &&
			    guest_splits[ 0 ].m_ticks == 280;

			// the PB setting changed once per PB: the first attempt had none.
			return pbs && stored && guest.m_settings == 2 && host.m_settings == 2;
		}

		// a whole run: the guest's start moves to the host's tick, it can't split by its own trigger, its
		// finish waits for the host's stop, and it records the host's splits and time. the second attempt
		// shares each side's PB.
		bool test_coop_link_run( ) {
			pair_t pair;

			// a host and a guest.
			if( !pair.install( ) )
				return false;

			return coop_run_first_attempt( pair ) && coop_run_second_attempt( pair );
		}

		// the host's attempt of 70 splits on a guest of protocol: every line the host sends is one the guest reads,
		// and it finishes with the host's time and kept splits.
		bool long_attempt_follows( std::int32_t protocol, std::size_t kept ) {
			pair_t    pair;
			player_t& host   = pair.m_host;
			player_t& guest  = pair.m_guest;
			guest.m_protocol = protocol;

			if( !pair.install( ) )
				return false;

			// a split every 10 ticks, then the end.
			host.start( 1000 );
			guest.start( 1000 );

			for( std::int32_t split = 1; split <= 70; ++split )
				host.m_timer.split( ( "door " + std::to_string( split ) ).c_str( ), 1000 + 10 * split );

			guest.stop( 1800, 800, true );
			host.stop( 1800, 800, true );
			pair.deliver_all( );

			const bool read     = guest.m_link.lines( ) == host.m_sent.size( );
			const bool finished = guest.m_timer.state( ) == timer::timer_state_t::finished &&
			                      guest.m_timer.ticks( ) == 800 && guest.m_timer.split_count( ) == kept;

			if( !( read && finished ) )
				std::printf( "  protocol=%d read=%d finished=%d splits=%u\n", protocol, read, finished,
				             static_cast< unsigned >( guest.m_timer.split_count( ) ) );

			return read && finished;
		}

		bool test_coop_link_long_attempt( ) {
			return long_attempt_follows( coop_protocol, 70 ) && long_attempt_follows( coop_splits_protocol - 1, 64 );
		}

		// lines with a split number the guest can't read change nothing, and the ones after them still count.
		bool test_coop_link_unreadable( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !pair.install( ) )
				return false;

			host.start( 1000 );
			host.m_timer.split( "door", 1100 );
			pair.deliver_all( );
			guest.frame( 1200 );

			// a split and a stop past the last one.
			const std::string late    = "split 7 1 " + std::to_string( max_store_splits ) + " 5000 -1 late";
			const std::string stop    = "stop 7 1 5000 1 " + std::to_string( max_store_splits + 1 );
			const bool        refused = !pair.deliver_text( late ) && !pair.deliver_text( stop );
			const bool        kept    = guest.m_timer.state( ) == timer::timer_state_t::running &&
			                  guest.m_timer.ticks( ) == 200 && guest.m_timer.split_count( ) == 1 &&
			                  guest.m_link.dropped( ) == 0;

			// the host's own next lines.
			host.m_timer.split( "button", 1300 );
			host.stop( 1400, 400, true );
			pair.deliver_all( );

			return refused && kept && guest.m_timer.state( ) == timer::timer_state_t::finished &&
			       guest.m_timer.ticks( ) == 400 && guest.m_timer.split_count( ) == 2;
		}

		// a coop start counts for a moment and then again from zero: the guest's time goes back with the
		// host's, in the same attempt.
		bool test_coop_link_start_again( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !pair.install( ) )
				return false;

			// the first count, then the one that stays.
			host.start( 156 );
			guest.start( 158 );
			pair.deliver_all( );
			host.start( 218 );
			guest.start( 220 );
			pair.deliver_all( );

			// both show the same time.
			host.frame( 318 );
			guest.frame( 318 );
			const bool same  = host.m_timer.ticks( ) == 100 && guest.m_timer.ticks( ) == 100;
			const bool sends = host.m_sent.size( ) == 2 && guest.m_link.dropped( ) == 0;

			// one attempt each, with the host's time.
			host.m_timer.split( "door", 418 );
			host.stop( 518, 300, true );
			guest.stop( 520, 300, true );
			pair.deliver_all( );

			chamber_stats_t stats{ };
			const bool      stored = guest.flush( ) && guest.stats( stats ) && stats.m_attempts == 1 &&
			                    stats.m_finished == 1 && stats.m_pb_ticks == 300;

			return same && sends && stored && guest.m_timer.splits( )[ 0 ].m_split.m_ticks == 200;
		}

		// the two starts of an attempt that arrive swapped: the later one stays.
		bool test_coop_link_starts_swapped( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !pair.install( ) )
				return false;

			host.start( 156 );
			host.start( 218 );
			const bool taken = pair.deliver( 1 ) && pair.deliver( 0 );
			guest.frame( 318 );

			return taken && guest.m_timer.following( ) && guest.m_timer.ticks( ) == 100;
		}

		// a restart in the middle of an attempt: the new start is the next attempt's, never a second one of
		// the old.
		bool test_coop_link_restart_midway( ) {
			pair_t    pair;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			if( !pair.install( ) )
				return false;

			host.start( 100 );
			host.m_events.dispatch( restart_event_t{ coop_map, 200 } );
			host.start( 300 );
			pair.deliver_all( );
			guest.frame( 350 );

			// the first attempt's start and stop, then the second's start.
			const bool lines = host.m_sent.size( ) == 3 && host.m_sent[ 0 ].find( " 1 100 " ) != std::string::npos &&
			                   host.m_sent[ 1 ].rfind( "stop ", 0 ) == 0 &&
			                   host.m_sent[ 2 ].find( " 2 300 " ) != std::string::npos;

			return lines && guest.m_timer.ticks( ) == 50;
		}

		// lines that come out of order still apply in order: a split waits
		// for the start, the stop for every split; a start that comes while
		// the guest still loads waits for its level.
		bool test_coop_link_reorder( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// a whole run on the host: a start, two splits, a stop.
			host.start( 200 );
			host.m_timer.split( "a", 300 );
			host.m_timer.split( "b", 450 );
			host.stop( 600, 400, true );
			const bool sent = host.m_sent.size( ) == 4;

			// delivered backwards: nothing applies until the start.
			pair.deliver( 3 );
			pair.deliver( 2 );
			const bool waiting = guest.m_timer.state( ) == timer::timer_state_t::idle;
			pair.deliver( 1 );
			pair.deliver( 0 );
			const bool applied = guest.m_timer.state( ) == timer::timer_state_t::finished &&
			                     guest.m_timer.ticks( ) == 400 && guest.m_timer.split_count( ) == 2 &&
			                     text_is( guest.m_timer.splits( )[ 0 ].m_split.m_name, "a" ) &&
			                     guest.m_timer.splits( )[ 1 ].m_split.m_ticks == 250;

			// the next attempt's start reaches a guest still loading the level.
			host.level_end( );
			guest.level_end( );
			host.load( coop_map );
			host.start( 900 );
			pair.deliver( 4 );
			const bool loading = guest.m_timer.state( ) == timer::timer_state_t::finished;
			guest.load( coop_map );
			guest.frame( 960 );
			const bool started = guest.m_timer.state( ) == timer::timer_state_t::running &&
			                     guest.m_timer.following( ) && guest.m_timer.ticks( ) == 60;

			return sent && waiting && applied && loading && started;
		}

		// a line for an older attempt, or for one whose level already ended,
		// is dropped and changes nothing.
		bool test_coop_link_late( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the host restarts and starts again while the first split is held back.
			host.start( 100 );
			host.m_timer.split( "a", 200 );                              // line 1, held back
			host.m_events.dispatch( restart_event_t{ coop_map, 250 } );  // line 2: stop, reset
			host.start( 300 );                                           // line 3
			pair.deliver( 0 );
			pair.deliver( 3 );
			const bool second = guest.m_timer.state( ) == timer::timer_state_t::running &&
			                    guest.m_timer.split_count( ) == 0;
			const bool stale = !pair.deliver( 1 ) && !pair.deliver( 2 ) && guest.m_link.dropped( ) == 2 &&
			                   guest.m_timer.state( ) == timer::timer_state_t::running &&
			                   guest.m_timer.split_count( ) == 0;

			// the level ends on both; the host's stop for it comes after.
			host.m_timer.split( "a", 400 );  // line 4
			pair.deliver( 4 );
			host.level_end( );  // line 5: stop, reset
			guest.level_end( );
			const bool closed = guest.m_timer.state( ) == timer::timer_state_t::idle && !pair.deliver( 5 ) &&
			                    guest.m_link.dropped( ) == 3;

			// a new local attempt isn't ended by the old attempt's stop.
			guest.load( coop_map );
			guest.start( 900 );
			const bool kept = !pair.deliver( 5 ) && guest.m_timer.state( ) == timer::timer_state_t::running &&
			                  !guest.m_timer.following( );

			return second && stale && closed && kept;
		}

		// a disconnect mid-run: the host stops sending, the guest's attempt
		// ends with its level, and a partner known only mid-attempt still
		// gets that attempt from its start.
		bool test_coop_link_disconnect( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the guest drops mid-run: the host sends nothing more.
			host.start( 100 );
			guest.start( 102 );
			pair.deliver_all( );
			host.m_partner = coop_partner_t::unknown;  // the guest dropped
			host.m_timer.split( "a", 300 );
			host.stop( 400, 300, false );
			const bool silent = host.m_sent.size( ) == 1;

			// the guest's level ends: an unfinished attempt.
			guest.m_role = coop_role_t::none;
			guest.level_end( );
			chamber_stats_t stats{ };
			const bool      ended = guest.m_timer.state( ) == timer::timer_state_t::idle && guest.stats( stats ) &&
			                   stats.m_attempts == 1 && stats.m_finished == 0;

			// the guest comes back; the host knows it again only after the start.
			guest.m_role = coop_role_t::guest;
			guest.load( coop_map );
			host.level_end( );
			host.load( coop_map );
			host.start( 1000 );
			guest.start( 1003 );
			const bool unknown = host.m_sent.size( ) == 1;
			host.m_partner     = coop_partner_t::p2sr;
			host.m_timer.split( "a", 1200 );
			pair.deliver_all( );
			guest.frame( 1210 );
			const bool caught_up = host.m_sent.size( ) == 3 && guest.m_timer.following( ) &&
			                       guest.m_timer.ticks( ) == 210 && guest.m_timer.split_count( ) == 1 &&
			                       guest.m_timer.splits( )[ 0 ].m_split.m_ticks == 200;

			// an attempt the guest never got the start of stays its own.
			host.level_end( );  // the stop of the last one
			guest.level_end( );
			host.load( coop_map );
			guest.load( coop_map );
			const std::size_t before = host.m_sent.size( );
			host.m_partner           = coop_partner_t::unknown;
			host.start( 2000 );
			host.m_partner = coop_partner_t::p2sr;
			host.stop( 2300, 300, true );
			const bool none = before == 4 && host.m_sent.size( ) == before;

			return silent && ended && unknown && caught_up && none;
		}

		// with a stock partner nothing is sent or set, and a guest without the
		// hello times alone: its own splits and finish count.
		bool test_coop_link_stock( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			host.m_partner  = coop_partner_t::stock;
			guest.m_partner = coop_partner_t::unknown;

			// the host's run sends and sets nothing.
			host.start( 100 );
			host.m_timer.split( "a", 200 );
			host.stop( 300, 200, true );
			const bool silent = host.m_sends == 0 && host.m_settings == 0 && host.m_sent.empty( );

			// the guest ignores a line and times alone.
			guest.start( 103 );
			const bool ignored = !pair.deliver_text( "start 7 1 100 -1" ) && guest.m_link.lines( ) == 0;

			const bool local = guest.m_timer.split( "a", 205 ) && guest.m_timer.splits( )[ 0 ].m_split.m_ticks == 102 &&
			                   !guest.m_timer.following( );
			guest.stop( 305, 200, true );
			const bool alone = guest.m_timer.state( ) == timer::timer_state_t::finished &&
			                   guest.m_timer.ticks( ) == 200 && guest.m_settings == 0;

			// switched off, a linked pair times alone too.
			pair_t off;

			if( !off.install( ) )
				return false;

			// with the link off nothing is sent or taken.
			off.m_host.m_link.switch_to( false );
			off.m_guest.m_link.switch_to( false );
			off.m_host.start( 100 );
			const bool quiet = off.m_host.m_sends == 0 && !off.deliver_text( "start 7 1 100 -1" );

			return silent && ignored && local && alone && quiet;
		}

		// the guest's frames for this long.
		void guest_looks( player_t& guest, float seconds ) {
			for( float elapsed = 0.0f; elapsed < seconds; elapsed += 0.016f )
				guest.frame( 1 );
		}

		// the progress reset: the guest takes the host's line and answers on its next frame, and the host reads
		// the answer for that request only. a stock guest gets nothing, and anything off the format is refused.
		bool test_coop_reset_progress( ) {
			// the line's text, both ways.
			coop::sync_line_t line{ };
			line.m_kind          = coop::sync_kind_t::reset_progress;
			line.m_session       = 7;
			line.m_attempt       = 2;
			const bool formatted = line_is( line, "reset_progress 7 2" ) &&
			                       parses( { "reset_progress", "7", "2" }, line ) &&
			                       line.m_kind == coop::sync_kind_t::reset_progress && line.m_attempt == 2 &&
			                       !parses( { "reset_progress", "7" }, line ) &&
			                       !parses( { "reset_progress", "7", "2", "1" }, line ) &&
			                       !parses( { "reset_progress", "7", "0" }, line );

			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// a reset crosses.
			const bool sent = host.m_link.send_reset( 1 ) && host.m_sent.size( ) == 1 &&
			                  host.m_sent[ 0 ] == "reset_progress 7 1" && host.m_reset == "7.1";
			const bool waiting = !host.m_link.reset_confirmed( 1 );
			const bool taken   = pair.deliver( 0 ) && guest.m_reset.empty( );
			guest.frame( 1 );
			const bool told   = guest.m_resets == 1 && guest.m_reset == "7.1";
			const bool answer = host.m_link.reset_confirmed( 1 ) && !host.m_link.reset_confirmed( 2 ) &&
			                    !guest.m_link.reset_confirmed( 1 );

			// a guest whose game keeps showing old progress looks for two seconds, and doesn't confirm it.
			guest.m_cleared  = false;
			const bool asked = host.m_link.send_reset( 3 ) && pair.deliver( 1 );
			guest_looks( guest, 2.1f );
			const bool kept = asked && guest.m_resets == 2 && !host.m_link.reset_confirmed( 3 );

			// both answer with the shared timer off, too.
			host.m_link.switch_to( false );
			guest.m_link.switch_to( false );
			guest.m_cleared  = true;
			const bool third = host.m_link.send_reset( 4 ) && pair.deliver( 2 );
			guest.frame( 2 );
			const bool off = third && guest.m_resets == 3 && host.m_link.reset_confirmed( 4 );
			host.m_link.switch_to( true );
			guest.m_link.switch_to( true );

			// a guest never sends one, and a host's line reaches no host.
			const bool one_way =
			    !guest.m_link.send_reset( 1 ) &&
			    !host.m_link.receive( 3, std::vector< const char* >{ "reset_progress", "7", "1" }.data( ) );

			// a stock guest: nothing goes out and nothing is confirmed.
			pair_t stock;

			if( !stock.install( ) )
				return false;

			// the host sees a stock guest, which has heard no hello.
			stock.m_host.m_partner  = coop_partner_t::stock;
			stock.m_guest.m_partner = coop_partner_t::unknown;
			const bool silent       = !stock.m_host.m_link.send_reset( 1 ) && stock.m_host.m_sent.empty( ) &&
			                    !stock.m_host.m_link.reset_confirmed( 1 ) &&
			                    !stock.deliver_text( "reset_progress 7 1" ) && stock.m_guest.m_resets == 0;

			return formatted && sent && waiting && taken && told && answer && kept && off && one_way && silent;
		}

		// the host's line can come before the guest's game took the new values: it confirms once they are there, and the
		// guest is told once.
		bool test_coop_link_late_reset( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			guest.m_cleared = false;

			if( !host.m_link.send_reset( 1 ) || !pair.deliver( 0 ) )
				return false;

			guest_looks( guest, 0.5f );
			const bool quiet = guest.m_resets == 0 && !host.m_link.reset_confirmed( 1 );

			guest.m_cleared = true;
			guest_looks( guest, 3.0f );

			return quiet && guest.m_resets == 1 && host.m_link.reset_confirmed( 1 );
		}

		// the guest's synced final time is the official one: recorded coop board times (centiseconds) show
		// to the centisecond on the guest after the host's finish crosses the link.
		bool test_coop_final_time( ) {
			const std::string           board = read_text( fixture_path( "fixtures/leaderboard/map_coop_47825.json" ) );
			std::vector< std::int32_t > recorded;

			// read the recorded times.
			for( std::size_t at = board.find( "\"score\":" ); at != std::string::npos;
			     at             = board.find( "\"score\":", at + 1 ) )
                recorded.push_back( std::atoi( board.c_str( ) + at + 8 ) );

			// and the cents a float sum can lose: 5t/3 whole for t = 3, 6, 600.
			recorded.push_back( 5 );
			recorded.push_back( 10 );
			recorded.push_back( 1000 );

			// the fixture had times to test.
			if( recorded.size( ) < 8 )
				return false;

			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t&    host  = pair.m_host;
			player_t&    guest = pair.m_guest;
			std::int32_t tick  = 1000;

			// each time survives the sync tick for tick.
			for( const std::int32_t centiseconds : recorded ) {
				const std::int32_t ticks = ticks_from_centiseconds( centiseconds, host.m_state.m_interval_per_tick );
				host.start( tick );
				guest.start( tick + 2 );
				pair.deliver_all( );
				host.stop( tick + ticks, ticks, true );
				guest.stop( tick + ticks + 2,
				            ticks_from_centiseconds( centiseconds, guest.m_state.m_interval_per_tick ), true );
				pair.deliver_all( );

				if( guest.m_timer.state( ) != timer::timer_state_t::finished ||
				    guest.m_timer.ticks( ) != host.m_timer.ticks( ) ||
				    ticks_to_centiseconds( guest.m_timer.ticks( ), guest.m_timer.interval_per_tick( ) ) !=
				        centiseconds ) {
					std::printf( "  %d cs: guest %d ticks\n", centiseconds, guest.m_timer.ticks( ) );
					return false;
				}

				tick += ticks + 1000;
				host.level_end( );
				guest.level_end( );
				host.load( coop_map );
				guest.load( coop_map );
			}

			return true;
		}

		constexpr test_t tests[]{
		    { "coop lines", test_coop_lines },
		    { "coop pb setting", test_coop_pb_setting },
		    { "coop settings known", test_coop_settings_known },
		    { "coop link run", test_coop_link_run },
		    { "coop link long attempt", test_coop_link_long_attempt },
		    { "coop link unreadable", test_coop_link_unreadable },
		    { "coop link start again", test_coop_link_start_again },
		    { "coop link starts swapped", test_coop_link_starts_swapped },
		    { "coop link restart midway", test_coop_link_restart_midway },
		    { "coop link reorder", test_coop_link_reorder },
		    { "coop link late", test_coop_link_late },
		    { "coop link disconnect", test_coop_link_disconnect },
		    { "coop link stock", test_coop_link_stock },
		    { "coop reset progress", test_coop_reset_progress },
		    { "coop reset progress late", test_coop_link_late_reset },
		    { "coop final time", test_coop_final_time },
		};
	}

	const add_tests_t add{ tests };
}
