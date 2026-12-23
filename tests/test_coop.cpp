#include "coop/coop_link.h"
#include "coop/host_swap.h"
#include "coop/remote_view.h"
#include "coop/robot_switch.h"
#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"
#include "run/timer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		constexpr const char* coop_map{ "mp_coop_doors" };

		// a line split on spaces, as the console splits a command.
		std::vector< std::string > split_words( const std::string& line ) {
			std::vector< std::string > words;
			std::size_t                begin{ };

			while( begin <= line.size( ) ) {
				const std::size_t end = line.find( ' ', begin );
				words.push_back( line.substr( begin, end == std::string::npos ? std::string::npos : end - begin ) );

				if( end == std::string::npos )
					break;

				begin = end + 1;
			}

			return words;
		}

		// the words as a command's arguments; they point into words.
		std::vector< const char* > as_arguments( const std::vector< std::string >& words ) {
			std::vector< const char* > arguments;

			for( const std::string& word : words )
				arguments.push_back( word.c_str( ) );

			return arguments;
		}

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

			// what the link sends and hears.
			std::vector< std::string > m_sent;                       // lines the host's link sent
			std::size_t                m_sends{ };                   // every send it tried, sent or not
			std::string                m_setting;                    // its p2sr_coop_pb
			std::string                m_reset;                      // its p2sr_coop_reset
			std::string                m_spawn;                      // its p2sr_coop_spawn
			std::string                m_restart;                    // its p2sr_coop_restart
			std::vector< std::string > m_asks;                       // request lines the guest's link sent its host
			std::int32_t               m_protocol{ coop_protocol };  // what this side tells its partner
			std::size_t                m_resets{ };                  // the link's reset listener calls
			std::size_t                m_settings{ };
			bool                       m_share_mode{ };  // the link shares the mode
			run_mode_t                 m_mode{ run_mode_t::run };

			// a fixed time for the store.
			static std::int64_t fixed_clock( ) {
				return 1700000000;
			}

			// as the engine bridge: only a host whose guest runs P2SR sends.
			static bool send_line( void* context, const char* line ) {
				auto& player = *static_cast< player_t* >( context );
				++player.m_sends;

				if( player.m_role != coop_role_t::host || player.m_partner != coop_partner_t::p2sr ||
				    !coop_line_safe( line ) )
					return false;

				player.m_sent.emplace_back( line );
				return true;
			}

			// a setting only a P2SR partner hears.
			static bool set_setting( void* context, const char* name, const char* value ) {
				auto& player = *static_cast< player_t* >( context );

				// the restart and bookmark requests' settings are counted apart.
				player.m_settings += std::strcmp( name, coop::restart_setting ) == 0 ? 0 : 1;

				if( player.m_partner != coop_partner_t::p2sr || !coop_line_safe( value ) )
					return false;

				if( std::strcmp( name, coop::pb_setting ) == 0 )
					player.m_setting = value;
				else if( std::strcmp( name, coop::reset_setting ) == 0 )
					player.m_reset = value;
				else if( std::strcmp( name, coop::spawn_setting ) == 0 )
					player.m_spawn = value;
				else if( std::strcmp( name, coop::restart_setting ) == 0 )
					player.m_restart = value;
				else
					return false;

				return true;
			}

			// the guest's settings, as the host's engine reads them.
			static const char* partner_setting( void* context, const char* name ) {
				const auto& player = *static_cast< const player_t* >( context );
				if( player.m_role != coop_role_t::host || !player.m_other )
					return "";

				if( std::strcmp( name, coop::spawn_setting ) == 0 )
					return player.m_other->m_spawn.c_str( );

				// as the engine: only a name the host has itself is read.
				if( std::strcmp( name, coop::restart_setting ) == 0 )
					return player.m_restart.empty( ) ? "" : player.m_other->m_restart.c_str( );

				return std::strcmp( name, coop::reset_setting ) == 0 ? player.m_other->m_reset.c_str( )
				                                                     : player.m_other->m_setting.c_str( );
			}

			// as the engine bridge: only a guest of a P2SR host sends.
			static bool ask_host( void* context, const char* line ) {
				auto& player = *static_cast< player_t* >( context );
				if( player.m_role != coop_role_t::guest || player.m_partner != coop_partner_t::p2sr ||
				    !coop_line_safe( line ) )
					return false;

				player.m_asks.emplace_back( line );
				return true;
			}

			// the protocol the partner announced.
			static std::int32_t partner_protocol( void* context ) {
				const auto& player = *static_cast< const player_t* >( context );
				return player.m_partner == coop_partner_t::p2sr && player.m_other ? player.m_other->m_protocol : 0;
			}

			// one player: events, timers and link for its role.
			bool install( coop_role_t role ) {
				m_role                      = role;
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				m_state.m_coop_role         = role;

				coop::link_sources_t sources{ };
				sources.m_events  = &m_events;
				sources.m_timer   = &m_timer;
				sources.m_context = this;
				sources.m_session = 7;
				sources.m_role    = []( void* context ) { return static_cast< player_t* >( context )->m_role; };
				sources.m_partner = []( void* context ) { return static_cast< player_t* >( context )->m_partner; };

				sources.m_send = send_line;

				sources.m_set_setting = set_setting;

				sources.m_partner_setting = partner_setting;

				sources.m_fullgame = &m_fullgame;

				sources.m_ask = ask_host;

				sources.m_protocol = partner_protocol;

				if( m_share_mode )
					sources.m_mode = []( void* context ) { return static_cast< player_t* >( context )->m_mode; };

				m_link.set_reset_listener( []( void* context ) { ++static_cast< player_t* >( context )->m_resets; },
				                           this );

				return m_store.open( m_folder.path( ) ) && m_timer.install( { &m_events, &m_store, &fixed_clock } ) &&
				       m_link.install( sources ) &&
				       m_fullgame.install( { &m_events, &m_store, nullptr, &fixed_clock } );
			}

			// what the game would report.
			void load( const char* map ) {
				copy_text( m_state.m_map, map );
				m_events.dispatch( map_loaded_event_t{ map } );
				m_events.dispatch( level_start_event_t{ map, m_state.m_tick } );
			}

			// leave the map.
			void level_end( ) {
				m_events.dispatch( level_end_event_t{ m_state.m_map, m_state.m_tick } );
			}

			// the coop level timing events, as the engine bridge fires them.
			void resume( std::int32_t tick ) {
				frame( tick );
				m_events.dispatch( coop_level_resume_event_t{ m_state.m_map, tick } );
			}

			// a frame on a level change.
			void transition( std::int32_t tick ) {
				frame( tick );
				m_events.dispatch( coop_level_transition_event_t{ m_state.m_map, tick } );
			}

			// one frame at a tick.
			void frame( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}

			// the game's own CM timer, as the engine bridge reports it.
			void start( std::int32_t tick ) {
				frame( tick );
				m_events.dispatch( cm_timer_start_event_t{ tick } );
			}

			// the chamber timer stops.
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

			// two players wired to each other.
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

			// hand a line to the guest.
			bool deliver_text( const std::string& line ) {
				return pass_text( line, false );
			}

			// a request line of the guest's, as the host's p2sr_coop_ask gets it.
			bool ask( std::size_t index ) {
				return index < m_guest.m_asks.size( ) && pass_text( m_guest.m_asks[ index ], true );
			}

			// split it into arguments as the console would.
			bool pass_text( const std::string& line, bool to_host ) {
				const std::vector< std::string > words     = split_words( line );
				std::vector< const char* >       arguments = as_arguments( words );

				player_t& to = to_host ? m_host : m_guest;
				return to_host
				           ? to.m_link.receive_ask( static_cast< std::int32_t >( arguments.size( ) ),
				                                    arguments.data( ) )
				           : to.m_link.receive( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ) );
			}

			// every line not delivered yet, in order.
			std::size_t m_delivered{ };

			void deliver_all( ) {
				for( ; m_delivered < m_host.m_sent.size( ); ++m_delivered )
					deliver( m_delivered );
			}
		};

		bool line_is( const coop::sync_line_t& line, const char* expected ) {
			char text[ max_coop_line + 1 ];
			return coop::format_sync_line( line, text, sizeof( text ) ) == std::strlen( expected ) &&
			       text_is( text, expected ) && coop_line_safe( text );
		}

		bool parses( std::vector< const char* > arguments, coop::sync_line_t& line ) {
			return coop::parse_sync_line( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ), line );
		}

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

		// anything off the format is refused.
		bool bad_lines_refused( ) {
			coop::sync_line_t line{ };
			const bool        strict = !parses( { "start", "7", "3", "41250" }, line ) &&
			                    !parses( { "start", "0", "3", "1", "-1" }, line ) &&
			                    !parses( { "start", "7", "3", "-5", "-1" }, line ) &&
			                    !parses( { "start", "7", "3", "1x", "-1" }, line ) &&
			                    !parses( { "split", "7", "3", "64", "1", "1", "a" }, line ) &&
			                    !parses( { "split", "7", "3", "0", "1", "1", "a b" }, line ) &&
			                    !parses( { "split", "7", "3", "0", "1", "1", "%2" }, line ) &&
			                    !parses( { "split", "7", "3", "0", "1", "1", "%00" }, line ) &&
			                    !parses( { "stop", "7", "3", "1", "2", "0" }, line ) &&
			                    !parses( { "stop", "7", "3", "1", "1", "65" }, line ) &&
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
			const bool strict     = bad_lines_refused( );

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
			off.m_host.m_link.set_enabled( false );
			off.m_guest.m_link.set_enabled( false );
			off.m_host.start( 100 );
			const bool quiet = off.m_host.m_sends == 0 && !off.deliver_text( "start 7 1 100 -1" );

			return silent && ignored && local && alone && quiet;
		}

		// the progress reset: the guest takes the host's line and answers in its setting, and the host reads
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
			const bool taken   = pair.deliver( 0 ) && guest.m_resets == 1 && guest.m_reset == "7.1";
			const bool answer  = host.m_link.reset_confirmed( 1 ) && !host.m_link.reset_confirmed( 2 ) &&
			                    !guest.m_link.reset_confirmed( 1 );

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

			return formatted && sent && waiting && taken && answer && one_way && silent;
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
			    line.m_tick == 40 && text_is( line.m_map, "mp_coop_race_2" );
			return round_trip;
		}

		// short lines and wrong values are refused.
		bool bad_fullgame_lines_refused( ) {
			coop::sync_line_t line{ };
			const bool        strict = !parses( { "fullgame_resume", "7", "2", "4", "9000", "40" }, line ) &&
			                    !parses( { "fullgame_start", "7", "2", "4410" }, line ) &&
			                    !parses( { "fullgame_start", "7", "2", "4410", "" }, line ) &&
			                    !parses( { "fullgame_split", "7", "2", "64", "1", "a" }, line ) &&
			                    !parses( { "fullgame_level", "7", "2", "65", "1", "1", "m" }, line ) &&
			                    !parses( { "fullgame_level", "7", "2", "1", "1", "-1", "m" }, line ) &&
			                    !parses( { "fullgame_stop", "7", "2", "1", "2", "0" }, line ) &&
			                    !parses( { "fullgame_pause", "7", "2", "1" }, line );

			return strict;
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

			// each line's text.
			const bool formatted = line_is( start, "fullgame_start 7 2 4410 coop_amc" ) &&
			                       line_is( split, "fullgame_split 7 2 3 9000 Doors%20%282%29" ) &&
			                       line_is( level, "fullgame_level 7 2 4 9000 12 mp_coop_race_2" ) &&
			                       line_is( stop, "fullgame_stop 7 2 99000 1 40" ) &&
			                       line_is( resume, "fullgame_resume 7 2 4 9000 40 mp_coop_race_2" );

			// it parses back, and short lines don't.
			const bool round_trip = fullgame_lines_round_trip( );
			const bool strict     = bad_fullgame_lines_refused( );

			return formatted && round_trip && strict;
		}

		bool fullgame_run_follows( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the host picks a category.
			if( !host.m_fullgame.set_category( "coop_amc", false ) )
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
			                     text_is( guest.m_fullgame.category( ).m_id, "coop_amc" ) &&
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
			                      guest.m_store.chamber( "mp_coop_start", "fullgame:coop_amc", stats ) &&
			                      stats.m_attempts == 1 && stats.m_finished == 1 && stats.m_pb_ticks == 495;

			// what crossed.
			const bool counted = host.m_sent.size( ) == 5 && guest.m_link.dropped( ) == 0;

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

		bool fullgame_lines_backwards( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// a whole run on the host, in a category the guest hasn't picked.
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

			// lines arrive in reverse.
			for( std::size_t index = 4; index > 0; --index )
				pair.deliver( index );

			// all but the start: the guest waits.
			const bool waiting = guest.m_fullgame.state( ) == timer::timer_state_t::idle;
			pair.deliver( 0 );
			const bool applied = guest.m_fullgame.state( ) == timer::timer_state_t::finished &&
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
			host.m_fullgame.start( 200 );  // line 5
			pair.deliver( 5 );
			const bool second = guest.m_fullgame.state( ) == timer::timer_state_t::running &&
			                    guest.m_fullgame.following( ) && guest.m_fullgame.split_count( ) == 0;
			const bool stale = !pair.deliver( 1 ) && !pair.deliver( 4 ) && guest.m_link.dropped( ) == 2 &&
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
			host.load( "mp_coop_race_2" );  // lines 6 (split) and 7 (level)
			guest.m_state.m_tick = 30;
			guest.load( "mp_coop_race_2" );
			pair.deliver( 7 );
			guest.frame( 40 );
			const bool held = guest.m_fullgame.split_count( ) == 0 &&
			                  guest.m_fullgame.ticks( ) == 72;  // its own count: 62 + 10
			pair.deliver( 6 );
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
			host.m_fullgame.start( 100 );  // line 0: the start input, after the resume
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

			// the next map starts at tick 5 on the host (lines 1, the split, and
			// 2, the level), at 8 on the guest; the level resumes at 40.
			host.m_state.m_tick = 5;
			host.load( "mp_coop_doors" );
			pair.deliver_all( );
			guest.m_state.m_tick = 8;
			guest.load( "mp_coop_doors" );
			host.frame( 39 );
			guest.frame( 39 );
			const bool held = host.m_fullgame.ticks( ) == 300 && guest.m_fullgame.ticks( ) == 300 &&
			                  host.m_sent.size( ) == 3;

			// the host's resume line (3) comes before the guest's own resume.
			host.resume( 40 );
			guest.frame( 41 );
			const bool waiting = guest.m_fullgame.ticks( ) == 300;
			pair.deliver_all( );
			host.frame( 50 );
			guest.frame( 50 );
			const bool counting = host.m_sent.size( ) == 4 && host.m_fullgame.ticks( ) == 310 &&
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
			const bool old_host = host.m_sent.size( ) == 7 && host.m_fullgame.ticks( ) == 410 &&
			                      guest.m_fullgame.ticks( ) == 410 && guest.m_link.dropped( ) == 0;

			if( !( old_held && old_host ) )
				std::printf( "  old_held=%d old_host=%d guest=%d host=%d sent=%u\n", old_held, old_host,
				             guest.m_fullgame.ticks( ), host.m_fullgame.ticks( ),
				             static_cast< unsigned >( host.m_sent.size( ) ) );

			return old_held && old_host;
		}

		// a coop run timed by the rules: the host counts a level only from its resume a few ticks after it
		// starts, so the guest holds its time until the host's resume line, or its own from a host without one.
		bool test_coop_fullgame_resume( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;
			for( player_t* player : { &host, &guest } ) {
				player->m_state.m_challenge_mode = false;
				player->m_events.set_available( event_t::coop_level_resume, true );
				player->m_events.set_available( event_t::coop_level_transition, true );
			}

			// the host's category.
			if( !host.m_fullgame.set_category( "coop_amc", false ) )
				return false;

			return fullgame_resume_starts( pair ) && fullgame_resume_line( pair ) && fullgame_resume_own( pair );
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

		// what the switch reads and what it ran.
		struct robot_rig_t {
			Events                     m_events;
			coop::RobotSwitch          m_switch;
			std::vector< std::string > m_log;  // commands, and "release"
			bool                       m_splitscreen{ true };
			bool                       m_solo{ true };
			run_mode_t                 m_mode{ run_mode_t::run };
			bool                       m_cheats{ };
		};

		// the command is logged, and sv_cheats follows it.
		bool run_robot_command( void* context, const char* command ) {
			auto& self = *static_cast< robot_rig_t* >( context );
			self.m_log.emplace_back( command );

			if( std::strcmp( command, "sv_cheats 1" ) == 0 )
				self.m_cheats = true;

			if( std::strcmp( command, "sv_cheats 0" ) == 0 )
				self.m_cheats = false;

			return true;
		}

		bool install_robot_switch( robot_rig_t& rig ) {
			// what the switch reads.
			coop::robot_switch_sources_t sources{ };
			sources.m_events  = &rig.m_events;
			sources.m_context = &rig;
			sources.m_run     = run_robot_command;

			// the rest comes straight from the rig.
			sources.m_splitscreen = []( void* context ) {
				return static_cast< robot_rig_t* >( context )->m_splitscreen;
			};

			sources.m_solo_category = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_solo; };
			sources.m_mode          = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_mode; };
			sources.m_cheats        = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_cheats; };
			sources.m_release       = []( void* context ) {
                static_cast< robot_rig_t* >( context )->m_log.emplace_back( "release" );
			};

			return rig.m_switch.install( sources );
		}

		// a Solo Co-op run: cheats on once, a release before each switch.
		bool robot_switches_in_solo_run( robot_rig_t& rig ) {
			const bool first    = rig.m_switch.request( ) && rig.m_switch.user( ) == 1 && rig.m_switch.cheats_on( );
			const bool second   = rig.m_switch.request( ) && rig.m_switch.user( ) == 0;
			const bool switched = rig.m_log == std::vector< std::string >{ "sv_cheats 1", "release", "in_forceuser 1",
			                                                               "release", "in_forceuser 0" };

			return first && second && switched;
		}

		// refused elsewhere, and a new map starts with the first robot.
		bool robot_switch_stays_off( robot_rig_t& rig ) {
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
			const bool coop_load = rig.m_switch.user( ) == 0 && rig.m_cheats &&
			                       rig.m_log == std::vector< std::string >{ "in_forceuser 0" };
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			const bool sp_load = !rig.m_cheats && !rig.m_switch.cheats_on( ) && rig.m_log.back( ) == "sv_cheats 0";

			return not_solo && practice && alone && coop_load && sp_load;
		}

		// the Switch robot key: nothing out of splitscreen, and in run mode only with a Solo Co-op category.
		// it turns sv_cheats on once, releases held buttons before each switch and alternates in_forceuser; a
		// map that isn't coop puts sv_cheats back off.
		bool test_robot_switch( ) {
			robot_rig_t rig;

			// install it.
			if( !install_robot_switch( rig ) )
				return false;

			// when switching is refused.
			const bool refusals = coop::switch_refusal( false, run_mode_t::practice, true ) &&
			                      coop::switch_refusal( true, run_mode_t::run, false ) &&
			                      !coop::switch_refusal( true, run_mode_t::practice, false ) &&
			                      !coop::switch_refusal( true, run_mode_t::run, true );

			return refusals && robot_switches_in_solo_run( rig ) && robot_switch_stays_off( rig );
		}

		// what the view reads and what it ran.
		struct view_rig_t {
			Events                     m_events;
			Config                     m_config;
			coop::RemoteView           m_view;
			std::vector< std::string > m_log;
			bool                       m_demo{ };
		};

		// every command is logged.
		bool run_view_command( void* context, const char* command ) {
			static_cast< view_rig_t* >( context )->m_log.emplace_back( command );
			return true;
		}

		bool install_remote_view( view_rig_t& rig ) {
			// what the view reads.
			coop::remote_view_sources_t sources{ };
			sources.m_events  = &rig.m_events;
			sources.m_config  = &rig.m_config;
			sources.m_context = &rig;
			sources.m_run     = run_view_command;

			// demo playback from the rig.
			sources.m_demo = []( void* context ) { return static_cast< view_rig_t* >( context )->m_demo; };

			return rig.m_view.install( sources );
		}

		// held only while the row is on, again after anything that let go.
		bool view_held_when_on( view_rig_t& rig ) {
			const std::string  hold{ coop::RemoteView::hold_command };
			const setting_id_t setting = rig.m_config.find( coop::RemoteView::setting );

			// off: a coop map loads as stock.
			rig.m_events.dispatch( map_loaded_event_t{ coop_map } );
			rig.m_events.dispatch( level_start_event_t{ coop_map, 10 } );
			const bool stock = rig.m_log.empty( ) && !rig.m_view.held( );

			// on: held at once, and again at a restart and a respawn.
			const bool on = rig.m_config.set_toggle( setting, true ) && rig.m_view.held( ) &&
			                rig.m_log == std::vector< std::string >{ hold };
			rig.m_events.dispatch( restart_event_t{ coop_map, 20 } );
			rig.m_events.dispatch( player_spawn_event_t{ 1, 30 } );
			const bool again = rig.m_log == std::vector< std::string >{ hold, hold, hold } && rig.m_view.held( );

			// the Switch robot key let go of every button: held again.
			rig.m_view.reapply( );
			const bool reheld = rig.m_view.held( ) && rig.m_log.back( ) == hold && rig.m_log.size( ) == 4;

			// a savestate: a save or a failed load changes nothing; a load
			// that worked let go of every button, so it is held again.
			rig.m_log.clear( );
			rig.m_view.savestate_done( false, true );
			rig.m_view.savestate_done( true, false );
			const bool kept = rig.m_log.empty( ) && rig.m_view.held( );
			rig.m_view.savestate_done( true, true );
			const bool loaded = rig.m_view.held( ) && rig.m_log == std::vector< std::string >{ hold };

			return stock && on && again && reheld && kept && loaded;
		}

		// let go of outside coop, during a demo and with the row off.
		bool view_let_go( view_rig_t& rig ) {
			const std::string  hold{ coop::RemoteView::hold_command };
			const std::string  release{ coop::RemoteView::release_command };
			const setting_id_t setting = rig.m_config.find( coop::RemoteView::setting );

			// the level ends: let go; a single player map: nothing; a coop map: held.
			rig.m_log.clear( );
			rig.m_events.dispatch( level_end_event_t{ coop_map, 40 } );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro1", 1 } );
			const bool single = rig.m_log == std::vector< std::string >{ release } && !rig.m_view.held( );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro1", 2 } );
			rig.m_events.dispatch( map_loaded_event_t{ coop_map } );
			const bool level = rig.m_view.held( ) && rig.m_log.back( ) == hold;

			// a coop demo plays: not held.
			rig.m_log.clear( );
			rig.m_events.dispatch( level_end_event_t{ coop_map, 50 } );
			rig.m_demo = true;
			rig.m_events.dispatch( map_loaded_event_t{ coop_map } );
			rig.m_events.dispatch( level_start_event_t{ coop_map, 1 } );
			const bool demo = rig.m_log == std::vector< std::string >{ release } && !rig.m_view.held( );
			rig.m_demo      = false;
			rig.m_events.dispatch( map_loaded_event_t{ coop_map } );

			// off again: only the client's place is let go of, once.
			rig.m_log.clear( );
			const bool off = rig.m_config.set_toggle( setting, false ) && !rig.m_view.held( ) &&
			                 rig.m_log == std::vector< std::string >{ release };
			rig.m_events.dispatch( restart_event_t{ coop_map, 60 } );
			const bool stays_off = rig.m_log.size( ) == 1;

			// the status line.
			char line[ 120 ];
			rig.m_view.status( coop::button_remote_view, 0, line, sizeof( line ) );
			const bool status = text_is( line, "off, not held; remote view in the players' commands: 1 0" );

			return single && level && demo && off && stays_off && status;
		}

		// Always show partner's view, off by default: on, +remote_view is held with the client's own key place
		// in coop maps, again after anything that lets go (a restart, a spawn, the Switch robot key, a
		// savestate load), never in single player or a demo.
		bool test_remote_view( ) {
			view_rig_t rig;

			// install it.
			if( !install_remote_view( rig ) )
				return false;

			// a toggle in the Coop section, off by default.
			const setting_id_t    setting = rig.m_config.find( coop::RemoteView::setting );
			const setting_info_t* info    = rig.m_config.info( setting );
			const bool            row     = info && info->m_type == setting_type_t::toggle &&
			                 std::strcmp( info->m_section, "Coop" ) == 0 && !rig.m_config.toggle( setting );

			return row && view_held_when_on( rig ) && view_let_go( rig );
		}

		// ---- the host swap ---------------------------------------------------

		// the messages: both separators round trip; anything else is refused.
		bool test_swap_messages( ) {
			// a line's form, with spaces.
			char                 text[ 64 ];
			coop::swap_message_t message{ 7, coop::swap_asker_t::guest, coop::swap_step_t::accept,
			                              76561198000000001ull };
			const bool           line_ok = coop::format_swap_message( message, ' ', text, sizeof( text ) ) &&
			                     text_is( text, "7 g accept 76561198000000001" );

			// and reads back from its words.
			const char*          words[]{ "7", "g", "accept", "76561198000000001" };
			coop::swap_message_t parsed{ };
			const bool           parsed_line = coop::parse_swap_line( 4, words, parsed ) && parsed.m_request == 7 &&
			                         parsed.m_asker == coop::swap_asker_t::guest &&
			                         parsed.m_step == coop::swap_step_t::accept &&
			                         parsed.m_steam_id == 76561198000000001ull;

			// the setting's form, with dots, both ways.
			message               = { 12, coop::swap_asker_t::host, coop::swap_step_t::go, 5 };
			const bool setting_ok = coop::format_swap_message( message, '.', text, sizeof( text ) ) &&
			                        text_is( text, "12.h.go.5" ) && coop::parse_swap_setting( text, parsed ) &&
			                        parsed.m_request == 12 && parsed.m_asker == coop::swap_asker_t::host &&
			                        parsed.m_step == coop::swap_step_t::go && parsed.m_steam_id == 5;

			// no request or no Steam account: nothing to send.
			const bool unsent = !coop::format_swap_message( { 0, coop::swap_asker_t::host, coop::swap_step_t::ask, 5 },
			                                                ' ', text, sizeof( text ) ) &&
			                    !coop::format_swap_message( { 1, coop::swap_asker_t::host, coop::swap_step_t::ask, 0 },
			                                                ' ', text, sizeof( text ) ) &&
			                    !coop::format_swap_message( message, ' ', text, 4 ) && text[ 0 ] == '\0';

			// bad words and bad settings don't parse.
			const char* wrong_step[]{ "7", "g", "maybe", "5" };
			const char* wrong_side[]{ "7", "x", "ask", "5" };
			const char* zero[]{ "0", "g", "ask", "5" };
			const char* sign[]{ "7", "g", "ask", "-5" };
			const char* huge[]{ "4294967296", "g", "ask", "5" };
			const bool  strict =
			    !coop::parse_swap_line( 4, wrong_step, parsed ) && !coop::parse_swap_line( 4, wrong_side, parsed ) &&
			    !coop::parse_swap_line( 4, zero, parsed ) && !coop::parse_swap_line( 4, sign, parsed ) &&
			    !coop::parse_swap_line( 4, huge, parsed ) && !coop::parse_swap_line( 3, words, parsed ) &&
			    !coop::parse_swap_line( 4, nullptr, parsed );
			const bool settings = !coop::parse_swap_setting( "0", parsed ) && !coop::parse_swap_setting( "", parsed ) &&
			                      !coop::parse_swap_setting( nullptr, parsed ) &&
			                      !coop::parse_swap_setting( "7.g.ask", parsed ) &&
			                      !coop::parse_swap_setting( "7.g.ask.5.1", parsed ) &&
			                      !coop::parse_swap_setting( "7.g.ask.5.", parsed ) &&
			                      !coop::parse_swap_setting( "7 g ask 5", parsed );

			return line_ok && parsed_line && setting_ok && unsent && strict && settings;
		}

		// two coop players and the stock session flow between them: the host's lines and the guest's
		// setting are the link, the match session and Steam's invites are the lobby. leaving disconnects a
		// player, and a host's server shutting down takes its guest out too.
		struct swap_world_t;

		struct swap_side_t {
			swap_world_t*                 m_world{ };
			swap_side_t*                  m_other{ };
			coop::HostSwap                m_swap;
			std::uint64_t                 m_id{ };
			coop_role_t                   m_role{ coop_role_t::none };
			coop_partner_t                m_partner{ coop_partner_t::p2sr };
			std::int32_t                  m_protocol{ coop_protocol };  // what this side tells its partner
			bool                          m_linked{ true };
			lobby_state_t                 m_lobby{ };
			char                          m_map[ 64 ]{ };
			std::string                   m_setting;  // its p2sr_coop_swap
			std::vector< std::string >    m_inbox;    // host lines not delivered yet
			std::vector< lobby_invite_t > m_invites;
			std::vector< std::string >    m_log;  // the session calls it made
			std::vector< std::string >    m_notices;
			bool                          m_host_fails{ };
			bool                          m_frozen{ };  // its game stopped: no frames, no answers
			bool                          m_freeze_on_leave{ };
			bool                          m_lingers{ };  // its player stays on the host's server after it left

			// join a game in a role.
			void connect( coop_role_t role, std::uint64_t lobby, const char* map, const char* mode ) {
				m_role            = role;
				m_lobby           = { };
				m_lobby.m_role    = role == coop_role_t::host ? lobby_role_t::host : lobby_role_t::guest;
				m_lobby.m_phase   = lobby_phase_t::game;
				m_lobby.m_lobby   = lobby;
				m_lobby.m_partner = true;
				copy_text( m_lobby.m_partner_name, role == coop_role_t::host ? "Guest" : "Host" );
				copy_text( m_lobby.m_map, map );
				copy_text( m_lobby.m_mode, mode );
				copy_text( m_map, map );
			}

			// out of the session and at the menu.
			void drop( ) {
				m_role     = coop_role_t::none;
				m_lobby    = { };
				m_map[ 0 ] = '\0';
				m_inbox.clear( );
			}

			// whether it is in one.
			bool in_game( ) const {
				return m_role != coop_role_t::none;
			}

			// the partner this side sees.
			coop_partner_t seen_partner( bool together ) const {
				if( !in_game( ) )
					return coop_partner_t::none;

				return together ? m_partner : coop_partner_t::unknown;
			}

			// one frame, unless frozen.
			void frame( float seconds ) {
				if( m_frozen )
					return;

				// the host's lines arrive in order, a frame after they went out.
				const std::vector< std::string > lines = std::move( m_inbox );
				m_inbox.clear( );

				for( const std::string& line : lines ) {
					const std::vector< std::string > words     = split_words( line );
					std::vector< const char* >       arguments = as_arguments( words );

					m_swap.receive( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ) );
				}

				// what this side sees of the session.
				const bool         together = in_game( ) && m_other->in_game( ) && m_other->m_role != m_role;
				coop::swap_frame_t frame{ };
				frame.m_role            = m_role;
				frame.m_partner         = seen_partner( together );
				frame.m_protocol        = together && m_partner == coop_partner_t::p2sr ? m_other->m_protocol : 0;
				frame.m_linked          = m_linked;
				frame.m_partner_present = m_role == coop_role_t::host && ( together || m_other->m_lingers );
				frame.m_at_menu         = !in_game( );
				frame.m_map             = m_map;
				frame.m_lobby           = &m_lobby;
				frame.m_frame_time      = seconds;
				m_swap.frame( frame );
			}

			// connected as host.
			bool linked_host( ) const {
				return m_linked && m_role == coop_role_t::host && m_other->m_role == coop_role_t::guest &&
				       m_partner == coop_partner_t::p2sr;
			}

			// wired up after the world is.
			void install( );
		};

		struct swap_world_t {
			swap_side_t   m_host;  // hosts when the test starts
			swap_side_t   m_guest;
			std::uint64_t m_next_lobby{ 9000 };
			bool          m_drop_lines{ };  // host lines are lost

			// both already playing.
			swap_world_t( const char* mode = "coop_challenge", const char* map = coop_map ) {
				m_host.m_world = m_guest.m_world = this;
				m_host.m_other                   = &m_guest;
				m_guest.m_other                  = &m_host;
				m_host.m_id                      = 76561198000000001ull;
				m_guest.m_id                     = 76561198000000002ull;
				m_host.install( );
				m_guest.install( );
				const std::uint64_t lobby = m_next_lobby++;
				m_host.connect( coop_role_t::host, lobby, map, mode );
				m_guest.connect( coop_role_t::guest, lobby, map, mode );
				run( 1.0f );
			}

			// frames for both.
			void run( float seconds ) {
				for( float elapsed = 0.0f; elapsed < seconds; elapsed += 0.1f ) {
					m_host.frame( 0.1f );
					m_guest.frame( 0.1f );
				}
			}

			// who hosts the session the other one is a guest in.
			bool hosted_by( const swap_side_t& host ) const {
				const swap_side_t& guest = *host.m_other;
				return host.m_lobby.m_role == lobby_role_t::host && guest.m_lobby.m_role == lobby_role_t::guest &&
				       host.m_lobby.m_lobby && guest.m_lobby.m_lobby == host.m_lobby.m_lobby && host.m_lobby.m_partner;
			}

			// no swap going.
			bool idle( ) const {
				return m_host.m_swap.phase( ) == coop::swap_phase_t::idle &&
				       m_guest.m_swap.phase( ) == coop::swap_phase_t::idle;
			}
		};

		bool logged( const swap_side_t& side, const char* entry ) {
			for( const std::string& line : side.m_log ) {
				if( line == entry )
					return true;
			}

			return false;
		}

		// a host's line reaches its guest's inbox, unless lines are lost.
		bool send_swap_line( void* context, const char* message ) {
			auto& side = *static_cast< swap_side_t* >( context );
			if( !side.linked_host( ) )
				return false;

			if( !side.m_world->m_drop_lines )
				side.m_other->m_inbox.emplace_back( message );

			return true;
		}

		// the setting this side posts: only a linked player in a game can.
		bool post_swap_setting( void* context, const char* value ) {
			auto& side = *static_cast< swap_side_t* >( context );
			if( !side.in_game( ) || !side.m_linked )
				return false;

			side.m_setting = value;
			return true;
		}

		// the engine reads the guest's value only for a name the host has.
		const char* read_swap_setting( void* context ) {
			const auto& side = *static_cast< const swap_side_t* >( context );
			return side.linked_host( ) && !side.m_setting.empty( ) && !side.m_other->m_frozen
			           ? side.m_other->m_setting.c_str( )
			           : "";
		}

		// leaving the session.
		bool leave_session( void* context ) {
			auto& side = *static_cast< swap_side_t* >( context );
			side.m_log.emplace_back( "leave" );

			if( side.m_lobby.m_role == lobby_role_t::none )
				return false;

			// a host's server shuts down: its guest is out too.
			swap_side_t& other = *side.m_other;
			if( side.m_lobby.m_role == lobby_role_t::host && other.m_lobby.m_lobby == side.m_lobby.m_lobby )
				other.drop( );
			else if( side.m_lobby.m_role == lobby_role_t::guest && other.m_lobby.m_lobby == side.m_lobby.m_lobby )
				other.m_lobby.m_partner = false;

			side.drop( );
			side.m_frozen = side.m_frozen || side.m_freeze_on_leave;

			return true;
		}

		// off the server, the session stays: a host's server shuts down
		// and takes its guest out of the map too.
		bool disconnect_side( void* context ) {
			auto& side = *static_cast< swap_side_t* >( context );
			side.m_log.emplace_back( "disconnect" );

			if( side.m_role == coop_role_t::host && side.m_other->m_role == coop_role_t::guest )
				side.m_other->m_role = coop_role_t::none;

			side.m_role = coop_role_t::none;
			return true;
		}

		// hosting a new session.
		bool host_session( void* context, const char* map, lobby_mode_t mode ) {
			auto& side = *static_cast< swap_side_t* >( context );
			side.m_log.push_back( std::string( "host " ) + map +
			                      ( mode == lobby_mode_t::campaign ? " campaign" : " challenge" ) );

			if( side.m_host_fails || side.m_frozen || side.m_lobby.m_role != lobby_role_t::none )
				return false;

			side.m_lobby         = { };
			side.m_lobby.m_role  = lobby_role_t::host;
			side.m_lobby.m_phase = lobby_phase_t::lobby;
			side.m_lobby.m_lobby = side.m_world->m_next_lobby++;
			copy_text( side.m_lobby.m_map, map );
			copy_text( side.m_lobby.m_mode, mode == lobby_mode_t::campaign ? "coop" : "coop_challenge" );

			return true;
		}

		// inviting the partner.
		bool invite_partner( void* context, std::uint64_t friend_id ) {
			auto& side = *static_cast< swap_side_t* >( context );
			side.m_log.emplace_back( "invite" );

			if( side.m_lobby.m_role != lobby_role_t::host || friend_id != side.m_other->m_id )
				return false;

			side.m_other->m_invites.push_back( { side.m_id, side.m_lobby.m_lobby, "Partner" } );
			return true;
		}

		// joining the partner's session.
		bool join_session( void* context, std::uint64_t lobby ) {
			auto&        side  = *static_cast< swap_side_t* >( context );
			swap_side_t& other = *side.m_other;
			side.m_log.emplace_back( "join" );

			if( other.m_frozen || other.m_lobby.m_role != lobby_role_t::host || other.m_lobby.m_lobby != lobby )
				return false;

			side.m_lobby            = other.m_lobby;
			side.m_lobby.m_role     = lobby_role_t::guest;
			side.m_lobby.m_partner  = true;
			other.m_lobby.m_partner = true;

			return true;
		}

		// the invites waiting.
		std::size_t waiting_invites( void* context, lobby_invite_t* out, std::size_t capacity ) {
			const auto& side  = *static_cast< const swap_side_t* >( context );
			std::size_t count = 0;
			for( ; count < capacity && count < side.m_invites.size( ); ++count )
				out[ count ] = side.m_invites[ count ];

			return count;
		}

		void swap_side_t::install( ) {
			coop::swap_actions_t actions{ };
			actions.m_context = this;
			actions.m_send    = send_swap_line;

			actions.m_post = post_swap_setting;

			actions.m_read = read_swap_setting;

			// its Steam id, and a note that its run ended.
			actions.m_steam_id = []( void* context ) { return static_cast< const swap_side_t* >( context )->m_id; };
			actions.m_end_run  = []( void* context ) {
                static_cast< swap_side_t* >( context )->m_log.emplace_back( "end run" );
			};

			actions.m_leave = leave_session;

			actions.m_disconnect = disconnect_side;

			actions.m_host = host_session;

			actions.m_invite = invite_partner;

			actions.m_join = join_session;

			actions.m_invites = waiting_invites;

			// notices are kept.
			actions.m_notice = []( void* context, const char* text ) {
				static_cast< swap_side_t* >( context )->m_notices.emplace_back( text );
			};

			// opening the lobby screen is only logged.
			actions.m_hosting = []( void* context ) {
				static_cast< swap_side_t* >( context )->m_log.emplace_back( "lobby" );
			};

			m_swap.set_actions( actions );
		}

		// whether a side left its server and then its session: the disconnect first, while the session still
		// carries it.
		bool left_server( const std::vector< std::string >& log ) {
			const auto off = std::find( log.begin( ), log.end( ), "disconnect" );
			return off != log.end( ) && std::find( off, log.end( ), "leave" ) != log.end( );
		}

		// the host presses Swap host, then the guest does: the guest hosts a new session on the same chamber
		// and the former host joins it, through the session's own calls only, and the host's run ends.
		bool test_swap_host_asks( ) {
			swap_world_t world;
			// the entry is offered to the host.
			coop::swap_view_t view{ };
			world.m_host.m_swap.view( view );
			const bool offered = view.m_shown && view.m_can_act && text_is( view.m_title, "Swap host" ) &&
			                     !world.m_host.m_swap.unavailable( )[ 0 ];

			// the host asks.
			const bool asked = world.m_host.m_swap.act( ) && world.m_host.m_swap.phase( ) == coop::swap_phase_t::asking;
			// the guest is told to press it too, and does.
			world.run( 0.5f );
			world.m_guest.m_swap.view( view );
			const bool prompt = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::asked && view.m_can_act &&
			                    text_is( view.m_title, "Swap host" ) &&
			                    std::string( view.m_note ).find( "pressed it" ) != std::string::npos &&
			                    !world.m_guest.m_notices.empty( ) &&
			                    world.m_guest.m_notices.back( ).find( "press Swap host" ) != std::string::npos;
			world.m_host.m_swap.view( view );
			const bool waiting = text_is( view.m_title, "Cancel host swap" ) &&
			                     std::string( view.m_note ).find( "press Swap host too" ) != std::string::npos;
			const bool accepted = world.m_guest.m_swap.act( ) &&
			                      world.m_guest.m_swap.phase( ) == coop::swap_phase_t::agreed;
			world.run( 5.0f );

			// the guest hosts now.
			const bool swapped = world.idle( ) && world.hosted_by( world.m_guest ) &&
			                     std::string( world.m_guest.m_lobby.m_map ) == coop_map &&
			                     std::string( world.m_guest.m_lobby.m_mode ) == "coop_challenge";
			const bool stock = logged( world.m_host, "end run" ) && logged( world.m_host, "leave" ) &&
			                   logged( world.m_host, "join" ) && logged( world.m_guest, "leave" ) &&
			                   logged( world.m_guest, "host mp_coop_doors challenge" ) &&
			                   logged( world.m_guest, "invite" ) && logged( world.m_guest, "lobby" ) &&
			                   !logged( world.m_host, "host mp_coop_doors challenge" );
			const bool ids = world.m_host.m_swap.partner_id( ) == world.m_guest.m_id &&
			                 world.m_guest.m_swap.partner_id( ) == world.m_host.m_id;

			// both left the old server.
			const bool disconnect = left_server( world.m_guest.m_log ) && left_server( world.m_host.m_log );
			return offered && asked && prompt && waiting && accepted && swapped && stock && ids && disconnect;
		}

		// a host line reaches the guest as a command the host's server ran, and while it runs the engine
		// refuses a queued disconnect: the guest only takes the line in and acts on it at its next frame.
		bool test_swap_line_heard_next_frame( ) {
			swap_world_t world;
			world.m_host.m_swap.act( );
			world.run( 0.5f );
			world.m_guest.m_swap.act( );

			// the host reads the guest's yes and says go.
			for( std::int32_t frame = 0; frame < 10 && world.m_guest.m_inbox.empty( ); ++frame )
				world.m_host.frame( 0.1f );

			// one message waits.
			if( world.m_guest.m_inbox.size( ) != 1 )
				return false;

			// hand it over by hand.
			const std::vector< std::string > words     = split_words( world.m_guest.m_inbox.front( ) );
			std::vector< const char* >       arguments = as_arguments( words );
			world.m_guest.m_inbox.clear( );

			// the guest takes the line in but does nothing yet.
			const bool taken   = world.m_guest.m_swap.receive( static_cast< std::int32_t >( arguments.size( ) ),
			                                                   arguments.data( ) );
			const bool waiting = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::agreed &&
			                     !logged( world.m_guest, "leave" ) && !logged( world.m_guest, "disconnect" );

			// the next frame it disconnects; once it is off the server it
			// closes its session.
			world.m_guest.frame( 0.1f );
			const bool off = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::hosting &&
			                 logged( world.m_guest, "disconnect" ) && !logged( world.m_guest, "leave" );
			world.m_guest.frame( 0.1f );
			const bool closed = logged( world.m_guest, "leave" );

			return taken && waiting && off && closed;
		}

		// the guest asks for a campaign session, the host accepts: the new
		// session is what the stock "play with a friend" creates ("default",
		// so the title picks the map from the new host's progress).
		bool test_swap_guest_asks( ) {
			swap_world_t world( "coop", "mp_coop_paint_conversion" );
			// the guest asks and the host is prompted.
			coop::swap_view_t view{ };
			world.m_guest.m_swap.view( view );
			const bool offered = view.m_shown && view.m_can_act && !world.m_guest.m_swap.unavailable( )[ 0 ];
			const bool asked   = world.m_guest.m_swap.ask( ) &&
			                   world.m_guest.m_swap.phase( ) == coop::swap_phase_t::asking;
			world.run( 0.5f );
			const bool prompt = world.m_host.m_swap.phase( ) == coop::swap_phase_t::asked;

			// a second ask while one runs is refused.
			const bool once     = !world.m_guest.m_swap.ask( );
			const bool accepted = world.m_host.m_swap.accept( );
			world.run( 5.0f );

			// the guest hosts the new session.
			const bool swapped = world.idle( ) && world.hosted_by( world.m_guest ) &&
			                     std::string( world.m_guest.m_lobby.m_map ) == "default" &&
			                     std::string( world.m_guest.m_lobby.m_mode ) == "coop";

			return offered && asked && prompt && once && accepted && swapped &&
			       logged( world.m_guest, "host default campaign" ) && logged( world.m_host, "end run" );
		}

		// both ask at once: that is both agreeing, and one swap runs.
		bool test_swap_both_ask( ) {
			swap_world_t world;
			const bool   asked = world.m_host.m_swap.ask( ) && world.m_guest.m_swap.ask( );
			world.run( 5.0f );

			return asked && world.idle( ) && world.hosted_by( world.m_guest );
		}

		// a player who pressed Swap host presses it again: it's withdrawn on
		// both sides and nobody leaves. the same press then works again.
		bool test_swap_withdrawn( ) {
			swap_world_t world;
			// the host presses twice.
			world.m_host.m_swap.act( );
			world.run( 0.5f );
			const bool host_withdrew = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::asked &&
			                           world.m_host.m_swap.act( );
			world.run( 1.0f );
			const bool first = host_withdrew && world.idle( ) && world.hosted_by( world.m_host ) &&
			                   !std::string( world.m_guest.m_swap.result( ) ).empty( );

			// the guest presses twice.
			world.m_guest.m_swap.act( );
			world.run( 0.5f );
			const bool guest_withdrew = world.m_host.m_swap.phase( ) == coop::swap_phase_t::asked &&
			                            world.m_guest.m_swap.act( );
			world.run( 1.0f );
			const bool second = guest_withdrew && world.idle( ) && world.hosted_by( world.m_host );
			const bool kept   = !logged( world.m_host, "leave" ) && !logged( world.m_guest, "leave" ) &&
			                  !logged( world.m_host, "end run" );

			// pressed by both after all: the swap runs.
			world.m_guest.m_swap.act( );
			world.run( 0.5f );
			world.m_host.m_swap.act( );
			world.run( 5.0f );

			return first && second && kept && world.idle( ) && world.hosted_by( world.m_guest );
		}

		// no entry, or a greyed one that says why.
		bool entry_refused( const coop::swap_view_t& view, bool shown ) {
			return shown ? view.m_shown && !view.m_can_act && !view.m_waiting && text_is( view.m_title, "Swap host" ) &&
			                   view.m_note[ 0 ]
			             : !view.m_shown;
		}

		// the swap is offered to neither side and an ask is refused.
		bool swap_refused( swap_world_t& world, bool shown ) {
			coop::swap_view_t host{ };
			coop::swap_view_t guest{ };
			world.m_host.m_swap.view( host );
			world.m_guest.m_swap.view( guest );

			return entry_refused( host, shown ) && entry_refused( guest, shown ) &&
			       world.m_host.m_swap.unavailable( )[ 0 ] && !world.m_host.m_swap.ask( ) &&
			       !world.m_guest.m_swap.ask( ) && world.m_host.m_inbox.empty( ) && world.m_guest.m_inbox.empty( );
		}

		// a partner, a client or a setting that can't swap.
		bool swap_refused_by_partner( ) {
			// no swap with a stock partner.
			swap_world_t stock;
			stock.m_host.m_partner = stock.m_guest.m_partner = coop_partner_t::stock;
			stock.run( 0.2f );
			const bool stock_ok = swap_refused( stock, false ) &&
			                      stock.m_host.m_swap.blocker( ) == coop::swap_blocker_t::stock_partner;

			// nor in splitscreen.
			swap_world_t splitscreen;
			splitscreen.m_host.m_partner = splitscreen.m_guest.m_partner = coop_partner_t::splitscreen;
			splitscreen.run( 0.2f );
			const bool splitscreen_ok = swap_refused( splitscreen, false );

			// nor with an older client.
			swap_world_t older;
			older.m_host.m_protocol = older.m_guest.m_protocol = 1;
			older.run( 0.2f );
			coop::swap_view_t older_view{ };
			older.m_host.m_swap.view( older_view );
			const bool older_ok =
			    swap_refused( older, true ) &&
			    text_is( older.m_host.m_swap.unavailable( ), "the partner's client is older and can't swap hosts" ) &&
			    text_is( older_view.m_note, "Your partner's client is too old to swap hosts: they need to update it" );

			// this player's Coop link row off: the entry says to turn it on.
			swap_world_t off;
			off.m_host.m_linked = off.m_guest.m_linked = false;
			off.run( 0.2f );
			coop::swap_view_t off_view{ };
			off.m_guest.m_swap.view( off_view );
			const bool off_ok = swap_refused( off, true ) &&
			                    text_is( off_view.m_note, "Needs Coop link on (Settings, Challenge mode)" );

			// nor with the swap switched off.
			swap_world_t disabled;
			disabled.m_host.m_swap.set_enabled( false );
			disabled.m_guest.m_swap.set_enabled( false );
			disabled.run( 0.2f );
			const bool disabled_ok = swap_refused( disabled, true );

			return stock_ok && splitscreen_ok && older_ok && off_ok && disabled_ok;
		}

		// no session to swap through, or a partner not yet known.
		bool swap_refused_by_session( ) {
			// a session the lobby doesn't know (the game's own console map):
			// nothing to swap through.
			swap_world_t unknown;
			unknown.m_host.m_lobby.m_role = unknown.m_guest.m_lobby.m_role = lobby_role_t::none;
			unknown.run( 0.2f );
			const bool unknown_ok = swap_refused( unknown, true ) &&
			                        unknown.m_host.m_swap.blocker( ) == coop::swap_blocker_t::no_session;

			// a partner whose client isn't known yet: greyed while the
			// client finds out, offered once it knows.
			swap_world_t checking;
			checking.m_host.m_partner = checking.m_guest.m_partner = coop_partner_t::unknown;
			checking.run( 0.2f );
			const bool checking_greyed = swap_refused( checking, true ) &&
			                             checking.m_guest.m_swap.blocker( ) == coop::swap_blocker_t::unknown;
			checking.m_host.m_partner = checking.m_guest.m_partner = coop_partner_t::p2sr;
			checking.run( 0.2f );
			coop::swap_view_t checked{ };
			checking.m_guest.m_swap.view( checked );
			const bool checking_ok = checking_greyed && checked.m_shown && checked.m_can_act;

			return unknown_ok && checking_ok;
		}

		// a stock partner, an older client, splitscreen or the link off: no swap, and an ask is refused. with
		// a stock partner or in splitscreen there is no entry; elsewhere in online coop it is greyed with why.
		bool test_swap_stock_partner( ) {
			return swap_refused_by_partner( ) && swap_refused_by_session( );
		}

		// the partner never presses Swap host: the press lapses, the asker gives up a little later and nobody
		// leaves. a guest that agreed and never got go gives up too.
		bool test_swap_timeout( ) {
			swap_world_t world;
			// an ask nobody answers lapses.
			world.m_host.m_swap.ask( );
			world.run( coop::HostSwap::answer_seconds - 1.0f );
			const bool still = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::asked;
			world.run( 2.0f );
			const bool answered = still && world.idle( ) && world.hosted_by( world.m_host );

			// the guest's answer never reaches the host (its game froze after
			// agreeing): the host gives up, the guest gave up first.
			world.m_host.m_swap.ask( );
			world.run( 0.5f );
			world.m_guest.m_swap.accept( );
			world.m_guest.m_frozen = true;
			world.run( coop::HostSwap::ask_seconds + 1.0f );
			const bool host_gave_up = world.m_host.m_swap.phase( ) == coop::swap_phase_t::idle;
			world.m_guest.m_frozen  = false;
			world.run( coop::HostSwap::go_seconds + 1.0f );

			return answered && host_gave_up && world.idle( ) && world.hosted_by( world.m_host ) &&
			       !logged( world.m_host, "leave" ) && !logged( world.m_guest, "leave" );
		}

		// the guest left, but its disconnect never reached the host's server,
		// which still shows its player: the host leaves by itself after
		// handover_seconds and the swap finishes.
		bool test_swap_host_leaves_without_drop( ) {
			swap_world_t world;
			world.m_guest.m_lingers = true;
			world.m_host.m_swap.act( );
			world.run( 0.5f );
			world.m_guest.m_swap.act( );
			world.run( coop::HostSwap::handover_seconds + 1.0f );
			const bool left = logged( world.m_host, "disconnect" ) && logged( world.m_host, "leave" );
			world.run( 5.0f );

			return left && world.idle( ) && world.hosted_by( world.m_guest ) && logged( world.m_host, "join" );
		}

		// the link failing half way never leaves anyone without a host.
		bool test_swap_link_drop( ) {
			// before go: the link going off calls the swap off on both sides.
			swap_world_t before;
			before.m_host.m_swap.ask( );
			before.run( 0.5f );
			before.m_host.m_linked = before.m_guest.m_linked = false;
			before.run( 0.5f );
			const bool before_ok = before.idle( ) && before.hosted_by( before.m_host ) &&
			                       !logged( before.m_guest, "leave" );

			// go is lost: the host leaves anyway and its server takes the guest
			// out; nobody's session comes, so the former host hosts again and
			// the guest takes its invite.
			swap_world_t lost;
			lost.m_host.m_swap.ask( );
			lost.run( 0.5f );
			lost.m_guest.m_swap.accept( );
			lost.m_drop_lines = true;
			lost.run( coop::HostSwap::handover_seconds + coop::HostSwap::invite_seconds + 10.0f );
			const bool lost_ok = lost.idle( ) && lost.hosted_by( lost.m_host ) && logged( lost.m_host, "leave" ) &&
			                     logged( lost.m_guest, "join" ) &&
			                     !logged( lost.m_guest, "host mp_coop_doors challenge" );

			// the guest left but can't create the session: the former host
			// hosts again and invites it back.
			swap_world_t failed;
			failed.m_guest.m_host_fails = true;
			failed.m_host.m_swap.ask( );
			failed.run( 0.5f );
			failed.m_guest.m_swap.accept( );
			failed.run( coop::HostSwap::invite_seconds + 10.0f );
			const bool failed_ok = failed.idle( ) && failed.hosted_by( failed.m_host ) &&
			                       logged( failed.m_host, "host mp_coop_doors challenge" ) &&
			                       logged( failed.m_host, "invite" ) && logged( failed.m_guest, "join" );

			// the guest's game stops as it leaves: the former host hosts again,
			// invites it, and keeps hosting.
			swap_world_t gone;
			gone.m_host.m_swap.ask( );
			gone.run( 0.5f );
			gone.m_guest.m_freeze_on_leave = true;
			gone.m_guest.m_swap.accept( );
			gone.run( 1.0f );
			const bool left = !gone.m_guest.in_game( ) && gone.m_guest.m_frozen;
			gone.run( coop::HostSwap::invite_seconds + coop::HostSwap::join_seconds + 5.0f );
			const bool gone_ok = left && gone.m_host.m_swap.phase( ) == coop::swap_phase_t::idle &&
			                     gone.m_host.m_lobby.m_role == lobby_role_t::host && logged( gone.m_host, "invite" );

			return before_ok && lost_ok && failed_ok && gone_ok;
		}

		// ---- the coop spawn fix ----------------------------------------------

		// what the spawn listener hears.
		struct spawn_heard_t {
			std::vector< std::string > m_words;
		};

		// takes a schedule, refuses anything else.
		bool hear_spawn( void* context, std::int32_t count, const char* const* arguments ) {
			auto& words = static_cast< spawn_heard_t* >( context )->m_words;
			words.assign( arguments, arguments + count );

			return count >= 1 && std::strcmp( arguments[ 0 ], "schedule" ) == 0;
		}

		// the spawn fix's lines and setting ride on the link even with the
		// link's own row off, and never reach or read a stock partner.
		bool test_coop_link_spawn( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			// the link's timer sync off.
			pair.m_host.m_link.set_enabled( false );
			pair.m_guest.m_link.set_enabled( false );

			spawn_heard_t heard;

			// nobody listens yet: the line is refused.
			const bool sent = pair.m_host.m_link.send_spawn( "schedule 501 2000" ) && pair.m_host.m_sent.size( ) == 1 &&
			                  pair.m_host.m_sent[ 0 ] == "spawn schedule 501 2000";
			const bool unheard = !pair.deliver( 0 );
			pair.m_guest.m_link.set_spawn_listener( hear_spawn, &heard );
			const bool heard_ok = pair.deliver( 0 ) && heard.m_words.size( ) == 3 && heard.m_words[ 0 ] == "schedule" &&
			                      heard.m_words[ 2 ] == "2000";

			// the listener's refusal is the link's.
			const bool refused = !pair.deliver_text( "spawn hold 1" );

			// each side posts its setting; the host reads the guest's.
			const bool posted = pair.m_guest.m_link.post_spawn( "1" ) && pair.m_host.m_link.post_spawn( "1" ) &&
			                    text_is( pair.m_host.m_link.partner_spawn( ), "1" ) &&
			                    text_is( pair.m_guest.m_link.partner_spawn( ), "" );

			// a stock partner: nothing goes out, nothing is read or taken.
			pair.m_host.m_partner  = coop_partner_t::stock;
			pair.m_guest.m_partner = coop_partner_t::stock;
			const bool stock       = !pair.m_host.m_link.send_spawn( "stop" ) && pair.m_host.m_sent.size( ) == 1 &&
			                   text_is( pair.m_host.m_link.partner_spawn( ), "" ) &&
			                   !pair.m_guest.m_link.post_spawn( "1" ) &&
			                   !pair.deliver_text( "spawn schedule 501 2000" );

			// unsubscribed again.
			pair.m_guest.m_link.set_spawn_listener( nullptr, nullptr );
			return sent && unheard && heard_ok && refused && posted && stock;
		}

		// ---- the host's mode -------------------------------------------------

		// the modes heard.
		struct mode_heard_t {
			std::vector< run_mode_t > m_modes;
		};

		void hear_mode( void* context, run_mode_t mode ) {
			static_cast< mode_heard_t* >( context )->m_modes.push_back( mode );
		}

		bool mode_reaches_guest( pair_t& pair, mode_heard_t& heard ) {
			// the first frame sends the mode once; nobody listens yet, so the
			// guest refuses it and isn't led.
			pair.m_host.frame( 10 );
			pair.m_host.frame( 11 );
			const bool sent    = pair.m_host.m_sent == std::vector< std::string >{ "mode run" };
			const bool unheard = !pair.deliver( 0 ) && !pair.m_guest.m_link.host_leads_mode( );
			pair.m_guest.m_link.set_mode_listener( hear_mode, &heard );

			// the guest applies it on its next frame, outside the line's command.
			const bool taken = pair.deliver( 0 ) && heard.m_modes.empty( ) && pair.m_guest.m_link.host_leads_mode( );
			pair.m_guest.frame( 11 );
			const bool led = heard.m_modes == std::vector< run_mode_t >{ run_mode_t::run } &&
			                 !pair.m_host.m_link.host_leads_mode( );

			// a switch goes out on the next frame, once.
			pair.m_host.m_mode = run_mode_t::practice;
			pair.m_host.frame( 12 );
			pair.m_host.frame( 13 );
			const bool delivered = pair.m_host.m_sent.size( ) == 2 && pair.m_host.m_sent[ 1 ] == "mode practice" &&
			                       pair.deliver( 1 );
			pair.m_guest.frame( 12 );
			pair.m_guest.frame( 13 );
			const bool switched = delivered &&
			                      heard.m_modes == std::vector< run_mode_t >{ run_mode_t::run, run_mode_t::practice };

			// a broken line is refused.
			const bool broken = !pair.deliver_text( "mode fly" ) && !pair.deliver_text( "mode" ) &&
			                    heard.m_modes.size( ) == 2;

			return sent && unheard && taken && led && switched && broken;
		}

		bool mode_stops_with_partner( pair_t& pair ) {
			// the guest leaves: it isn't led any more. the host tells the next
			// P2SR guest again.
			pair.m_guest.m_role = coop_role_t::none;
			pair.m_guest.frame( 14 );
			const bool left       = !pair.m_guest.m_link.host_leads_mode( );
			pair.m_host.m_partner = coop_partner_t::unknown;
			pair.m_host.frame( 15 );
			pair.m_host.m_partner = coop_partner_t::p2sr;
			pair.m_host.frame( 16 );
			const bool again = pair.m_host.m_sent.size( ) == 3 && pair.m_host.m_sent[ 2 ] == "mode practice";

			// a stock partner: nothing goes out.
			pair.m_host.m_partner = coop_partner_t::stock;
			pair.m_host.m_mode    = run_mode_t::run;
			pair.m_host.frame( 17 );
			const bool stock = pair.m_host.m_sent.size( ) == 3;

			// unsubscribed again.
			pair.m_guest.m_link.set_mode_listener( nullptr, nullptr );
			return left && again && stock;
		}

		// the host's mode goes to its P2SR guest once it is known and again on
		// every switch, the link's row on or not; the guest follows it and is
		// led until the session ends. a stock partner gets nothing.
		bool test_coop_link_mode( ) {
			pair_t pair;
			pair.m_host.m_share_mode  = true;
			pair.m_guest.m_share_mode = true;

			// a new pair.
			if( !pair.install( ) )
				return false;

			// the link's timer sync off.
			pair.m_host.m_link.set_enabled( false );
			pair.m_guest.m_link.set_enabled( false );

			mode_heard_t heard;
			return mode_reaches_guest( pair, heard ) && mode_stops_with_partner( pair );
		}

		// restart requests and answers heard.
		struct restart_heard_t {
			std::vector< coop::restart_answer_t > m_answers;
			std::size_t                           m_runs{ };
			coop::restart_answer_t                m_answer{ coop::restart_answer_t::done };
		};

		// counts the request and answers as told.
		coop::restart_answer_t take_restart( void* context ) {
			auto& state = *static_cast< restart_heard_t* >( context );
			++state.m_runs;

			return state.m_answer;
		}

		// keeps every answer.
		void hear_restart_answer( void* context, coop::restart_answer_t answer ) {
			static_cast< restart_heard_t* >( context )->m_answers.push_back( answer );
		}

		// the host's frames until the next read of the guest's setting.
		void poll_restart( player_t& host ) {
			for( std::uint32_t frame = 0; frame <= coop::restart_poll_frames; ++frame )
				host.frame( host.m_state.m_tick + 1 );
		}

		// a stock host is never asked: the guest's request doesn't go out.
		bool restart_skips_stock_host( ) {
			pair_t stock;

			if( !stock.install( ) )
				return false;

			// so nothing is sent or set.
			stock.m_guest.m_partner = coop_partner_t::stock;
			const bool silent       = !stock.m_guest.m_link.request_restart( ) && stock.m_guest.m_restart.empty( );

			return silent;
		}

		bool restart_taken_once( pair_t& pair, restart_heard_t& heard ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// a request left from an older connection: noted, never acted on.
			guest.m_restart = "3.9";
			poll_restart( host );
			poll_restart( host );
			const bool stale = host.m_restart == "0" && heard.m_runs == 0 && host.m_sent.empty( );

			// a request: the host acts on it once and answers.
			const bool asked = guest.m_link.request_restart( ) && guest.m_restart == "7.1";
			poll_restart( host );
			poll_restart( host );
			const bool acted = heard.m_runs == 1 && host.m_sent == std::vector< std::string >{ "restart 7.1 done" } &&
			                   host.m_link.restarts( ) == 1;

			// the answer reaches the guest once; a repeat or another id is refused.
			const bool answered = pair.deliver( 0 ) &&
			                      heard.m_answers ==
			                          std::vector< coop::restart_answer_t >{ coop::restart_answer_t::done } &&
			                      !pair.deliver( 0 ) && !pair.deliver_text( "restart 7.2 done" ) &&
			                      !pair.deliver_text( "restart 7.1" ) && heard.m_answers.size( ) == 1;

			return stale && asked && acted && answered;
		}

		bool restart_refused( pair_t& pair, restart_heard_t& heard ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// the next one: a busy host ignores it and says so.
			heard.m_answer = coop::restart_answer_t::busy;
			guest.m_link.request_restart( );
			poll_restart( host );
			const bool busy = heard.m_runs == 2 && host.m_sent.size( ) == 2 && host.m_sent[ 1 ] == "restart 7.2 busy" &&
			                  pair.deliver( 1 ) && heard.m_answers.back( ) == coop::restart_answer_t::busy &&
			                  host.m_link.restarts( ) == 1;

			// a broken value is noted and not acted on; an older id is answered no more.
			guest.m_restart = "7.x";
			poll_restart( host );
			const bool broken = heard.m_runs == 2 && host.m_sent.size( ) == 2 &&
			                    !pair.deliver_text( "restart 7.2 fly" );

			return busy && broken;
		}

		// a guest's restart request: the host takes each once, acts and answers, and the guest hears the
		// answer to its latest once. a value the guest came with is never acted on, a stock host never asked.
		bool test_coop_link_restart( ) {
			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;
			restart_heard_t heard;

			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			host.m_link.set_restart_listener( take_restart, &heard );
			guest.m_link.set_restart_answer_listener( hear_restart_answer, &heard );

			const bool passed = restart_taken_once( pair, heard ) && restart_refused( pair, heard );

			// unsubscribed again.
			host.m_link.set_restart_listener( nullptr, nullptr );
			guest.m_link.set_restart_answer_listener( nullptr, nullptr );

			return passed && restart_skips_stock_host( );
		}

		// the spot the guest asks to go to.
		const coop::teleport_request_t test_spot{
		    { 1.5f, -2.25f, 64.0f }, { 10.0f, 90.0f, 0.0f }, { 0.0f, 0.0f, -300.0f } };

		// a request line parsed as the host parses its words.
		bool parses_teleport( const std::string& line, char* id, std::size_t size, coop::teleport_request_t& read ) {
			const std::vector< std::string > split     = split_words( line );
			std::vector< const char* >       arguments = as_arguments( split );

			return coop::parse_teleport_request( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ),
			                                     id, size, read );
		}

		// the line's text, both ways, and what the host refuses.
		bool teleport_text( ) {
			char                     text[ max_coop_line + 1 ];
			char                     id[ 32 ];
			coop::teleport_request_t read{ };
			const bool formatted = coop::format_teleport_request( "7.1", test_spot, text, sizeof( text ) ) > 0 &&
			                       coop_line_safe( text ) &&
			                       std::string( text ).rfind( "teleport 7.1 1.500 -2.250 64.000 ", 0 ) == 0;
			const bool round = parses_teleport( text + std::strlen( "teleport " ), id, sizeof( id ), read ) &&
			                   std::strcmp( id, "7.1" ) == 0 && read.m_position.m_y == -2.25f &&
			                   read.m_angles.m_y == 90.0f && read.m_velocity.m_z == -300.0f;
			bool strict = true;

			// bad texts don't parse.
			for( const char* bad :
			     { "", "7.1", "7.1 1 2 3 4 5 6 7 8", "7.1 1 2 3 4 5 6 7 8 9 10", "7.x 1 2 3 4 5 6 7 8 9",
			       ".1 1 2 3 4 5 6 7 8 9", "7. 1 2 3 4 5 6 7 8 9", "7.1.2 1 2 3 4 5 6 7 8 9", "7.1 1 2 3 4 5 6 7 8 nan",
			       "7.1 1 2 3 4 5 6 7 8 1e9", "7.1 1 2 3 4 5 6 7 8 9x", "7.1 1 2 3 4 5 6 7 8  9" } )
				strict = strict && !parses_teleport( bad, id, sizeof( id ), read );

			// answers parse too.
			coop_teleport_answer_t answer{ };
			const bool             answer_words = coop::parse_teleport_answer( "run", answer ) &&
			                          answer == coop_teleport_answer_t::run_mode &&
			                          !coop::parse_teleport_answer( "fly", answer );

			pair_t pair;

			return formatted && round && strict && answer_words;
		}

		// teleport requests and answers heard.
		struct teleport_heard_t {
			std::vector< coop::teleport_request_t > m_requests;
			std::vector< coop_teleport_answer_t >   m_answers;
			coop_teleport_answer_t                  m_answer{ coop_teleport_answer_t::done };
		};

		// keeps the request and answers as told.
		coop_teleport_answer_t take_teleport( void* context, const coop::teleport_request_t& request ) {
			auto& state = *static_cast< teleport_heard_t* >( context );
			state.m_requests.push_back( request );

			return state.m_answer;
		}

		// keeps every answer.
		void hear_teleport_answer( void* context, coop_teleport_answer_t taken ) {
			static_cast< teleport_heard_t* >( context )->m_answers.push_back( taken );
		}

		// a second of frames on both sides.
		void play_second( pair_t& pair ) {
			for( std::int32_t frame = 0; frame < 64; ++frame ) {
				pair.m_host.frame( pair.m_host.m_state.m_tick + 1 );
				pair.m_guest.frame( pair.m_host.m_state.m_tick );
			}
		}

		// the host acts on each request and answers, or says why not.
		bool teleport_answered( pair_t& pair, teleport_heard_t& heard ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// a request: the host acts on it and answers; the guest hears it once.
			const bool asked = !guest.m_link.teleport_problem( ) && guest.m_link.request_teleport( test_spot ) &&
			                   guest.m_asks.size( ) == 1 &&
			                   guest.m_asks[ 0 ].rfind( "teleport 7.1 1.500 -2.250 64.000 ", 0 ) == 0;
			const bool acted = pair.ask( 0 ) && heard.m_requests.size( ) == 1 &&
			                   heard.m_requests[ 0 ].m_position.m_z == 64.0f &&
			                   host.m_sent == std::vector< std::string >{ "teleport 7.1 done" } &&
			                   host.m_link.teleports( ) == 1;
			const bool answered = pair.deliver( 0 ) &&
			                      heard.m_answers ==
			                          std::vector< coop_teleport_answer_t >{ coop_teleport_answer_t::done } &&
			                      !pair.deliver( 0 ) && !pair.deliver_text( "teleport 7.2 done" ) &&
			                      !pair.deliver_text( "teleport 7.1" ) && heard.m_answers.size( ) == 1;

			// a host that refuses says so, and doesn't count it; a broken line is dropped.
			heard.m_answer = coop_teleport_answer_t::refused;
			guest.m_link.request_teleport( test_spot );
			const bool refused = pair.ask( 1 ) && host.m_sent.size( ) == 2 &&
			                     host.m_sent[ 1 ] == "teleport 7.2 refused" && pair.deliver( 1 ) &&
			                     heard.m_answers.back( ) == coop_teleport_answer_t::refused &&
			                     host.m_link.teleports( ) == 1;
			const bool broken = !pair.pass_text( "teleport 7.3 1 2 3", true ) && !pair.pass_text( "fly 7.3", true ) &&
			                    heard.m_requests.size( ) == 2;
			heard.m_answer = coop_teleport_answer_t::done;

			return asked && acted && answered && refused && broken;
		}

		// no cap per connection, only per second.
		bool teleport_uncapped( pair_t& pair ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// no cap: 600 loads in one connection, never more than the rate a second.
			play_second( pair );
			std::size_t loads{ }, held{ };

			// many teleports in a row.
			for( std::int32_t round_of = 0; round_of < 61; ++round_of ) {
				for( std::uint32_t load = 0; load < coop::max_teleports_per_second; ++load ) {
					if( guest.m_link.request_teleport( test_spot ) && pair.ask( guest.m_asks.size( ) - 1 ) )
						++loads;
				}

				held += guest.m_link.teleport_problem( ) && !guest.m_link.request_teleport( test_spot ) ? 1 : 0;
				play_second( pair );
			}

			// every load within the rate was taken, each one over it held back.
			const bool uncapped = loads == 610 && held == 61 && host.m_link.teleports( ) == 611 &&
			                      !guest.m_link.teleport_problem( );

			return uncapped;
		}

		// an older or stock host is never asked.
		bool teleport_skips_old_hosts( ) {
			// an older P2SR host: the guest says why and asks nothing; a host
			// takes nothing from an older guest.
			pair_t older;

			if( !older.install( ) )
				return false;

			// neither side's partner can teleport.
			older.m_host.m_protocol = older.m_guest.m_protocol = coop_teleport_protocol - 1;
			const bool old                                     = older.m_guest.m_link.teleport_problem( ) &&
			                 !older.m_guest.m_link.request_teleport( test_spot ) && older.m_guest.m_asks.empty( ) &&
			                 !older.pass_text( "teleport 7.1 1 2 3 0 0 0 0 0 0", true ) && older.m_host.m_sent.empty( );

			// a stock host is never asked.
			pair_t stock;

			if( !stock.install( ) )
				return false;

			// it is asked nothing.
			stock.m_guest.m_partner = coop_partner_t::stock;
			const bool silent       = stock.m_guest.m_link.teleport_problem( ) &&
			                    !stock.m_guest.m_link.request_teleport( test_spot ) && stock.m_guest.m_asks.empty( );

			return old && silent;
		}

		// a guest's bookmark: the host reads the request strictly, acts and answers, with no cap per
		// connection, only per second. a guest with a stock or older host sends nothing, and a host takes no
		// request from an older guest.
		bool test_coop_link_teleport( ) {
			// the text first, then a host and a guest.
			if( !teleport_text( ) )
				return false;

			pair_t pair;

			// a new pair.
			if( !pair.install( ) )
				return false;

			player_t&        host  = pair.m_host;
			player_t&        guest = pair.m_guest;
			teleport_heard_t heard;
			host.m_link.set_teleport_listener( take_teleport, &heard );
			guest.m_link.set_teleport_answer_listener( hear_teleport_answer, &heard );

			const bool passed = teleport_answered( pair, heard ) && teleport_uncapped( pair );

			// unsubscribed again.
			host.m_link.set_teleport_listener( nullptr, nullptr );
			guest.m_link.set_teleport_answer_listener( nullptr, nullptr );

			return passed && teleport_skips_old_hosts( );
		}

		constexpr test_t tests[]{
		    { "coop robot switch", test_robot_switch },
		    { "coop lines", test_coop_lines },
		    { "coop pb setting", test_coop_pb_setting },
		    { "coop settings known", test_coop_settings_known },
		    { "coop link run", test_coop_link_run },
		    { "coop link reorder", test_coop_link_reorder },
		    { "coop link late", test_coop_link_late },
		    { "coop link disconnect", test_coop_link_disconnect },
		    { "coop link stock", test_coop_link_stock },
		    { "coop link spawn", test_coop_link_spawn },
		    { "coop link mode", test_coop_link_mode },
		    { "coop link restart", test_coop_link_restart },
		    { "coop link teleport", test_coop_link_teleport },
		    { "coop reset progress", test_coop_reset_progress },
		    { "coop final time", test_coop_final_time },
		    { "coop fullgame lines", test_coop_fullgame_lines },
		    { "coop fullgame run", test_coop_fullgame_run },
		    { "coop fullgame reorder", test_coop_fullgame_reorder },
		    { "coop fullgame resume", test_coop_fullgame_resume },
		    { "coop fullgame disconnect", test_coop_fullgame_disconnect },
		    { "coop fullgame stock", test_coop_fullgame_stock },
		    { "coop remote view", test_remote_view },
		    { "coop swap messages", test_swap_messages },
		    { "coop swap host asks", test_swap_host_asks },
		    { "coop swap line heard next frame", test_swap_line_heard_next_frame },
		    { "coop swap host leaves without drop", test_swap_host_leaves_without_drop },
		    { "coop swap guest asks", test_swap_guest_asks },
		    { "coop swap both ask", test_swap_both_ask },
		    { "coop swap withdrawn", test_swap_withdrawn },
		    { "coop swap stock partner", test_swap_stock_partner },
		    { "coop swap timeout", test_swap_timeout },
		    { "coop swap link drop", test_swap_link_drop },
		};
	}

	test_table_t coop_tests( ) noexcept {
		return make_table( tests );
	}
}
