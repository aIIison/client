#include "practice.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "coop/coop_link.h"
#include "coop/host_swap.h"
#include "coop/remote_view.h"
#include "fps/multicore.h"
#include "practice_rows.h"
#include "recorded_partner/recorded_partner.h"
#include "run/instant_restart.h"
#include "run/route_line.h"
#include "run/timer.h"
#include "text.h"
#include "triggers/split_triggers.h"

#include <cstdio>
#include <cstring>

// instant savestates: this game's own, and in online coop the host's, which its guest may ask for and follows.
namespace p2sr::practice {
	namespace {
		constexpr const char* one_waits{ "[p2sr] savestate: one is being saved or loaded already" };

		// why the host didn't do what its guest asked; null when it says so itself.
		const char* answer_reason( coop_savestate_answer_t answer ) noexcept {
			switch( answer ) {
			case coop_savestate_answer_t::refused:
				return "your host refuses guest savestates (Guest savestates in its Session settings)";

			case coop_savestate_answer_t::run_mode:
				return "your host isn't in Practice mode";

			case coop_savestate_answer_t::off:
				return "your host has savestates switched off";

			case coop_savestate_answer_t::busy:
				return "your host's game is loading or busy with another one; try again";

			case coop_savestate_answer_t::empty:
				return "nothing is saved there on this map";

			default:
				return nullptr;
			}
		}
	}

	// -- what a savestate brings back --

	// the attempt, the split triggers and the place on the route line as they are at the copy.
	void Practice::keep_with_savestate( instant_slot_t& kept ) {
		copy_text( kept.m_map, client( ).game_state( ).m_map );

		get< timer::Timer >( ).save_state( kept.m_timer );
		get< triggers::SplitTriggers >( ).matcher( ).save_progress( kept.m_triggers );
		kept.m_route_place = get< route_line::RouteLine >( ).save_place( );
	}

	void Practice::bring_back( const instant_slot_t& kept ) {
		get< timer::Timer >( ).restore_state( kept.m_timer );
		get< triggers::SplitTriggers >( ).matcher( ).restore_progress( kept.m_triggers );
		get< route_line::RouteLine >( ).restore_place( kept.m_route_place );
	}

	// -- a save or load --

	// this game and a partner's on another computer.
	bool Practice::online( ) const {
		return client( ).game_state( ).m_coop_role != coop_role_t::none &&
		       game( ).coop_partner( ) != coop_partner_t::splitscreen;
	}

	bool Practice::saved_here( std::size_t slot ) const {
		return std::strcmp( m_instant_slots[ slot - 1 ].m_map, client( ).game_state( ).m_map ) == 0;
	}

	// savestates are instant ones or none: without them a save or load only says what they need.
	const char* Practice::savestates_problem( ) const {
		const char* const problem = get< Savestates >( ).instant_problem( );

		// the partner's game has to follow.
		if( !problem && online( ) )
			return partner_problem( );

		return problem;
	}

	const char* Practice::partner_problem( ) const {
		const coop::Link& link = get< coop::Link >( );
		if( !link.works( ) )
			return "the coop link couldn't start, so your partner's game couldn't follow";

		return link.savestate_problem( );
	}

	bool Practice::request_savestate( bool load, std::size_t slot ) {
		const savestate_op_t operation = load ? savestate_op_t::load : savestate_op_t::save;

		// ask for it; the game counts the slots from 0.
		if( !game( ).request_savestate( operation, slot - 1, member_callback< &Practice::savestate_done >, this ) )
			return false;

		if( load )
			get< instant_restart::InstantRestart >( ).player_placed( );

		// the multicore fix leaves the render mode alone until it is done.
		get< Multicore >( ).hold( true );
		return true;
	}

	bool Practice::use_savestate( bool load, std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( Savestates::which( ), "savestates", print, context, true ) )
			return false;

		// a guest's are its host's.
		if( guest( ) )
			return ask_host_for( load, slot, print, context );

		char line[ 256 ];
		if( const char* problem = savestates_problem( ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr] %s", problem );
			say( print, context, line );

			return false;
		}

		// one taken on another map went when that map was left.
		if( load && !saved_here( slot ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u isn't saved on this map",
			               static_cast< unsigned >( slot ) );
			say( print, context, line );

			return false;
		}

		// it runs at the start of a later frame.
		if( !request_savestate( load, slot ) ) {
			say( print, context, one_waits );
			return false;
		}

		// where to say how it went.
		m_instant_print         = print;
		m_instant_print_context = context;
		m_instant_for_guest     = false;

		return true;
	}

	void Practice::savestate( int count, const char* const* arguments, print_fn_t print, void* context ) {
		// save or load, and which slot?
		const char* verb = count > 1 ? arguments[ 1 ] : "";
		std::size_t slot = 1;
		if( count > 2 && !parse_slot( arguments[ 2 ], slot ) ) {
			say( print, context, "[p2sr] savestate: the slot is a number from 1 to 9" );
			return;
		}

		// do it.
		if( equal_without_case( verb, "save" ) )
			use_savestate( false, slot, print, context );
		else if( equal_without_case( verb, "load" ) )
			use_savestate( true, slot, print, context );
		else
			say( print, context, "[p2sr] usage: p2sr_savestate save|load [1-9]" );
	}

	void Practice::savestate_done( const savestate_done_t& done ) {
		const bool        load   = done.m_op == savestate_op_t::load;
		const bool        loaded = load && done.m_worked;
		const std::size_t slot   = done.m_slot + 1;

		get< Savestates >( ).savestate_ran( loaded );

		if( loaded )
			get< coop::HostSwap >( ).savestate_loaded( );

		// the load let go of every held button, the partner view's too.
		get< coop::RemoteView >( ).savestate_done( load, done.m_worked );
		get< recorded_partner::RecordedPartner >( ).savestate_done( load, slot, done.m_worked );

		// tell the player how it went.
		const unsigned    number = static_cast< unsigned >( slot );
		const char* const whom   = m_instant_for_guest ? " for your coop guest" : "";
		instant_slot_t&   kept   = m_instant_slots[ done.m_slot ];
		char              line[ 256 ];

		if( !done.m_worked ) {
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u couldn't %s%s: %s", number,
			               load ? "load" : "be saved", whom, done.m_error );
		}
		else if( load ) {
			bring_back( kept );
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u loaded%s in %.0f ms", number, whom, done.m_ms );
		}
		else {
			keep_with_savestate( kept );
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u saved%s (%u MB) in %.0f ms", number, whom,
			               static_cast< unsigned >( done.m_bytes >> 20 ), done.m_ms );
		}

		say( m_instant_print, m_instant_print_context, line );

		if( online( ) )
			tell_guest( done );

		m_instant_for_guest = false;
	}

	// -- online coop, the host --

	coop_savestate_reply_t Practice::guest_savestate( bool load, std::size_t slot ) {
		const game_state_t& state = client( ).game_state( );

		// are savestates on here?
		if( !works( ) || !row_on( Savestates::which( ) ) )
			return { coop_savestate_answer_t::off, "" };

		// does this host let its guest use them now?
		if( client( ).mode( ) != run_mode_t::practice )
			return { coop_savestate_answer_t::run_mode, "" };

		if( !config( ).toggle( m_guest_savestates_setting ) )
			return { coop_savestate_answer_t::refused, "" };

		// is there a map to save?
		if( !state.m_map[ 0 ] || state.m_loading )
			return { coop_savestate_answer_t::busy, "" };

		if( const char* problem = savestates_problem( ) )
			return { coop_savestate_answer_t::failed, problem };

		if( slot < 1 || slot > bookmark_slots || ( load && !saved_here( slot ) ) )
			return { coop_savestate_answer_t::empty, "" };

		// it runs at the start of a later frame, and this player reads whose it was.
		if( !request_savestate( load, slot ) )
			return { coop_savestate_answer_t::busy, "" };

		m_instant_print         = action_print;
		m_instant_print_context = this;
		m_instant_for_guest     = true;

		return { coop_savestate_answer_t::taken, "" };
	}

	// the guest hears of each savestate that ran, and of a failed one only when it asked for it.
	void Practice::tell_guest( const savestate_done_t& done ) {
		if( !done.m_worked && !m_instant_for_guest )
			return;

		coop::Link&       link = get< coop::Link >( );
		const bool        load = done.m_op == savestate_op_t::load;
		const std::size_t slot = done.m_slot + 1;
		const bool        told = done.m_worked ? link.savestate_done( load, slot ) : link.savestate_failed( slot, done.m_error );

		if( !told )
			say( m_instant_print, m_instant_print_context,
			     "[p2sr] your coop guest couldn't be told: its timer is wrong until the next attempt" );
	}

	// -- online coop, the guest --

	bool Practice::ask_host_for( bool load, std::size_t slot, print_fn_t print, void* context ) {
		// can the host do it now?
		if( const char* problem = partner_problem( ) ) {
			char line[ 256 ];
			std::snprintf( line, sizeof( line ), "[p2sr] savestates are unavailable on a coop guest: %s", problem );
			say( print, context, line );

			// nor does an answer to an earlier one come any more.
			m_asked = { };
			return false;
		}

		// one at a time, as in this player's own game.
		if( m_asked.m_slot ) {
			say( print, context, one_waits );
			return false;
		}

		if( !get< coop::Link >( ).request_savestate( { load, slot } ) ) {
			say( print, context, "[p2sr] savestate: the request couldn't be sent to your host" );
			return false;
		}

		// the answer or the news says how it went.
		m_asked = { slot, load };
		return true;
	}

	void Practice::savestate_answered( coop_savestate_answer_t answer, const char* why ) {
		// one the host took is followed by its news.
		if( !m_asked.m_slot || answer == coop_savestate_answer_t::taken )
			return;

		asked_failed( answer_reason( answer ), why );
	}

	void Practice::asked_failed( const char* reason, const char* host_says ) {
		const bool  quoted = !reason && host_says && host_says[ 0 ];
		const char* why    = quoted ? host_says : reason;
		char        line[ 256 ];

		std::snprintf( line, sizeof( line ), "[p2sr] savestate %u %s: %s%s", static_cast< unsigned >( m_asked.m_slot ),
		               m_asked.m_load ? "didn't load" : "wasn't saved", quoted ? "your host's game says " : "",
		               why ? why : "your host's game couldn't do it" );

		m_asked = { };
		action_say( line );
	}

	void Practice::host_savestate( coop_savestate_news_t news, std::size_t slot, const char* why ) {
		if( !works( ) || slot < 1 || slot > bookmark_slots )
			return;

		// a failed one changed nothing.
		if( news == coop_savestate_news_t::failed ) {
			if( m_asked.m_slot == slot )
				asked_failed( nullptr, why );

			return;
		}

		// this player's timer and splits follow.
		const bool      load = news == coop_savestate_news_t::loaded;
		instant_slot_t& kept = m_instant_slots[ slot - 1 ];
		if( !load )
			keep_with_savestate( kept );
		else if( saved_here( slot ) )
			bring_back( kept );

		// whose was it?
		const bool asked = m_asked.m_slot == slot && m_asked.m_load == load;
		if( asked )
			m_asked = { };

		char line[ 96 ];
		if( asked )
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u %s", static_cast< unsigned >( slot ),
			               load ? "loaded" : "saved" );
		else
			std::snprintf( line, sizeof( line ), "[p2sr] your host %s savestate %u", load ? "loaded" : "saved",
			               static_cast< unsigned >( slot ) );

		action_say( line );
	}
}
