#include "config.h"
#include "coop/coop_link.h"
#include "coop_test_support.h"
#include "practice/practice.h"
#include "test_support.h"
#include "tests.h"

#include <string>
#include <vector>

// savestates in online coop: a host and a guest with the practice tools and the link of the client.
namespace p2sr::tests {
	namespace {
		using practice::instant_done_t;
		using practice::Practice;

		// one player's practice tools, wired to its link as the client does it.
		struct savestate_side_t {
			player_t* m_player{ };
			Config    m_config;
			Practice  m_practice;

			// the host's game: what it was told to do, and what keeps it from it.
			std::vector< std::string > m_operations;
			const char*                m_start_problem{ };
			bool                       m_busy{ };
			instant_done_t             m_waiting{ };  // the one it took last; slot 0: it ran

			// what this player reads.
			std::vector< std::string > m_lines;
			std::vector< std::string > m_toasts;

			static savestate_side_t& of( void* context ) {
				return *static_cast< savestate_side_t* >( context );
			}

			static bool operation( void* context, bool load, std::size_t slot ) {
				savestate_side_t& side = of( context );
				if( side.m_busy )
					return false;

				side.m_operations.push_back( ( load ? "load " : "save " ) + std::to_string( slot ) );
				side.m_waiting = { load, slot, true, 12.0, 1024, "" };

				return true;
			}

			static void drop_operation( void* context, const char* why ) {
				savestate_side_t& side = of( context );
				if( side.m_waiting.m_slot )
					side.done( side.m_waiting.m_load, side.m_waiting.m_slot, why );
			}

			static bool tell_guest( void* context, coop_savestate_news_t news, std::size_t slot, const char* why ) {
				coop::Link& link = of( context ).m_player->m_link;
				if( news == coop_savestate_news_t::failed )
					return link.savestate_failed( slot, why );

				return link.savestate_done( news == coop_savestate_news_t::loaded, slot );
			}

			// the tools' side of the client.
			practice::practice_sources_t sources( ) {
				practice::practice_sources_t sources{ };
				sources.m_events    = &m_player->m_events;
				sources.m_config    = &m_config;
				sources.m_state     = &m_player->m_state;
				sources.m_timer     = &m_player->m_timer;
				sources.m_user_data = "";
				sources.m_context   = this;

				sources.m_run  = []( void*, const char* ) { return true; };
				sources.m_cvar = []( void*, const char*, float& ) { return true; };
				sources.m_row  = []( void*, feature_t ) { return true; };
				sources.m_mode = []( void* context ) { return of( context ).m_player->m_mode; };

				sources.m_toast = []( void* context, const char* text ) {
					of( context ).m_toasts.emplace_back( text );
				};

				sources.m_instant         = operation;
				sources.m_drop_instant    = drop_operation;
				sources.m_instant_problem = []( void* context ) { return of( context ).m_start_problem; };
				sources.m_partner_problem = []( void* context ) {
					return of( context ).m_player->m_link.savestate_problem( );
				};
				sources.m_ask_savestate = []( void* context, bool load, std::size_t slot ) {
					return of( context ).m_player->m_link.request_savestate( { load, slot } );
				};
				sources.m_tell_guest = tell_guest;

				return sources;
			}

			bool install( player_t& player ) {
				m_player          = &player;
				m_player->m_mode  = run_mode_t::practice;
				coop::Link& link  = m_player->m_link;
				const auto  reply = []( void* context, const coop::savestate_request_t& request ) {
                    return of( context ).m_practice.guest_savestate( request.m_load, request.m_slot );
				};
				const auto answer = []( void* context, coop_savestate_answer_t taken, const char* why ) {
					of( context ).m_practice.savestate_answered( taken, why );
				};
				const auto news = []( void* context, coop_savestate_news_t what, std::size_t slot, const char* why ) {
					of( context ).m_practice.host_savestate( what, slot, why );
				};
				link.set_savestate_listener( reply, this );
				link.set_savestate_answer_listener( answer, news, this );

				return m_practice.install( sources( ) );
			}

			// the player's own command.
			void use( const char* verb, const char* slot ) {
				const char* arguments[]{ "p2sr_savestate", verb, slot };
				const auto  collect = []( void* context, const char* line ) {
                    of( context ).m_lines.emplace_back( line );
				};
				m_practice.savestate( 3, arguments, collect, this );
			}

			// the game did it, or couldn't.
			void done( bool load, std::size_t slot, const char* error = "" ) {
				m_waiting = { };
				Practice::instant_done( &m_practice, instant_done_t{ load, slot, !error[ 0 ], 12.0, 1024, error } );
			}

			bool reads( const char* text ) const {
				return !m_toasts.empty( ) && m_toasts.back( ) == text;
			}
		};

		// a host and a guest in Practice mode, in an attempt with one split.
		struct savestate_pair_t {
			pair_t           m_pair;
			savestate_side_t m_host;
			savestate_side_t m_guest;

			bool install( ) {
				if( !m_pair.install( ) || !m_host.install( m_pair.m_host ) || !m_guest.install( m_pair.m_guest ) )
					return false;

				m_pair.m_host.start( 100 );
				m_pair.m_guest.start( 103 );
				split( "first", 200 );

				return true;
			}

			// a split of the host's at a tick, which reaches the guest.
			void split( const char* name, std::int32_t tick ) {
				m_pair.m_host.frame( tick );
				m_pair.m_host.m_timer.split( name, tick );
				m_pair.deliver_all( );
			}

			// the host's game runs an operation at a tick: a load takes the tick back.
			void run( bool load, std::size_t slot, std::int32_t tick ) {
				m_pair.m_host.frame( tick );
				m_host.done( load, slot );
				m_pair.deliver_all( );

				// both games go on from there.
				m_pair.m_host.frame( tick );
				m_pair.m_guest.frame( tick );
			}

			// both timers show the same time and splits.
			bool agree( std::int32_t ticks, std::size_t splits ) const {
				const timer::Timer& host  = m_pair.m_host.m_timer;
				const timer::Timer& guest = m_pair.m_guest.m_timer;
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
			pair.m_host.use( "save", "1" );
			pair.run( false, 1, 300 );
			const bool saved = pair.m_host.m_operations == std::vector< std::string >{ "save 1" } &&
			                   pair.m_pair.m_host.m_sent.back( ) == "savestate saved 1" &&
			                   pair.m_guest.reads( "your host saved savestate 1" ) && pair.agree( 200, 1 );

			// a second split, then back to before it.
			pair.split( "second", 400 );
			pair.m_host.use( "load", "1" );
			pair.run( true, 1, 301 );
			const bool loaded = pair.m_guest.reads( "your host loaded savestate 1" ) && pair.agree( 201, 1 );

			// the second split comes again, at another time.
			pair.split( "second", 350 );
			pair.m_pair.m_guest.frame( 350 );

			return saved && loaded && pair.agree( 250, 2 );
		}

		// a finished attempt and the next one go back too: the guest still takes the lines after the load.
		bool loads_past_attempts( savestate_pair_t& pair ) {
			pair.m_pair.m_host.stop( 500, 400, true );
			pair.m_pair.deliver_all( );
			const bool finished = pair.m_pair.m_guest.m_timer.state( ) == timer::timer_state_t::finished;

			pair.run( true, 1, 301 );
			const bool running = pair.agree( 201, 1 );

			// a new attempt from a restart, then the load.
			pair.m_pair.m_host.stop( 310, 210, false );
			pair.m_pair.m_host.start( 400 );
			pair.split( "first", 450 );
			pair.run( true, 1, 301 );
			const bool back = pair.agree( 201, 1 );

			pair.split( "second", 330 );
			pair.m_pair.m_guest.frame( 330 );

			return finished && running && back && pair.agree( 230, 2 );
		}

		bool test_coop_savestates_follow( ) {
			savestate_pair_t pair;
			if( !pair.install( ) || !loads_both( pair ) || !loads_past_attempts( pair ) )
				return false;

			// a guest that never heard of the save keeps its timer.
			const std::int32_t before = pair.m_pair.m_guest.m_timer.ticks( );
			pair.m_pair.deliver_text( "savestate loaded 5" );

			return pair.m_pair.m_guest.m_timer.ticks( ) == before && pair.m_pair.m_guest.m_timer.split_count( ) == 2;
		}

		// the guest asks, the host's game does it, and each reads whose it was.
		bool guest_gets_one( savestate_pair_t& pair ) {
			pair.m_guest.use( "save", "2" );
			const bool asked = pair.m_pair.m_guest.m_asks == std::vector< std::string >{ "savestate 7.1 save 2" } &&
			                   pair.m_pair.ask( 0 ) &&
			                   pair.m_host.m_operations == std::vector< std::string >{ "save 2" } &&
			                   pair.m_pair.m_host.m_sent.back( ) == "savestate_answer 7.1 taken";

			pair.m_pair.deliver_all( );
			const bool waits = pair.m_guest.m_toasts.empty( );
			pair.run( false, 2, 300 );
			const bool saved = pair.m_guest.reads( "savestate 2 saved" ) &&
			                   pair.m_host.reads( "savestate 2 saved for your coop guest (0 MB)" );

			pair.m_guest.use( "load", "2" );
			pair.m_pair.ask( 1 );
			pair.run( true, 2, 301 );

			return asked && waits && saved && pair.m_guest.reads( "savestate 2 loaded" ) &&
			       pair.m_host.reads( "savestate 2 loaded for your coop guest in 12 ms" ) && pair.agree( 201, 1 );
		}

		// asks once more and gives what the guest reads.
		std::string guest_reads( savestate_pair_t& pair, const char* verb, const char* slot ) {
			pair.m_guest.m_toasts.clear( );
			pair.m_guest.use( verb, slot );
			pair.m_pair.ask( pair.m_pair.m_guest.m_asks.size( ) - 1 );
			pair.m_pair.deliver_all( );

			return pair.m_guest.m_toasts.empty( ) ? "" : pair.m_guest.m_toasts.back( );
		}

		// every no reaches the guest with its reason, the host's own words where it has some.
		bool guest_reads_why( savestate_pair_t& pair ) {
			savestate_side_t&  host       = pair.m_host;
			const setting_id_t row        = host.m_config.find( practice::guest_savestates_setting );
			const std::size_t  operations = host.m_operations.size( );

			const bool empty = guest_reads( pair, "load", "7" ) ==
			                   "savestate 7 didn't load: nothing is saved there on this map";

			host.m_config.set_toggle( row, false );
			const bool refused = guest_reads( pair, "save", "2" ).find( "refuses guest savestates" ) !=
			                     std::string::npos;
			host.m_config.set_toggle( row, true );

			pair.m_pair.m_host.m_mode = run_mode_t::run;
			const bool run = guest_reads( pair, "save", "2" ).find( "isn't in Practice mode" ) != std::string::npos;
			pair.m_pair.m_host.m_mode = run_mode_t::practice;

			host.m_busy     = true;
			const bool busy = guest_reads( pair, "load", "2" ).find( "try again" ) != std::string::npos;
			host.m_busy     = false;

			host.m_start_problem = "savestates need a restart (Settings, 100% sure)";
			const bool start = guest_reads( pair, "save", "2" ) == "savestate 2 wasn't saved: your host's game says "
			                                                       "savestates need a restart (Settings, 100% sure)";
			host.m_start_problem = nullptr;

			// nothing of that reached the host's game.
			const bool untouched = host.m_operations.size( ) == operations;

			// one the game started and couldn't finish.
			const bool taken = guest_reads( pair, "load", "2" ).empty( );
			host.done( true, 2, "it's from before your partner joined this level" );
			pair.m_pair.deliver_all( );
			const bool failed =
			    pair.m_guest.reads( "savestate 2 didn't load: your host's game says it's from before your "
			                        "partner joined this level" );

			return empty && refused && run && busy && start && untouched && taken && failed;
		}

		bool test_coop_savestates_guest( ) {
			savestate_pair_t pair;
			if( !pair.install( ) || !guest_gets_one( pair ) )
				return false;

			// a second passes: the requests of one second are limited.
			for( std::int32_t frame = 0; frame < 64; ++frame )
				pair.m_pair.m_guest.frame( 301 );
			if( !guest_reads_why( pair ) )
				return false;

			// a failed one of the host's own is nothing to its guest.
			const std::size_t sent = pair.m_pair.m_host.m_sent.size( );
			pair.m_host.done( true, 1, "no" );

			return pair.m_pair.m_host.m_sent.size( ) == sent;
		}

		void switch_mode( player_t& player, run_mode_t mode ) {
			const run_mode_t previous = player.m_mode;
			player.m_mode             = mode;
			player.m_events.dispatch( mode_changed_event_t{ mode, previous } );
		}

		// one the host took in Practice doesn't run once it is in Run mode, and both players read why.
		bool dropped_with_practice( savestate_pair_t& pair ) {
			pair.m_guest.use( "load", "2" );
			pair.m_pair.ask( pair.m_pair.m_guest.m_asks.size( ) - 1 );
			pair.m_pair.deliver_all( );

			const bool waited = pair.m_host.m_waiting.m_slot == 2;
			switch_mode( pair.m_pair.m_host, run_mode_t::run );
			pair.m_pair.deliver_all( );

			const bool told =
			    pair.m_host.reads( "savestate 2 couldn't load for your coop guest: Practice mode ended" ) &&
			    pair.m_guest.reads( "savestate 2 didn't load: your host's game says Practice mode ended" );
			switch_mode( pair.m_pair.m_host, run_mode_t::practice );

			return waited && !pair.m_host.m_waiting.m_slot && told;
		}

		// a second request before the first one ran: the guest's own game says so, and the first is still its own.
		bool asks_one_at_a_time( savestate_pair_t& pair ) {
			const std::size_t asks = pair.m_pair.m_guest.m_asks.size( );
			pair.m_guest.m_lines.clear( );
			pair.m_guest.use( "save", "3" );
			pair.m_guest.use( "load", "3" );
			const bool one = pair.m_pair.m_guest.m_asks.size( ) == asks + 1 && pair.m_guest.m_lines.size( ) == 1 &&
			                 pair.m_guest.m_lines[ 0 ].find( "saved or loaded already" ) != std::string::npos;

			pair.m_pair.ask( asks );
			pair.run( false, 3, 302 );

			return one && pair.m_guest.reads( "savestate 3 saved" );
		}

		// a request whose link was lost blocks no later one.
		bool asks_after_lost_link( savestate_pair_t& pair ) {
			player_t& guest = pair.m_pair.m_guest;
			pair.m_guest.use( "save", "4" );

			guest.m_partner = coop_partner_t::unknown;
			pair.m_guest.use( "save", "4" );
			guest.m_partner = coop_partner_t::p2sr;

			const std::size_t asks = guest.m_asks.size( );
			pair.m_guest.use( "save", "4" );

			return guest.m_asks.size( ) == asks + 1;
		}

		bool test_coop_savestates_waiting( ) {
			savestate_pair_t pair;
			return pair.install( ) && guest_gets_one( pair ) && dropped_with_practice( pair ) &&
			       asks_one_at_a_time( pair ) && asks_after_lost_link( pair );
		}

		// neither side of a pair uses savestates while the other can't follow, and says why.
		bool refused_with( coop_partner_t partner, std::int32_t protocol, const char* host_reads,
		                   const char* guest_reads ) {
			savestate_pair_t pair;
			if( !pair.install( ) )
				return false;

			for( player_t* player : { &pair.m_pair.m_host, &pair.m_pair.m_guest } ) {
				player->m_partner  = partner;
				player->m_protocol = protocol;
			}

			pair.m_host.use( "save", "1" );
			pair.m_guest.use( "save", "1" );
			const bool said = pair.m_host.m_lines.size( ) == 1 && pair.m_guest.m_lines.size( ) == 1 &&
			                  pair.m_host.m_lines[ 0 ].find( host_reads ) != std::string::npos &&
			                  pair.m_guest.m_lines[ 0 ].find( guest_reads ) != std::string::npos;

			return said && pair.m_host.m_operations.empty( ) && pair.m_pair.m_guest.m_asks.empty( ) &&
			       !pair.m_pair.pass_text( "savestate 7.1 save 1", true );
		}

		bool test_coop_savestates_partners( ) {
			const std::int32_t older = coop_savestate_protocol - 1;

			return refused_with( coop_partner_t::p2sr, older, "your partner's P2SR is older",
			                     "your host's P2SR is older" ) &&
			       refused_with( coop_partner_t::stock, coop_protocol, "your partner doesn't run P2SR",
			                     "your host doesn't run P2SR" ) &&
			       refused_with( coop_partner_t::unknown, coop_protocol, "isn't in the game yet",
			                     "isn't in the game yet" );
		}

		// lines that aren't whole change nothing.
		bool test_coop_savestates_lines( ) {
			savestate_pair_t pair;
			if( !pair.install( ) )
				return false;

			bool strict = true;
			for( const char* line :
			     { "savestate saved", "savestate saved 0", "savestate saved 10", "savestate kept 1",
			       "savestate_answer 7.1", "savestate_answer 7.1 maybe", "savestate_answer 7.9 taken" } )
				strict = strict && !pair.m_pair.deliver_text( line );

			for( const char* line : { "savestate 7.1 save", "savestate 7.1 keep 1", "savestate 7 save 1",
			                          "savestate 7.1 save 0", "savestate 7.1 load 1 2" } )
				strict = strict && !pair.m_pair.pass_text( line, true );

			return strict && pair.m_host.m_operations.empty( ) && pair.m_guest.m_toasts.empty( );
		}

		constexpr test_t tests[]{
		    { "coop savestates follow", test_coop_savestates_follow },
		    { "coop savestates guest", test_coop_savestates_guest },
		    { "coop savestates waiting", test_coop_savestates_waiting },
		    { "coop savestates partners", test_coop_savestates_partners },
		    { "coop savestates lines", test_coop_savestates_lines },
		};
	}

	test_table_t coop_savestates_tests( ) noexcept {
		return make_table( tests );
	}
}
