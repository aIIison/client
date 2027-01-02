#include "coop/coop_link.h"
#include "cm_test_support.h"
#include "coop_test_support.h"
#include "test_support.h"
#include "tests.h"

#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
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
			pair.m_host.m_link.switch_to( false );
			pair.m_guest.m_link.switch_to( false );

			spawn_heard_t heard;

			// nobody listens yet: the line is refused.
			const bool sent = pair.m_host.m_link.send_spawn( "schedule 501 2000" ) && pair.m_host.m_sent.size( ) == 1 &&
			                  pair.m_host.m_sent[ 0 ] == "spawn schedule 501 2000";
			const bool unheard = !pair.deliver( 0 );
			pair.m_guest.m_link.set_spawn_listener( hear_spawn, &heard );
			const bool heard_holds = pair.deliver( 0 ) && heard.m_words.size( ) == 3 && heard.m_words[ 0 ] == "schedule" &&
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
			return sent && unheard && heard_holds && refused && posted && stock;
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
			pair.m_host.m_link.switch_to( false );
			pair.m_guest.m_link.switch_to( false );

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
			const bool silent       = !stock.m_guest.m_link.request_restart( ) && stock.m_guest.m_restart == "0";

			return silent;
		}

		bool restart_taken_once( pair_t& pair, restart_heard_t& heard ) {
			player_t& host  = pair.m_host;
			player_t& guest = pair.m_guest;

			// a request left from an older connection: noted in the frame that finds the guest, never acted on.
			guest.m_restart = "3.9";
			host.frame( host.m_state.m_tick + 1 );
			const bool stale = heard.m_runs == 0 && host.m_sent.empty( );

			// a request, as early as a guest can send one: the host acts on it once and answers.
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

		// a savestate takes the host's copy of the guest's setting back: the old request there restarts nothing,
		// and the guest's next one does.
		bool restart_after_savestate( pair_t& pair, restart_heard_t& heard ) {
			pair.m_guest.m_restart = "7.1";
			pair.m_host.m_link.savestate_done( true, 1 );
			poll_restart( pair.m_host );
			const bool quiet = heard.m_runs == 2;

			pair.m_guest.m_link.request_restart( );
			poll_restart( pair.m_host );

			return quiet && heard.m_runs == 3;
		}

		// a guest's restart before the host found it again after a level change is taken, once. whoever comes after a guest
		// left, or after the host's own way through the menu, brings an old request.
		bool test_coop_link_late_restart( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;

			restart_heard_t heard;
			player_t&       host  = pair.m_host;
			player_t&       guest = pair.m_guest;
			host.m_link.set_restart_listener( take_restart, &heard );
			poll_restart( host );
			poll_restart( host );

			// pressed in the gap.
			host.change_map( "mp_coop_race_2", 5 );
			guest.m_link.request_restart( );
			poll_restart( host );
			const bool waits = heard.m_runs == 0;

			host.find_guest( 30 );
			for( int poll = 0; poll < 4; ++poll )
				poll_restart( host );

			const bool taken = heard.m_runs == 1;

			// the guest leaves, and one with another request comes.
			host.m_partner = coop_partner_t::unknown;
			poll_restart( host );
			guest.m_restart = "9.1";
			host.find_guest( 90 );
			for( int poll = 0; poll < 4; ++poll )
				poll_restart( host );

			const bool left = heard.m_runs == 1;

			// the host goes through the menu.
			host.level_end( );
			host.m_role    = coop_role_t::none;
			host.m_partner = coop_partner_t::unknown;
			copy_text( host.m_state.m_map, "" );
			poll_restart( host );
			guest.m_restart = "9.2";
			host.m_role     = coop_role_t::host;
			host.load( "mp_coop_race_2" );
			host.find_guest( 20 );
			for( int poll = 0; poll < 4; ++poll )
				poll_restart( host );

			const bool through_menu = heard.m_runs == 1;

			// somebody else comes while the level loads.
			host.change_map( "mp_coop_race_2", 5 );
			host.m_partner_id = 8;
			guest.m_restart   = "9.3";
			host.find_guest( 20 );
			for( int poll = 0; poll < 4; ++poll )
				poll_restart( host );

			return waits && taken && left && through_menu && heard.m_runs == 1;
		}

		// both press Restart at once: the level the guest asked in is over before the host reads it, so the new one stays. the
		// guest's next request is taken.
		bool test_coop_link_restart_at_once( ) {
			pair_t pair;
			if( !pair.install( ) )
				return false;

			restart_heard_t heard;
			player_t&       host  = pair.m_host;
			player_t&       guest = pair.m_guest;
			host.m_link.set_restart_listener( take_restart, &heard );
			poll_restart( host );
			poll_restart( host );

			guest.m_link.request_restart( );
			guest.level_end( );
			host.change_map( "mp_coop_start", 5 );
			host.find_guest( 30 );
			for( int poll = 0; poll < 4; ++poll )
				poll_restart( host );

			const bool withdrawn = heard.m_runs == 0;

			// the next one is a request like any other.
			guest.load( "mp_coop_start" );
			guest.m_link.request_restart( );
			poll_restart( host );

			return withdrawn && heard.m_runs == 1;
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

			const bool passed = restart_taken_once( pair, heard ) && restart_refused( pair, heard ) &&
			                    restart_after_savestate( pair, heard );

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
				for( std::uint32_t load = 0; load < coop::max_asks_per_second; ++load ) {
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

		// ---- a workshop map's end ----------------------------------------------

		// what either side's client is told, and whether the guest has the map.
		struct workshop_heard_t {
			std::vector< coop::workshop_end_t > m_ends;
			std::size_t                         m_answers{ };
			std::uint64_t                       m_asked{ };
			bool                                m_here{ };
		};

		struct workshop_side_t {
			coop::Link*           m_link{ };
			workshop_heard_t      m_heard;
			coop::WorkshopPartner m_partner;

			static workshop_side_t& side( void* context ) {
				return *static_cast< workshop_side_t* >( context );
			}

			static bool tell_guest( void* context, const char* message ) {
				return side( context ).m_link->send_workshop( message );
			}

			static bool tell_host( void* context, const char* message ) {
				return side( context ).m_link->ask_workshop( message );
			}

			static bool ended( void* context, const coop::workshop_end_t& end ) {
				side( context ).m_heard.m_ends.push_back( end );
				return true;
			}

			static bool number_here( void* context, std::uint64_t number ) {
				side( context ).m_heard.m_asked = number;
				return side( context ).m_heard.m_here;
			}

			static void answered( void* context ) {
				++side( context ).m_heard.m_answers;
			}

			bool connect( coop::Link& link ) {
				m_link = &link;
				link.set_workshop_listener( &m_partner );

				return m_partner.install( { tell_guest, tell_host, ended, number_here, answered, this } );
			}
		};

		// the end reaches the guest whole, and a broken line doesn't.
		bool test_coop_link_workshop_end( ) {
			pair_t          pair;
			workshop_side_t host;
			workshop_side_t guest;
			if( !pair.install( ) || !host.connect( pair.m_host.m_link ) || !guest.connect( pair.m_guest.m_link ) )
				return false;

			const bool sent = host.m_partner.tell_end( { 4321, 5, true, false } ) && pair.m_host.m_sent.size( ) == 1 &&
			                  pair.m_host.m_sent[ 0 ] == "workshop end 4321 5 1 0";
			const bool taken = pair.deliver( 0 ) && guest.m_heard.m_ends.empty( );
			pair.m_guest.frame( 10 );
			if( !sent || !taken || guest.m_heard.m_ends.size( ) != 1 )
				return false;

			const coop::workshop_end_t& end = guest.m_heard.m_ends[ 0 ];

			const bool whole = end.m_ticks == 4321 && end.m_not_legal == 5 && end.m_shown && !end.m_can_go_on;

			const char* const lines[]{ "workshop end -1 0 1 1", "workshop end 1 0 2 1", "workshop end 1 0 1", "workshop end 1x 0 1 1",
			                           "workshop", "workshop go 1" };
			bool              refused = true;
			for( const char* line : lines )
				refused = refused && !pair.deliver_text( line );

			// a stock partner is sent nothing.
			pair.m_host.m_partner = coop_partner_t::stock;
			const bool stock      = !host.m_partner.tell_end( { 1, 0, true, true } ) && pair.m_host.m_sent.size( ) == 1;

			return all_checks( "coop link workshop end", { whole, refused, guest.m_heard.m_ends.size( ) == 1, stock } );
		}

		// the host asks once for each map, and only the answer to its last question counts.
		bool test_coop_link_workshop_next( ) {
			constexpr std::uint64_t map{ 13794619903973794303ull };

			pair_t          pair;
			workshop_side_t host;
			workshop_side_t guest;
			if( !pair.install( ) || !host.connect( pair.m_host.m_link ) || !guest.connect( pair.m_guest.m_link ) )
				return false;

			using has_t = coop::partner_map_t;

			const bool asks = host.m_partner.partner_has( map ) == has_t::unknown &&
			                  host.m_partner.partner_has( map ) == has_t::unknown && pair.m_host.m_sent.size( ) == 1;
			const bool heard = pair.deliver( 0 ) && pair.m_guest.m_asks.empty( );
			pair.m_guest.frame( 10 );
			const bool missing = heard && guest.m_heard.m_asked == map && pair.ask( 0 ) &&
			                     host.m_heard.m_answers == 1 && host.m_partner.partner_has( map ) == has_t::missing;

			// the guest got it, and the host asks anew at the next end.
			guest.m_heard.m_here = true;
			host.m_partner.forget( );
			const bool late  = !pair.ask( 0 );
			const bool again = host.m_partner.partner_has( map ) == has_t::unknown && pair.deliver( 1 );
			pair.m_guest.frame( 11 );
			const bool here = again && pair.ask( 1 ) &&
			                  host.m_partner.partner_has( map ) == has_t::here;

			// the answer for the map before it.
			const bool other = host.m_partner.partner_has( 42 ) == has_t::unknown && !pair.ask( 1 );

			host.m_partner.forget( );
			pair.m_host.m_partner = coop_partner_t::stock;
			const bool stock      = host.m_partner.partner_has( map ) == has_t::no_client;

			return all_checks( "coop link workshop next", { asks, missing, late, here, other, stock } );
		}

		constexpr test_t tests[]{
		    { "coop link spawn", test_coop_link_spawn },
		    { "coop link mode", test_coop_link_mode },
		    { "coop link workshop end", test_coop_link_workshop_end },
		    { "coop link workshop next", test_coop_link_workshop_next },
		    { "coop link restart", test_coop_link_restart },
		    { "coop link late restart", test_coop_link_late_restart },
		    { "coop link restart at once", test_coop_link_restart_at_once },
		    { "coop link teleport", test_coop_link_teleport },
		};
	}

	const add_tests_t add{ tests };
}
