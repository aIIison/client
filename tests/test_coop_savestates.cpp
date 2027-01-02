#include "config.h"
#include "coop/coop_link.h"
#include "coop_test_support.h"
#include "practice/practice.h"
#include "practice_support.h"
#include "private_member.h"
#include "run/timer.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// savestates in online coop: a host and a guest, each with the client's practice tools and its link.
namespace p2sr::tests {
	namespace {
		using practice::Savestates;

		std::string Savestates::* g_start_problem{ };

		// one player in challenge mode and Practice mode, in a start with instant savestates.
		struct savestate_side_t : practice_rig_t {
			coop::Link&                 m_link{ m_client.get< coop::Link >( ) };
			timer::Timer&               m_timer{ m_client.get< timer::Timer >( ) };
			std::vector< std::string >& m_sent{ m_game.m_coop_lines };

			bool start( coop_role_t role ) {
				set_savestates( true );

				if( !practice_rig_t::start( coop_map ) || !m_client.start< timer::Timer, coop::Link >( ) )
					return false;

				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				m_state.m_coop_role         = role;
				partner( coop_partner_t::p2sr, coop_protocol );

				m_client.events( ).dispatch( map_loaded_event_t{ coop_map } );
				m_client.events( ).dispatch( level_start_event_t{ coop_map, 0 } );
				set_mode( run_mode_t::practice );

				return true;
			}

			// who plays with this one.
			void partner( coop_partner_t partner, std::int32_t protocol ) {
				m_game.m_partner          = partner;
				m_game.m_partner_protocol = protocol;
			}

			void frame( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_client.events( ).dispatch( frame_event_t{ 1, 0.016f, &m_state } );
			}

			// the game's challenge mode timer starts and stops.

			void start_attempt( std::int32_t tick ) {
				frame( tick );
				m_client.events( ).dispatch( cm_timer_start_event_t{ tick } );
			}

			void stop_attempt( std::int32_t tick, std::int32_t ticks, bool finished ) {
				frame( tick );
				m_client.events( ).dispatch( cm_timer_stop_event_t{ tick, ticks, finished } );
			}

			// whether this is all the player got to read since the last look.
			bool reads( const std::string& toast ) {
				return new_toasts( ) == toast + "\n";
			}
		};

		// a host and a guest in an attempt with one split.
		struct savestate_pair_t {
			savestate_side_t m_host;
			savestate_side_t m_guest;
			std::size_t      m_delivered{ };  // of the host's lines

			bool start( ) {
				if( !m_host.start( coop_role_t::host ) || !m_guest.start( coop_role_t::guest ) )
					return false;

				m_host.start_attempt( 100 );
				m_guest.start_attempt( 103 );
				split( "first", 200 );

				m_host.new_toasts( );
				m_guest.new_toasts( );

				return true;
			}

			// a line of the host's, as its guest's console gets it. false when the guest didn't take it.
			bool tell_guest( const std::string& line ) {
				const std::vector< std::string > words     = split_words( line );
				const std::vector< const char* > arguments = as_arguments( words );

				return m_guest.m_link.receive( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ) );
			}

			// a line of the guest's, as its host gets it.
			bool tell_host( const std::string& line ) {
				const std::vector< std::string > words     = split_words( line );
				const std::vector< const char* > arguments = as_arguments( words );

				return m_host.m_link.receive_ask( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ) );
			}

			// every line of the host's that the guest hasn't yet, in order.
			void deliver( ) {
				for( ; m_delivered < m_host.m_sent.size( ); ++m_delivered )
					tell_guest( m_host.m_sent[ m_delivered ] );
			}

			// the guest's last request goes to the host, and the answer comes back.
			bool ask( ) {
				const bool taken = tell_host( m_guest.m_sent.back( ) );
				deliver( );

				return taken;
			}

			// a split of the host's at a tick, which reaches the guest.
			void split( const char* name, std::int32_t tick ) {
				m_host.frame( tick );
				m_host.m_timer.split( name, tick );
				deliver( );
			}

			// the host's game does what it was asked for ("save 1") at a tick: a load takes the tick back.
			bool run( const char* asked, std::int32_t tick ) {
				m_host.frame( tick );
				if( !m_host.do_savestate( asked ) )
					return false;

				deliver( );

				// both games go on from there.
				m_host.frame( tick );
				m_guest.frame( tick );

				return true;
			}

			// both timers show the same time and splits.
			bool agree( std::int32_t ticks, std::size_t splits ) const {
				const timer::Timer& host  = m_host.m_timer;
				const timer::Timer& guest = m_guest.m_timer;
				if( host.ticks( ) != ticks || guest.ticks( ) != ticks || host.state( ) != guest.state( ) )
					return false;

				if( host.split_count( ) != splits || guest.split_count( ) != splits )
					return false;

				for( std::size_t index = 0; index < splits; ++index ) {
					const split_t& ours   = host.splits( )[ index ].m_split;
					const split_t& theirs = guest.splits( )[ index ].m_split;
					if( ours.m_ticks != theirs.m_ticks || !text_is( ours.m_name, theirs.m_name ) )
						return false;
				}

				return true;
			}
		};

		// the host's load takes both timers back, and the attempt goes on from there on both.
		bool loads_both( savestate_pair_t& pair ) {
			pair.m_host.savestate( "save", "1" );
			const bool saved = pair.run( "save 1", 300 ) && pair.m_host.m_sent.back( ) == "savestate saved 1" &&
			                   pair.m_guest.reads( "your host saved savestate 1" ) && pair.agree( 200, 1 );

			// a second split, then back to before it.
			pair.split( "second", 400 );
			pair.m_host.savestate( "load", "1" );
			const bool loaded = pair.run( "load 1", 301 ) && pair.m_guest.reads( "your host loaded savestate 1" ) &&
			                    pair.agree( 201, 1 );

			// the second split comes again, at another time.
			pair.split( "second", 350 );
			pair.m_guest.frame( 350 );

			return saved && loaded && pair.agree( 250, 2 );
		}

		// a finished attempt and the next one go back too: the guest still takes the lines after the load.
		bool loads_past_attempts( savestate_pair_t& pair ) {
			pair.m_host.stop_attempt( 500, 400, true );
			pair.deliver( );
			const bool finished = pair.m_guest.m_timer.state( ) == timer::timer_state_t::finished;

			pair.m_host.savestate( "load", "1" );
			const bool running = pair.run( "load 1", 301 ) && pair.agree( 201, 1 );

			// a new attempt from a restart, then the load.
			pair.m_host.stop_attempt( 310, 210, false );
			pair.m_host.start_attempt( 400 );
			pair.split( "first", 450 );
			pair.m_host.savestate( "load", "1" );
			const bool back = pair.run( "load 1", 301 ) && pair.agree( 201, 1 );

			pair.split( "second", 330 );
			pair.m_guest.frame( 330 );

			return finished && running && back && pair.agree( 230, 2 );
		}

		bool test_coop_savestates_follow( ) {
			savestate_pair_t pair;
			if( !pair.start( ) || !loads_both( pair ) || !loads_past_attempts( pair ) )
				return false;

			// a guest that never heard of the save keeps its timer.
			const timer::Timer& timer  = pair.m_guest.m_timer;
			const std::int32_t  before = timer.ticks( );
			pair.tell_guest( "savestate loaded 5" );

			return timer.ticks( ) == before && timer.split_count( ) == 2;
		}

		// the guest asks, the host's game does it, and each reads whose it was.
		bool guest_gets_one( savestate_pair_t& pair ) {
			pair.m_guest.savestate( "save", "2" );

			// "savestate <session>.1 save 2"; the host's session is the time it started.
			const std::vector< std::string > asked = split_words( pair.m_guest.m_sent.back( ) );
			if( asked.size( ) != 4 || !ends_with( asked[ 1 ], ".1" ) || asked[ 2 ] != "save" || asked[ 3 ] != "2" )
				return false;

			const bool taken = pair.ask( ) && pair.m_host.asked_savestate( ) == "save 2" &&
			                   pair.m_host.m_sent.back( ) == "savestate_answer " + asked[ 1 ] + " taken";

			const bool waits = pair.m_guest.new_toasts( ).empty( );
			const bool saved = pair.run( "save 2", 300 ) && pair.m_guest.reads( "savestate 2 saved" ) &&
			                   pair.m_host.reads( "savestate 2 saved for your coop guest (0 MB) in 12 ms" );

			pair.m_guest.savestate( "load", "2" );
			pair.ask( );

			return taken && waits && saved && pair.run( "load 2", 301 ) && pair.m_guest.reads( "savestate 2 loaded" ) &&
			       pair.m_host.reads( "savestate 2 loaded for your coop guest in 12 ms" ) && pair.agree( 201, 1 );
		}

		// asks once more and gives what the guest reads.
		std::string guest_reads( savestate_pair_t& pair, const char* verb, const char* slot ) {
			pair.m_guest.new_toasts( );
			pair.m_guest.savestate( verb, slot );
			pair.ask( );

			return pair.m_guest.new_toasts( );
		}

		// every no reaches the guest with its reason, the host's own words where it has some.
		bool guest_reads_why( savestate_pair_t& pair ) {
			savestate_side_t& host = pair.m_host;

			const bool empty = guest_reads( pair, "load", "7" ) ==
			                   "savestate 7 didn't load: nothing is saved there on this map\n";

			Config&            config = host.m_client.config( );
			const setting_id_t row    = config.find( practice::guest_savestates_setting );
			config.set_toggle( row, false );
			const bool refused = guest_reads( pair, "save", "2" ).find( "refuses guest savestates" ) != std::string::npos;
			config.set_toggle( row, true );

			host.set_mode( run_mode_t::run );
			const bool run = guest_reads( pair, "save", "2" ).find( "isn't in Practice mode" ) != std::string::npos;
			host.set_mode( run_mode_t::practice );

			std::string& start_problem = host.m_client.get< Savestates >( ).*g_start_problem;
			start_problem              = "savestates need a restart (Settings, 100% sure)";
			const bool start           = guest_reads( pair, "save", "2" ) == "savestate 2 wasn't saved: your host's game says "
			                                                                 "savestates need a restart (Settings, 100% sure)\n";
			start_problem.clear( );

			// nothing of that reached the host's game.
			const bool untouched = host.asked_savestate( ) == "";

			// one of the host's own is on its way.
			host.savestate( "save", "3" );
			const bool busy = guest_reads( pair, "load", "2" ).find( "try again" ) != std::string::npos &&
			                  host.do_savestate( "save 3" );

			// one the game started and couldn't finish.
			const bool taken = guest_reads( pair, "load", "2" ) == "your host saved savestate 3\n";
			const bool failed =
			    host.do_savestate( "load 2", "it's from before your partner joined this level" );
			pair.deliver( );

			return empty && refused && run && start && untouched && busy && taken && failed &&
			       pair.m_guest.reads( "savestate 2 didn't load: your host's game says it's from before your "
			                           "partner joined this level" );
		}

		bool test_coop_savestates_guest( ) {
			savestate_pair_t pair;
			if( !pair.start( ) || !guest_gets_one( pair ) )
				return false;

			// a second passes: the requests of one second are limited.
			for( std::int32_t frame = 0; frame < 64; ++frame )
				pair.m_guest.frame( 301 );

			if( !guest_reads_why( pair ) )
				return false;

			// a failed one of the host's own is nothing to its guest.
			pair.m_host.savestate( "save", "1" );
			const std::size_t sent = pair.m_host.m_sent.size( );

			return pair.m_host.do_savestate( "save 1", "no" ) && pair.m_host.m_sent.size( ) == sent;
		}

		// one the host took in Practice doesn't run once it is in Run mode, and both players read why.
		bool dropped_with_practice( savestate_pair_t& pair ) {
			pair.m_guest.savestate( "load", "2" );
			pair.ask( );

			const bool waited = pair.m_host.asked_savestate( ) == "load 2";
			pair.m_host.set_mode( run_mode_t::run );
			pair.deliver( );

			const bool told =
			    pair.m_host.reads( "savestate 2 couldn't load for your coop guest: Practice mode ended" ) &&
			    pair.m_guest.reads( "savestate 2 didn't load: your host's game says Practice mode ended" );
			pair.m_host.set_mode( run_mode_t::practice );
			pair.deliver( );

			return waited && pair.m_host.asked_savestate( ) == "" && told;
		}

		// a second request before the first one ran: the guest's own game says so, and the first is still its own.
		bool asks_one_at_a_time( savestate_pair_t& pair ) {
			const std::size_t asks = pair.m_guest.m_sent.size( );
			pair.m_guest.m_lines.clear( );
			pair.m_guest.savestate( "save", "3" );
			pair.m_guest.savestate( "load", "3" );
			const bool one = pair.m_guest.m_sent.size( ) == asks + 1 &&
			                 pair.m_guest.m_lines == "[p2sr] savestate: one is being saved or loaded already\n";

			pair.ask( );
			return one && pair.run( "save 3", 302 ) && pair.m_guest.reads( "savestate 3 saved" );
		}

		// a request whose link was lost blocks no later one.
		bool asks_after_lost_link( savestate_pair_t& pair ) {
			savestate_side_t& guest = pair.m_guest;
			guest.savestate( "save", "4" );

			guest.partner( coop_partner_t::unknown, 0 );
			guest.savestate( "save", "4" );
			guest.partner( coop_partner_t::p2sr, coop_protocol );

			const std::size_t asks = guest.m_sent.size( );
			guest.savestate( "save", "4" );

			return guest.m_sent.size( ) == asks + 1;
		}

		bool test_coop_savestates_waiting( ) {
			savestate_pair_t pair;
			return pair.start( ) && guest_gets_one( pair ) && dropped_with_practice( pair ) &&
			       asks_one_at_a_time( pair ) && asks_after_lost_link( pair );
		}

		// neither side of a pair uses savestates while the other can't follow, and says why.
		bool refused_with( coop_partner_t partner, std::int32_t protocol, const char* host_reads,
		                   const char* guest_reads ) {
			savestate_pair_t pair;
			if( !pair.start( ) )
				return false;

			pair.m_host.partner( partner, protocol );
			pair.m_guest.partner( partner, protocol );

			pair.m_host.savestate( "save", "1" );
			pair.m_guest.savestate( "save", "1" );

			return pair.m_host.said( host_reads ) && pair.m_guest.said( guest_reads ) &&
			       pair.m_host.asked_savestate( ) == "" && pair.m_guest.m_sent.empty( ) &&
			       !pair.tell_host( "savestate 7.1 save 1" );
		}

		bool test_coop_savestates_partners( ) {
			const std::int32_t older = coop_savestate_protocol - 1;

			return refused_with( coop_partner_t::p2sr, older, "your partner's P2SR is older",
			                     "your host's P2SR is older" ) &&
			       refused_with( coop_partner_t::stock, 0, "your partner doesn't run P2SR",
			                     "your host doesn't run P2SR" ) &&
			       refused_with( coop_partner_t::unknown, 0, "isn't in the game yet", "isn't in the game yet" );
		}

		// lines that aren't whole change nothing.
		bool test_coop_savestates_lines( ) {
			savestate_pair_t pair;
			if( !pair.start( ) )
				return false;

			bool strict = true;
			for( const char* line :
			     { "savestate saved", "savestate saved 0", "savestate saved 10", "savestate kept 1",
			       "savestate_answer 7.1", "savestate_answer 7.1 maybe", "savestate_answer 7.9 taken" } )
				strict = strict && !pair.tell_guest( line );

			for( const char* line : { "savestate 7.1 save", "savestate 7.1 keep 1", "savestate 7 save 1",
			                          "savestate 7.1 save 0", "savestate 7.1 load 1 2" } )
				strict = strict && !pair.tell_host( line );

			return strict && pair.m_host.asked_savestate( ) == "" && pair.m_guest.new_toasts( ).empty( );
		}

		constexpr test_t tests[]{
		    { "coop savestates follow", test_coop_savestates_follow },
		    { "coop savestates guest", test_coop_savestates_guest },
		    { "coop savestates waiting", test_coop_savestates_waiting },
		    { "coop savestates partners", test_coop_savestates_partners },
		    { "coop savestates lines", test_coop_savestates_lines },
		};
	}

	template struct private_member_t< g_start_problem, &Savestates::m_start_problem >;

	const add_tests_t add{ tests };
}
