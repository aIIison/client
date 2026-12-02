#include "coop/coop_link.h"
#include "coop/robot_switch.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"
#include "timer/timer.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		constexpr const char* coop_map{ "mp_coop_doors" };

		// one coop player on the client: its own events, store, timer and
		// link, and its end of a fake channel. the host's lines queue in
		// m_sent until the test delivers them, in any order it likes.
		struct player_t {
			TempFolder      m_folder{ "coop" };
			Events          m_events;
			Store           m_store;
			timer::Timer    m_timer;
			coop::Link      m_link;
			fullgame::Timer m_fullgame;  // installed after the link, as in the client
			game_state_t    m_state{ };
			std::uint64_t   m_frame{ };
			coop_role_t     m_role{ coop_role_t::none };
			coop_partner_t  m_partner{ coop_partner_t::p2sr };
			player_t*       m_other{ };

			std::vector< std::string > m_sent;       // lines the host's link sent
			std::size_t                m_sends{ };   // every send it tried, sent or not
			std::string                m_setting;    // its p2sr_coop_pb
			std::string                m_reset;      // its p2sr_coop_reset
			std::size_t                m_resets{ };  // the link's reset listener calls
			std::size_t                m_settings{ };

			static std::int64_t fixed_clock( ) {
				return 1700000000;
			}

			bool install( coop_role_t role ) {
				m_role                      = role;
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				m_state.m_challenge_mode    = true;
				m_state.m_coop_role         = role;

				coop::link_sources_t sources{ };
				sources.m_events  = &m_events;
				sources.m_timer   = &m_timer;
				sources.m_context = this;
				sources.m_session = 7;
				sources.m_role    = []( void* context ) {
                    return static_cast< player_t* >( context )->m_role;
				};
				sources.m_partner = []( void* context ) {
					return static_cast< player_t* >( context )->m_partner;
				};
				// as the engine bridge: only a host whose guest runs P2SR sends.
				sources.m_send = []( void* context, const char* line ) {
					auto& player = *static_cast< player_t* >( context );
					++player.m_sends;
					if( player.m_role != coop_role_t::host || player.m_partner != coop_partner_t::p2sr || !coop_line_safe( line ) )
						return false;
					player.m_sent.emplace_back( line );
					return true;
				};
				sources.m_set_setting = []( void* context, const char* name, const char* value ) {
					auto& player = *static_cast< player_t* >( context );
					++player.m_settings;
					if( player.m_partner != coop_partner_t::p2sr || !coop_line_safe( value ) )
						return false;
					if( std::strcmp( name, coop::pb_setting ) == 0 )
						player.m_setting = value;
					else if( std::strcmp( name, coop::reset_setting ) == 0 )
						player.m_reset = value;
					else
						return false;
					return true;
				};
				sources.m_partner_setting = []( void* context, const char* name ) {
					const auto& player = *static_cast< const player_t* >( context );
					if( player.m_role != coop_role_t::host || !player.m_other )
						return "";
					return std::strcmp( name, coop::reset_setting ) == 0 ? player.m_other->m_reset.c_str( ) : player.m_other->m_setting.c_str( );
				};

				sources.m_fullgame = &m_fullgame;
				m_link.set_reset_listener(
				    []( void* context ) {
					    ++static_cast< player_t* >( context )->m_resets;
				    },
				    this );
				return m_store.open( m_folder.path( ) ) && m_timer.install( { &m_events, &m_store, &fixed_clock } ) && m_link.install( sources ) &&
				       m_fullgame.install( { &m_events, &m_store, nullptr, &fixed_clock } );
			}

			void load( const char* map ) {
				copy_text( m_state.m_map, map );
				m_events.dispatch( map_loaded_event_t{ map } );
				m_events.dispatch( level_start_event_t{ map, m_state.m_tick } );
			}

			void level_end( ) {
				m_events.dispatch( level_end_event_t{ m_state.m_map, m_state.m_tick } );
			}

			// the coop level timing events (#395), as the engine bridge fires them.
			void resume( std::int32_t tick ) {
				frame( tick );
				m_events.dispatch( coop_level_resume_event_t{ m_state.m_map, tick } );
			}

			void transition( std::int32_t tick ) {
				frame( tick );
				m_events.dispatch( coop_level_transition_event_t{ m_state.m_map, tick } );
			}

			void frame( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}

			// the game's own CM timer, as the engine bridge reports it.
			void start( std::int32_t tick ) {
				frame( tick );
				m_events.dispatch( cm_timer_start_event_t{ tick } );
			}

			void stop( std::int32_t tick, std::int32_t ticks, bool finished ) {
				frame( tick );
				m_events.dispatch( cm_timer_stop_event_t{ tick, ticks, finished } );
			}

			// the store's writes land on its worker; reopening waits for them.
			bool flush( ) {
				m_store.close( );
				return m_store.open( m_folder.path( ) );
			}

			// the attempts this player's store holds for the chamber.
			bool stats( chamber_stats_t& stats ) {
				return flush( ) && m_store.chamber( coop_map, timer::cm_category, stats );
			}
		};

		// a host and a guest both on the client, in the same chamber.
		struct pair_t {
			player_t m_host;
			player_t m_guest;

			bool install( ) {
				m_host.m_other  = &m_guest;
				m_guest.m_other = &m_host;
				if( !m_host.install( coop_role_t::host ) || !m_guest.install( coop_role_t::guest ) )
					return false;
				m_host.load( coop_map );
				m_guest.load( coop_map );
				return true;
			}

			// the line the host sent at index, as the guest's command gets it:
			// split on spaces after "p2sr_coop_sync".
			bool deliver( std::size_t index ) {
				return index < m_host.m_sent.size( ) && deliver_text( m_host.m_sent[ index ] );
			}

			bool deliver_text( const std::string& line ) {
				std::vector< std::string > words;
				std::size_t                begin{ };
				while( begin <= line.size( ) ) {
					const std::size_t end = line.find( ' ', begin );
					words.push_back( line.substr( begin, end == std::string::npos ? std::string::npos : end - begin ) );
					if( end == std::string::npos )
						break;
					begin = end + 1;
				}

				std::vector< const char* > arguments;
				for( const std::string& word : words )
					arguments.push_back( word.c_str( ) );
				return m_guest.m_link.receive( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ) );
			}

			// every line not delivered yet, in order.
			std::size_t m_delivered{ };
			void        deliver_all( ) {
                for( ; m_delivered < m_host.m_sent.size( ); ++m_delivered )
                    deliver( m_delivered );
			}
		};

		bool line_is( const coop::sync_line_t& line, const char* expected ) {
			char text[ max_coop_line + 1 ];
			return coop::format_sync_line( line, text, sizeof( text ) ) == std::strlen( expected ) && text_is( text, expected ) && coop_line_safe( text );
		}

		bool parses( std::vector< const char* > arguments, coop::sync_line_t& line ) {
			return coop::parse_sync_line( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ), line );
		}

		// every line kind round-trips, names stay one token, and anything off
		// the format is refused.
		bool test_coop_lines( ) {
			coop::sync_line_t start{ };
			start.m_kind     = coop::sync_kind_t::start;
			start.m_session  = 7;
			start.m_attempt  = 3;
			start.m_tick     = 41250;
			start.m_pb_ticks = no_time;

			coop::sync_line_t split{ };
			split.m_kind     = coop::sync_kind_t::split;
			split.m_session  = 7;
			split.m_attempt  = 3;
			split.m_index    = 1;
			split.m_ticks    = 612;
			split.m_pb_ticks = 650;
			copy_text( split.m_name, "Door (left): 50%" );

			coop::sync_line_t stop{ };
			stop.m_kind     = coop::sync_kind_t::stop;
			stop.m_session  = 7;
			stop.m_attempt  = 3;
			stop.m_ticks    = 1054;
			stop.m_finished = true;
			stop.m_splits   = 2;

			const bool formatted = line_is( start, "start 7 3 41250 -1" ) && line_is( split, "split 7 3 1 612 650 Door%20%28left%29%3A%2050%25" ) && line_is( stop, "stop 7 3 1054 1 2" );

			coop::sync_line_t line{ };
			const bool        round_trip = parses( { "split", "7", "3", "1", "612", "650", "Door%20%28left%29%3A%2050%25" }, line ) && line.m_kind == coop::sync_kind_t::split &&
			                        line.m_index == 1 && line.m_ticks == 612 && line.m_pb_ticks == 650 && text_is( line.m_name, "Door (left): 50%" ) &&
			                        parses( { "start", "7", "3", "41250", "-1" }, line ) && line.m_tick == 41250 && line.m_pb_ticks == no_time &&
			                        parses( { "stop", "4294967295", "3", "1054", "0", "2" }, line ) && line.m_session == 4294967295u && !line.m_finished && line.m_splits == 2;

			const bool strict = !parses( { "start", "7", "3", "41250" }, line ) && !parses( { "start", "0", "3", "1", "-1" }, line ) && !parses( { "start", "7", "3", "-5", "-1" }, line ) &&
			                    !parses( { "start", "7", "3", "1x", "-1" }, line ) && !parses( { "split", "7", "3", "64", "1", "1", "a" }, line ) &&
			                    !parses( { "split", "7", "3", "0", "1", "1", "a b" }, line ) && !parses( { "split", "7", "3", "0", "1", "1", "%2" }, line ) &&
			                    !parses( { "split", "7", "3", "0", "1", "1", "%00" }, line ) && !parses( { "stop", "7", "3", "1", "2", "0" }, line ) &&
			                    !parses( { "stop", "7", "3", "1", "1", "65" }, line ) && !parses( { "pause", "7", "3", "1" }, line ) && !parses( { "start", "7", "3", "99999999999", "-1" }, line );

			// a long name is cut at a whole character to fit the channel.
			std::memset( split.m_name, ' ', sizeof( split.m_name ) - 1 );
			split.m_name[ sizeof( split.m_name ) - 1 ] = '\0';
			char              text[ max_coop_line + 1 ];
			const std::size_t length = coop::format_sync_line( split, text, sizeof( text ) );
			const bool        cut    = length > 0 && length <= max_coop_line && coop_line_safe( text ) && ( length - std::strlen( "split 7 3 1 612 650 " ) ) % 3 == 0;

			return formatted && round_trip && strict && cut;
		}

		// the PB setting carries the map and the times, and is only taken
		// for the chamber it names.
		bool test_coop_pb_setting( ) {
			const split_t splits[]{ { "a", 300 }, { "b", no_time }, { "c", 900 } };
			char          value[ coop::max_pb_setting + 1 ];
			const bool    formatted = coop::format_pb_setting( "workshop/12/mp,x", 1200, splits, 3, value, sizeof( value ) ) > 0 && text_is( value, "workshop%2F12%2Fmp%2Cx,1200,300,-1,900" );

			std::int32_t pb{ };
			std::int32_t times[ 4 ]{ };
			std::size_t  count{ };
			const bool   parsed = coop::parse_pb_setting( value, "workshop/12/mp,x", pb, times, 4, count ) && pb == 1200 && count == 3 && times[ 0 ] == 300 && times[ 1 ] == no_time &&
			                    times[ 2 ] == 900 && !coop::parse_pb_setting( value, "mp_coop_doors", pb, times, 4, count ) &&
			                    coop::parse_pb_setting( "mp_coop_doors,-1", "mp_coop_doors", pb, times, 4, count ) && pb == no_time && count == 0 &&
			                    !coop::parse_pb_setting( "", "mp_coop_doors", pb, times, 4, count ) && !coop::parse_pb_setting( "mp_coop_doors,", "mp_coop_doors", pb, times, 4, count ) &&
			                    !coop::parse_pb_setting( "mp_coop_doors,1,x", "mp_coop_doors", pb, times, 4, count );

			// as many split times as fit the setting.
			split_t many[ max_store_splits ]{ };
			for( split_t& split : many )
				split.m_ticks = 1234567;
			const std::size_t length = coop::format_pb_setting( coop_map, 1234567, many, max_store_splits, value, sizeof( value ) );
			const bool        fits   = length > 0 && length <= coop::max_pb_setting && coop::parse_pb_setting( value, coop_map, pb, times, 4, count ) && count == 4;

			return formatted && parsed && fits;
		}

		// a whole run: the guest's own start comes first and is moved to the
		// host's tick, its own trigger can't split, its own finish waits for
		// the host's stop, and it records the host's splits and time. the
		// second attempt shares each side's PB.
		bool test_coop_link_run( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			guest.start( 996 );  // a snapshot early: its own count rebuilt a few ticks off
			host.start( 1000 );
			host.m_timer.split( "door", 1300 );
			guest.m_timer.split( "door", 1302 );  // before the host's start arrived: its own
			const bool local = guest.m_timer.split_count( ) == 1 && !guest.m_timer.following( );
			pair.deliver_all( );
			guest.frame( 1400 );
			const bool corrected = guest.m_timer.following( ) && guest.m_timer.ticks( ) == 400 && guest.m_timer.split_count( ) == 1 &&
			                       guest.m_timer.splits( )[ 0 ].m_split.m_ticks == 300 && !guest.m_timer.split( "door", 1500 );

			host.m_timer.split( "button", 1600 );
			guest.stop( 1610, 650, true );  // the guest's own ScoreboardTempUpdate comes first
			guest.frame( 1620 );
			const bool held = guest.m_timer.state( ) == timer::timer_state_t::running && guest.m_timer.ticks( ) == 650;
			host.stop( 1650, 650, true );
			pair.deliver_all( );
			const bool finished = guest.m_timer.state( ) == timer::timer_state_t::finished && guest.m_timer.ticks( ) == 650 && guest.m_timer.split_count( ) == 2 &&
			                      text_is( guest.m_timer.splits( )[ 1 ].m_split.m_name, "button" ) && guest.m_timer.splits( )[ 1 ].m_split.m_ticks == 600;
			const bool few = host.m_sent.size( ) == 4 && host.m_link.lines( ) == 4 && guest.m_link.lines( ) == 4 && guest.m_link.dropped( ) == 0;
			if( !local || !corrected || !held || !finished || !few )
				return false;

			// the second attempt: the host's lines bring its PB, the guest's
			// setting brings the guest's to the host.
			host.level_end( );
			guest.level_end( );
			if( !host.flush( ) || !guest.flush( ) )
				return false;
			host.load( coop_map );
			guest.load( coop_map );
			host.start( 5000 );
			pair.deliver_all( );
			host.m_timer.split( "door", 5280 );
			pair.deliver_all( );
			const bool pbs = guest.m_link.partner_pb_ticks( ) == 650 && guest.m_link.partner_pb_split( 0 ) == 300 && guest.m_link.partner_delta( 0 ) == -20 &&
			                 host.m_link.partner_pb_ticks( ) == 650 && host.m_link.partner_pb_split( 1 ) == 600 && host.m_link.partner_delta( 0 ) == -20 &&
			                 text_is( guest.m_setting.c_str( ), "mp_coop_doors,650,300,600" ) && guest.m_timer.splits( )[ 0 ].m_pb_delta == -20;
			host.stop( 5600, 600, true );
			guest.stop( 5600, 600, true );
			pair.deliver_all( );

			chamber_stats_t host_stats{ };
			chamber_stats_t guest_stats{ };
			split_t         guest_splits[ max_store_splits ]{ };
			const bool      stored = host.stats( host_stats ) && guest.stats( guest_stats ) && guest_stats.m_attempts == 2 && guest_stats.m_finished == 2 &&
			                    guest_stats.m_pb_ticks == 600 && host_stats.m_pb_ticks == 600 &&
			                    guest.m_store.pb_splits( coop_map, timer::cm_category, guest_splits, max_store_splits ) == 1 && guest_splits[ 0 ].m_ticks == 280;

			// the PB setting changed once per PB: the first attempt had none.
			return pbs && stored && guest.m_settings == 2 && host.m_settings == 2;
		}

		// lines that come out of order still apply in order: a split waits
		// for the start, the stop for every split; a start that comes while
		// the guest still loads waits for its level.
		bool test_coop_link_reorder( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			host.start( 200 );
			host.m_timer.split( "a", 300 );
			host.m_timer.split( "b", 450 );
			host.stop( 600, 400, true );
			const bool sent = host.m_sent.size( ) == 4;

			pair.deliver( 3 );
			pair.deliver( 2 );
			const bool waiting = guest.m_timer.state( ) == timer::timer_state_t::idle;
			pair.deliver( 1 );
			pair.deliver( 0 );
			const bool applied = guest.m_timer.state( ) == timer::timer_state_t::finished && guest.m_timer.ticks( ) == 400 && guest.m_timer.split_count( ) == 2 &&
			                     text_is( guest.m_timer.splits( )[ 0 ].m_split.m_name, "a" ) && guest.m_timer.splits( )[ 1 ].m_split.m_ticks == 250;

			// the next attempt's start reaches a guest still loading the level.
			host.level_end( );
			guest.level_end( );
			host.load( coop_map );
			host.start( 900 );
			pair.deliver( 4 );
			const bool loading = guest.m_timer.state( ) == timer::timer_state_t::finished;
			guest.load( coop_map );
			guest.frame( 960 );
			const bool started = guest.m_timer.state( ) == timer::timer_state_t::running && guest.m_timer.following( ) && guest.m_timer.ticks( ) == 60;

			return sent && waiting && applied && loading && started;
		}

		// a line for an older attempt, or for one whose level already ended,
		// is dropped and changes nothing.
		bool test_coop_link_late( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			host.start( 100 );
			host.m_timer.split( "a", 200 );                              // line 1, held back
			host.m_events.dispatch( restart_event_t{ coop_map, 250 } );  // line 2: stop, reset
			host.start( 300 );                                           // line 3
			pair.deliver( 0 );
			pair.deliver( 3 );
			const bool second = guest.m_timer.state( ) == timer::timer_state_t::running && guest.m_timer.split_count( ) == 0;
			const bool stale  = !pair.deliver( 1 ) && !pair.deliver( 2 ) && guest.m_link.dropped( ) == 2 && guest.m_timer.state( ) == timer::timer_state_t::running &&
			                   guest.m_timer.split_count( ) == 0;

			// the level ends on both; the host's stop for it comes after.
			host.m_timer.split( "a", 400 );  // line 4
			pair.deliver( 4 );
			host.level_end( );  // line 5: stop, reset
			guest.level_end( );
			const bool closed = guest.m_timer.state( ) == timer::timer_state_t::idle && !pair.deliver( 5 ) && guest.m_link.dropped( ) == 3;

			// a new local attempt isn't ended by the old attempt's stop.
			guest.load( coop_map );
			guest.start( 900 );
			const bool kept = !pair.deliver( 5 ) && guest.m_timer.state( ) == timer::timer_state_t::running && !guest.m_timer.following( );

			return second && stale && closed && kept;
		}

		// a disconnect mid-run: the host stops sending, the guest's attempt
		// ends with its level, and a partner known only mid-attempt still
		// gets that attempt from its start.
		bool test_coop_link_disconnect( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			host.start( 100 );
			guest.start( 102 );
			pair.deliver_all( );
			host.m_partner = coop_partner_t::unknown;  // the guest dropped
			host.m_timer.split( "a", 300 );
			host.stop( 400, 300, false );
			const bool silent = host.m_sent.size( ) == 1;

			guest.m_role = coop_role_t::none;
			guest.level_end( );
			chamber_stats_t stats{ };
			const bool      ended = guest.m_timer.state( ) == timer::timer_state_t::idle && guest.stats( stats ) && stats.m_attempts == 1 && stats.m_finished == 0;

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
			const bool caught_up = host.m_sent.size( ) == 3 && guest.m_timer.following( ) && guest.m_timer.ticks( ) == 210 && guest.m_timer.split_count( ) == 1 &&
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
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			host.m_partner  = coop_partner_t::stock;
			guest.m_partner = coop_partner_t::unknown;

			host.start( 100 );
			host.m_timer.split( "a", 200 );
			host.stop( 300, 200, true );
			const bool silent = host.m_sends == 0 && host.m_settings == 0 && host.m_sent.empty( );

			// a line that reaches a guest without the hello is ignored.
			guest.start( 103 );
			const bool ignored = !pair.deliver_text( "start 7 1 100 -1" ) && guest.m_link.lines( ) == 0;
			const bool local   = guest.m_timer.split( "a", 205 ) && guest.m_timer.splits( )[ 0 ].m_split.m_ticks == 102 && !guest.m_timer.following( );
			guest.stop( 305, 200, true );
			const bool alone = guest.m_timer.state( ) == timer::timer_state_t::finished && guest.m_timer.ticks( ) == 200 && guest.m_settings == 0;

			// switched off, a linked pair times alone too.
			pair_t off;
			if( !off.install( ) )
				return false;
			off.m_host.m_link.set_enabled( false );
			off.m_guest.m_link.set_enabled( false );
			off.m_host.start( 100 );
			const bool quiet = off.m_host.m_sends == 0 && !off.deliver_text( "start 7 1 100 -1" );

			return silent && ignored && local && alone && quiet;
		}

		// the progress reset (#399): the host's line round-trips, the guest
		// answers in its setting and its lobby hears of it, the host reads
		// the answer for that request only; a stock guest gets nothing, and
		// anything off the format is refused, as an older client refuses
		// the kind.
		bool test_coop_reset_progress( ) {
			coop::sync_line_t line{ };
			line.m_kind          = coop::sync_kind_t::reset_progress;
			line.m_session       = 7;
			line.m_attempt       = 2;
			const bool formatted = line_is( line, "reset_progress 7 2" ) && parses( { "reset_progress", "7", "2" }, line ) &&
			                       line.m_kind == coop::sync_kind_t::reset_progress && line.m_attempt == 2 && !parses( { "reset_progress", "7" }, line ) &&
			                       !parses( { "reset_progress", "7", "2", "1" }, line ) && !parses( { "reset_progress", "7", "0" }, line );

			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			const bool sent    = host.m_link.send_reset( 1 ) && host.m_sent.size( ) == 1 && host.m_sent[ 0 ] == "reset_progress 7 1" && host.m_reset == "7.1";
			const bool waiting = !host.m_link.reset_confirmed( 1 );
			const bool taken   = pair.deliver( 0 ) && guest.m_resets == 1 && guest.m_reset == "7.1";
			const bool answer  = host.m_link.reset_confirmed( 1 ) && !host.m_link.reset_confirmed( 2 ) && !guest.m_link.reset_confirmed( 1 );

			// a guest never sends one, and a host's line reaches no host.
			const bool one_way = !guest.m_link.send_reset( 1 ) && !host.m_link.receive( 3, std::vector< const char* >{ "reset_progress", "7", "1" }.data( ) );

			// a stock guest: nothing goes out and nothing is confirmed.
			pair_t stock;
			if( !stock.install( ) )
				return false;
			stock.m_host.m_partner  = coop_partner_t::stock;
			stock.m_guest.m_partner = coop_partner_t::unknown;
			const bool silent       = !stock.m_host.m_link.send_reset( 1 ) && stock.m_host.m_sent.empty( ) && !stock.m_host.m_link.reset_confirmed( 1 ) &&
			                    !stock.deliver_text( "reset_progress 7 1" ) && stock.m_guest.m_resets == 0;

			return formatted && sent && waiting && taken && answer && one_way && silent;
		}

		// the guest's synced final time is the official one: for recorded
		// ScoreboardTempUpdate times (the coop board's centiseconds) the
		// host's finish, sent over the link, shows to the centisecond on
		// the guest.
		bool test_coop_final_time( ) {
			const std::string           board = read_text( fixture_path( "fixtures/leaderboard/map_coop_47825.json" ) );
			std::vector< std::int32_t > recorded;
			for( std::size_t at = board.find( "\"score\":" ); at != std::string::npos; at = board.find( "\"score\":", at + 1 ) )
				recorded.push_back( std::atoi( board.c_str( ) + at + 8 ) );
			// and the cents a float sum can lose: 5t/3 whole for t = 3, 6, 600.
			recorded.push_back( 5 );
			recorded.push_back( 10 );
			recorded.push_back( 1000 );
			if( recorded.size( ) < 8 )
				return false;

			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t&    host  = pair.m_host;
			player_t&    guest = pair.m_guest;
			std::int32_t tick  = 1000;
			for( const std::int32_t centiseconds : recorded ) {
				const std::int32_t ticks = ticks_from_centiseconds( centiseconds, host.m_state.m_interval_per_tick );
				host.start( tick );
				guest.start( tick + 2 );
				pair.deliver_all( );
				host.stop( tick + ticks, ticks, true );
				guest.stop( tick + ticks + 2, ticks_from_centiseconds( centiseconds, guest.m_state.m_interval_per_tick ), true );
				pair.deliver_all( );
				if( guest.m_timer.state( ) != timer::timer_state_t::finished || guest.m_timer.ticks( ) != host.m_timer.ticks( ) ||
				    ticks_to_centiseconds( guest.m_timer.ticks( ), guest.m_timer.interval_per_tick( ) ) != centiseconds ) {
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

		// ---- fullgame runs (#237) ----------------------------------------------------

		// the fullgame line kinds round-trip, and anything off their format
		// is refused, as an older client refuses them all.
		bool test_coop_fullgame_lines( ) {
			coop::sync_line_t start{ };
			start.m_kind    = coop::sync_kind_t::fullgame_start;
			start.m_session = 7;
			start.m_attempt = 2;
			start.m_tick    = 4410;
			copy_text( start.m_name, "coop_amc" );

			coop::sync_line_t split{ };
			split.m_kind    = coop::sync_kind_t::fullgame_split;
			split.m_session = 7;
			split.m_attempt = 2;
			split.m_index   = 3;
			split.m_ticks   = 9000;
			copy_text( split.m_name, "Doors (2)" );

			coop::sync_line_t level{ };
			level.m_kind    = coop::sync_kind_t::fullgame_level;
			level.m_session = 7;
			level.m_attempt = 2;
			level.m_splits  = 4;
			level.m_ticks   = 9000;
			level.m_tick    = 12;
			copy_text( level.m_map, "mp_coop_race_2" );

			coop::sync_line_t stop{ };
			stop.m_kind     = coop::sync_kind_t::fullgame_stop;
			stop.m_session  = 7;
			stop.m_attempt  = 2;
			stop.m_ticks    = 99000;
			stop.m_finished = true;
			stop.m_splits   = 40;

			coop::sync_line_t resume = level;
			resume.m_kind            = coop::sync_kind_t::fullgame_resume;
			resume.m_tick            = 40;

			const bool formatted = line_is( start, "fullgame_start 7 2 4410 coop_amc" ) && line_is( split, "fullgame_split 7 2 3 9000 Doors%20%282%29" ) &&
			                       line_is( level, "fullgame_level 7 2 4 9000 12 mp_coop_race_2" ) && line_is( stop, "fullgame_stop 7 2 99000 1 40" ) &&
			                       line_is( resume, "fullgame_resume 7 2 4 9000 40 mp_coop_race_2" );

			coop::sync_line_t line{ };
			const bool        round_trip = parses( { "fullgame_start", "7", "2", "4410", "coop_amc" }, line ) && line.m_kind == coop::sync_kind_t::fullgame_start && line.m_tick == 4410 &&
			                        text_is( line.m_name, "coop_amc" ) && parses( { "fullgame_split", "7", "2", "3", "9000", "Doors%20%282%29" }, line ) &&
			                        line.m_kind == coop::sync_kind_t::fullgame_split && line.m_index == 3 && text_is( line.m_name, "Doors (2)" ) &&
			                        parses( { "fullgame_level", "7", "2", "4", "9000", "12", "mp_coop_race_2" }, line ) && line.m_kind == coop::sync_kind_t::fullgame_level &&
			                        line.m_splits == 4 && line.m_ticks == 9000 && line.m_tick == 12 && text_is( line.m_map, "mp_coop_race_2" ) &&
			                        parses( { "fullgame_stop", "7", "2", "99000", "0", "40" }, line ) && line.m_kind == coop::sync_kind_t::fullgame_stop && !line.m_finished &&
			                        parses( { "fullgame_resume", "7", "2", "4", "9000", "40", "mp_coop_race_2" }, line ) && line.m_kind == coop::sync_kind_t::fullgame_resume &&
			                        line.m_splits == 4 && line.m_ticks == 9000 && line.m_tick == 40 && text_is( line.m_map, "mp_coop_race_2" );

			const bool strict = !parses( { "fullgame_resume", "7", "2", "4", "9000", "40" }, line ) && !parses( { "fullgame_start", "7", "2", "4410" }, line ) &&
			                    !parses( { "fullgame_start", "7", "2", "4410", "" }, line ) &&
			                    !parses( { "fullgame_split", "7", "2", "64", "1", "a" }, line ) && !parses( { "fullgame_level", "7", "2", "65", "1", "1", "m" }, line ) &&
			                    !parses( { "fullgame_level", "7", "2", "1", "1", "-1", "m" }, line ) && !parses( { "fullgame_stop", "7", "2", "1", "2", "0" }, line ) &&
			                    !parses( { "fullgame_pause", "7", "2", "1" }, line );

			return formatted && round_trip && strict;
		}

		// the host's coop fullgame run on a guest: it follows the host's
		// start in the host's category, keeps counting through a longer load
		// of its own until the host's level line sets the time, takes the
		// splits, and records the host's run and final time.
		bool test_coop_fullgame_run( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			if( !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );

			host.frame( 100 );
			host.m_fullgame.start( 100 );  // the start rule, which only the host sees
			pair.deliver_all( );
			guest.frame( 130 );
			const bool started = guest.m_fullgame.following( ) && guest.m_fullgame.state( ) == timer::timer_state_t::running &&
			                     text_is( guest.m_fullgame.category( ).m_id, "coop_amc" ) && guest.m_fullgame.ticks( ) == 30;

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
			const bool synced = host.m_fullgame.ticks( ) == 365 && guest.m_fullgame.ticks( ) == 365 && guest.m_fullgame.split_count( ) == 1 &&
			                    text_is( guest.m_fullgame.splits( )[ 0 ].m_split.m_name, host.m_fullgame.splits( )[ 0 ].m_split.m_name ) &&
			                    guest.m_fullgame.splits( )[ 0 ].m_split.m_ticks == 300;

			// the end rule fires on the host.
			host.m_fullgame.end_rule( 0, 200 );
			pair.deliver_all( );
			chamber_stats_t stats{ };
			const bool      finished = guest.m_fullgame.state( ) == timer::timer_state_t::finished && guest.m_fullgame.ticks( ) == 495 && guest.m_fullgame.split_count( ) == 2 &&
			                      guest.m_fullgame.splits( )[ 1 ].m_split.m_ticks == 495 && guest.flush( ) &&
			                      guest.m_store.chamber( "mp_coop_start", "fullgame:coop_amc", stats ) && stats.m_attempts == 1 && stats.m_finished == 1 && stats.m_pb_ticks == 495;
			const bool counted = host.m_sent.size( ) == 5 && guest.m_link.dropped( ) == 0;
			if( !( started && own && synced && finished && counted ) )
				std::printf( "  started=%d own=%d synced=%d finished=%d counted=%d guest=%d host=%d sent=%u\n", started, own, synced, finished, counted, guest.m_fullgame.ticks( ),
				             host.m_fullgame.ticks( ), static_cast< unsigned >( host.m_sent.size( ) ) );

			return started && own && synced && finished && counted;
		}

		// fullgame lines that come out of order apply in order, an older
		// run's lines are dropped, and a level line waits for the splits
		// before it.
		bool test_coop_fullgame_reorder( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );

			host.frame( 100 );
			host.m_fullgame.set_category( "coop_any", false );
			host.m_fullgame.start( 100 );  // line 0
			host.frame( 300 );
			host.level_end( );
			host.m_state.m_tick = 5;
			host.load( "mp_coop_doors" );        // lines 1 (split) and 2 (level)
			host.m_fullgame.end_rule( 0, 105 );  // lines 3 (split) and 4 (stop)
			guest.level_end( );
			guest.m_state.m_tick = 8;
			guest.load( "mp_coop_doors" );
			for( std::size_t index = 4; index > 0; --index )
				pair.deliver( index );
			const bool waiting = guest.m_fullgame.state( ) == timer::timer_state_t::idle;
			pair.deliver( 0 );
			const bool applied = guest.m_fullgame.state( ) == timer::timer_state_t::finished && guest.m_fullgame.ticks( ) == 300 && guest.m_fullgame.split_count( ) == 2 &&
			                     guest.m_fullgame.splits( )[ 1 ].m_split.m_ticks == 300 && text_is( guest.m_fullgame.category( ).m_id, "coop_any" );

			// the host's next run, a new game; the first one's lines are stale now.
			host.level_end( );
			guest.level_end( );
			host.m_state.m_tick  = 0;
			guest.m_state.m_tick = 0;
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );
			host.frame( 200 );
			host.m_fullgame.start( 200 );  // line 5
			pair.deliver( 5 );
			const bool second = guest.m_fullgame.state( ) == timer::timer_state_t::running && guest.m_fullgame.following( ) && guest.m_fullgame.split_count( ) == 0;
			const bool stale  = !pair.deliver( 1 ) && !pair.deliver( 4 ) && guest.m_link.dropped( ) == 2 && guest.m_fullgame.split_count( ) == 0;

			// the next map's level line comes before its split: it waits.
			host.frame( 260 );
			host.level_end( );
			guest.frame( 262 );
			guest.level_end( );
			host.m_state.m_tick = 3;
			host.load( "mp_coop_race_2" );  // lines 6 (split) and 7 (level)
			guest.m_state.m_tick = 30;
			guest.load( "mp_coop_race_2" );
			pair.deliver( 7 );
			guest.frame( 40 );
			const bool held = guest.m_fullgame.split_count( ) == 0 && guest.m_fullgame.ticks( ) == 72;  // its own count: 62 + 10
			pair.deliver( 6 );
			guest.frame( 40 );
			const bool caught_up = guest.m_fullgame.split_count( ) == 1 && guest.m_fullgame.splits( )[ 0 ].m_split.m_ticks == 60 && guest.m_fullgame.ticks( ) == 97;
			if( !( waiting && applied && second && stale && held && caught_up ) )
				std::printf( "  waiting=%d applied=%d second=%d stale=%d held=%d caught_up=%d ticks=%d sent=%u\n", waiting, applied, second, stale, held, caught_up,
				             guest.m_fullgame.ticks( ), static_cast< unsigned >( host.m_sent.size( ) ) );

			return waiting && applied && second && stale && held && caught_up;
		}

		// a coop run timed by the rules (#444): the host's count comes at its
		// level start, but the host counts the level only from its resume a
		// few ticks later, so the guest holds its live time until a resume:
		// the host's resume line, or, from a host without one, its own.
		bool test_coop_fullgame_resume( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			for( player_t* player : { &host, &guest } ) {
				player->m_state.m_challenge_mode = false;
				player->m_events.set_available( event_t::coop_level_resume, true );
				player->m_events.set_available( event_t::coop_level_transition, true );
			}
			if( !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );
			host.resume( 20 );
			guest.resume( 20 );
			host.frame( 100 );
			host.m_fullgame.start( 100 );  // line 0: the start input, after the resume
			pair.deliver_all( );
			guest.frame( 130 );
			const bool started = host.m_fullgame.coop_rules( ) && guest.m_fullgame.following( ) && guest.m_fullgame.ticks( ) == 30;

			// the end video holds both at 300 through the load.
			host.transition( 400 );
			guest.transition( 400 );
			host.level_end( );
			guest.level_end( );

			// the next map starts at tick 5 on the host (lines 1, the split, and
			// 2, the level), at 8 on the guest; the level resumes at 40.
			host.m_state.m_tick = 5;
			host.load( "mp_coop_doors" );
			pair.deliver_all( );
			guest.m_state.m_tick = 8;
			guest.load( "mp_coop_doors" );
			host.frame( 39 );
			guest.frame( 39 );
			const bool held = host.m_fullgame.ticks( ) == 300 && guest.m_fullgame.ticks( ) == 300 && host.m_sent.size( ) == 3;

			// the host's resume line (3) comes before the guest's own resume.
			host.resume( 40 );
			guest.frame( 41 );
			const bool waiting = guest.m_fullgame.ticks( ) == 300;
			pair.deliver_all( );
			host.frame( 50 );
			guest.frame( 50 );
			const bool counting = host.m_sent.size( ) == 4 && host.m_fullgame.ticks( ) == 310 && guest.m_fullgame.ticks( ) == 310;
			guest.resume( 43 );
			host.frame( 60 );
			guest.frame( 60 );
			const bool same = host.m_fullgame.ticks( ) == 320 && guest.m_fullgame.ticks( ) == 320;

			// a host without resume lines: the guest's own resume starts the level.
			host.transition( 100 );
			guest.transition( 100 );
			host.level_end( );
			guest.level_end( );
			host.m_state.m_tick = 5;
			host.load( "mp_coop_race_2" );  // lines 4 (split) and 5 (level)
			pair.deliver_all( );
			guest.m_state.m_tick = 8;
			guest.load( "mp_coop_race_2" );
			host.resume( 30 );  // line 6, never delivered
			guest.frame( 30 );
			const bool old_held = guest.m_fullgame.ticks( ) == 360;
			guest.resume( 30 );
			host.frame( 80 );
			guest.frame( 80 );
			const bool old_host = host.m_sent.size( ) == 7 && host.m_fullgame.ticks( ) == 410 && guest.m_fullgame.ticks( ) == 410 && guest.m_link.dropped( ) == 0;

			if( !( started && held && waiting && counting && same && old_held && old_host ) )
				std::printf( "  started=%d held=%d waiting=%d counting=%d same=%d old_held=%d old_host=%d guest=%d host=%d sent=%u\n", started, held, waiting, counting, same,
				             old_held, old_host, guest.m_fullgame.ticks( ), host.m_fullgame.ticks( ), static_cast< unsigned >( host.m_sent.size( ) ) );
			return started && held && waiting && counting && same && old_held && old_host;
		}

		// a disconnect mid-run ends the guest's followed run as a reset, and
		// nothing of the host's comes in after it.
		bool test_coop_fullgame_disconnect( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );
			host.m_fullgame.set_category( "coop_amc", false );
			host.m_fullgame.start( 100 );
			pair.deliver_all( );
			guest.frame( 250 );
			const bool following = guest.m_fullgame.following( ) && guest.m_fullgame.ticks( ) == 150;

			guest.m_role = coop_role_t::none;
			guest.level_end( );
			chamber_stats_t stats{ };
			const bool      ended = guest.m_fullgame.state( ) == timer::timer_state_t::idle && guest.flush( ) &&
			                   guest.m_store.chamber( "mp_coop_start", "fullgame:coop_amc", stats ) && stats.m_attempts == 1 && stats.m_finished == 0;

			host.m_fullgame.end_rule( 0, 300 );
			const bool refused = !pair.deliver( host.m_sent.size( ) - 1 ) && guest.m_fullgame.state( ) == timer::timer_state_t::idle;

			return following && ended && refused;
		}

		// with a stock partner nothing of a fullgame run is sent, and a guest
		// without the hello takes no fullgame line: its timer stays its own.
		bool test_coop_fullgame_stock( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			host.m_partner  = coop_partner_t::stock;
			guest.m_partner = coop_partner_t::unknown;
			host.load( "mp_coop_start" );
			guest.load( "mp_coop_start" );

			host.m_fullgame.set_category( "coop_amc", false );
			host.m_fullgame.start( 100 );
			host.m_fullgame.end_rule( 0, 200 );
			const bool silent  = host.m_sends == 0 && host.m_sent.empty( );
			const bool ignored = !pair.deliver_text( "fullgame_start 7 1 100 coop_amc" ) && guest.m_link.lines( ) == 0 &&
			                     guest.m_fullgame.state( ) == timer::timer_state_t::idle && !guest.m_fullgame.following( );

			return silent && ignored;
		}

		// #401: the Switch robot key. out of splitscreen nothing happens; in
		// run mode only with a Solo Co-op category; it turns sv_cheats on
		// once, lets go of held buttons before every switch and alternates
		// in_forceuser; a coop map load starts with the first robot again,
		// and a map that isn't coop puts sv_cheats back off.
		bool test_robot_switch( ) {
			struct robot_rig_t {
				Events                     m_events;
				coop::RobotSwitch          m_switch;
				std::vector< std::string > m_log;  // commands, and "release"
				bool                       m_splitscreen{ true };
				bool                       m_solo{ true };
				run_mode_t                 m_mode{ run_mode_t::run };
				bool                       m_cheats{ };
			} rig;

			coop::robot_switch_sources_t sources{ };
			sources.m_events  = &rig.m_events;
			sources.m_context = &rig;
			sources.m_run     = []( void* context, const char* command ) {
                auto& self = *static_cast< robot_rig_t* >( context );
                self.m_log.emplace_back( command );
                if( std::strcmp( command, "sv_cheats 1" ) == 0 )
                    self.m_cheats = true;
                if( std::strcmp( command, "sv_cheats 0" ) == 0 )
                    self.m_cheats = false;
                return true;
			};
			sources.m_splitscreen = []( void* context ) {
				return static_cast< robot_rig_t* >( context )->m_splitscreen;
			};
			sources.m_solo_category = []( void* context ) {
				return static_cast< robot_rig_t* >( context )->m_solo;
			};
			sources.m_mode = []( void* context ) {
				return static_cast< robot_rig_t* >( context )->m_mode;
			};
			sources.m_cheats = []( void* context ) {
				return static_cast< robot_rig_t* >( context )->m_cheats;
			};
			sources.m_release = []( void* context ) {
				static_cast< robot_rig_t* >( context )->m_log.emplace_back( "release" );
			};
			if( !rig.m_switch.install( sources ) )
				return false;

			const bool refusals = coop::switch_refusal( false, run_mode_t::practice, true ) && coop::switch_refusal( true, run_mode_t::run, false ) &&
			                      !coop::switch_refusal( true, run_mode_t::practice, false ) && !coop::switch_refusal( true, run_mode_t::run, true );

			// a Solo Co-op run: cheats on once, a release before each switch.
			const bool first  = rig.m_switch.request( ) && rig.m_switch.user( ) == 1 && rig.m_switch.cheats_on( );
			const bool second = rig.m_switch.request( ) && rig.m_switch.user( ) == 0;
			const bool switched =
			    rig.m_log == std::vector< std::string >{ "sv_cheats 1", "release", "in_forceuser 1", "release", "in_forceuser 0" };

			// another category in run mode, or no splitscreen: nothing.
			rig.m_log.clear( );
			rig.m_solo          = false;
			const bool not_solo = !rig.m_switch.request( );
			rig.m_mode          = run_mode_t::practice;
			const bool practice = rig.m_switch.request( ) && rig.m_switch.user( ) == 1;
			rig.m_splitscreen   = false;
			const bool alone    = !rig.m_switch.request( ) && rig.m_switch.user( ) == 1 &&
			                   rig.m_log == std::vector< std::string >{ "release", "in_forceuser 1" };

			// a coop map: the first robot again, cheats stay; a single player map: cheats off.
			rig.m_log.clear( );
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			const bool coop_load = rig.m_switch.user( ) == 0 && rig.m_cheats && rig.m_log == std::vector< std::string >{ "in_forceuser 0" };
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			const bool sp_load = !rig.m_cheats && !rig.m_switch.cheats_on( ) && rig.m_log.back( ) == "sv_cheats 0";

			return refusals && first && second && switched && not_solo && practice && alone && coop_load && sp_load;
		}

		constexpr test_t tests[]{
		    { "coop robot switch", test_robot_switch },
		    { "coop lines", test_coop_lines },
		    { "coop pb setting", test_coop_pb_setting },
		    { "coop link run", test_coop_link_run },
		    { "coop link reorder", test_coop_link_reorder },
		    { "coop link late", test_coop_link_late },
		    { "coop link disconnect", test_coop_link_disconnect },
		    { "coop link stock", test_coop_link_stock },
		    { "coop reset progress", test_coop_reset_progress },
		    { "coop final time", test_coop_final_time },
		    { "coop fullgame lines", test_coop_fullgame_lines },
		    { "coop fullgame run", test_coop_fullgame_run },
		    { "coop fullgame reorder", test_coop_fullgame_reorder },
		    { "coop fullgame resume", test_coop_fullgame_resume },
		    { "coop fullgame disconnect", test_coop_fullgame_disconnect },
		    { "coop fullgame stock", test_coop_fullgame_stock },
		};
	}

	test_table_t coop_tests( ) noexcept {
		return make_table( tests );
	}
}
