#include "practice.h"

#include "run/route_line.h"
#include "run/timer.h"
#include "text.h"
#include "triggers/triggers.h"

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
				return "your host refuses guest savestates (its Guest savestates setting, under Practice)";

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

	// ---- what a savestate brings back ---------------------------------------------------

	// the attempt, the split triggers and the place on the route line as they are at the copy.
	void Practice::keep_with_savestate( instant_slot_t& kept ) {
		copy_text( kept.m_map, m_sources.m_state->m_map );

		kept.m_timer = timer::timer_snapshot_t{ };
		if( m_sources.m_timer )
			m_sources.m_timer->save_state( kept.m_timer );

		kept.m_triggers = triggers::Matcher::progress_t{ };
		if( m_sources.m_triggers )
			m_sources.m_triggers->save_progress( kept.m_triggers );

		kept.m_route_place = route_line::place_t{ };
		if( m_sources.m_route_line )
			kept.m_route_place = m_sources.m_route_line->save_place( );
	}

	void Practice::bring_back( const instant_slot_t& kept ) {
		if( m_sources.m_timer )
			m_sources.m_timer->restore_state( kept.m_timer );

		if( m_sources.m_triggers )
			m_sources.m_triggers->restore_progress( kept.m_triggers );

		if( m_sources.m_route_line )
			m_sources.m_route_line->restore_place( kept.m_route_place );
	}

	// ---- a save or load -----------------------------------------------------------------

	// this game and a partner's on another computer.
	bool Practice::online( ) const {
		if( m_sources.m_state->m_coop_role == coop_role_t::none )
			return false;

		return !m_sources.m_splitscreen || !m_sources.m_splitscreen( m_sources.m_context );
	}

	bool Practice::saved_here( std::size_t slot ) const {
		return std::strcmp( m_instant_slots[ slot - 1 ].m_map, m_sources.m_state->m_map ) == 0;
	}

	// savestates are instant ones or none: without them a save or load only says what they need.
	const char* Practice::savestates_problem( ) const {
		if( !m_sources.m_instant )
			return "savestates aren't in this game";

		const char* const start = m_sources.m_instant_problem ? m_sources.m_instant_problem( m_sources.m_context )
		                                                      : nullptr;
		if( start || !online( ) )
			return start;

		// the partner's game has to follow.
		if( !m_sources.m_partner_problem || !m_sources.m_tell_guest )
			return "the coop link isn't running, so your partner's game couldn't follow";

		return m_sources.m_partner_problem( m_sources.m_context );
	}

	bool Practice::use_savestate( bool load, std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( feature_t::savestates, "savestates", print, context, true ) )
			return false;

		// a guest's are its host's.
		if( m_sources.m_state->m_coop_role == coop_role_t::guest )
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
		if( !m_sources.m_instant( m_sources.m_context, load, slot ) ) {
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

	void Practice::instant_done( void* context, const instant_done_t& done ) {
		if( done.m_slot >= 1 && done.m_slot <= bookmark_slots )
			static_cast< Practice* >( context )->savestate_finished( done );
	}

	void Practice::savestate_finished( const instant_done_t& done ) {
		const unsigned    slot = static_cast< unsigned >( done.m_slot );
		const char* const whom = m_instant_for_guest ? " for your coop guest" : "";
		instant_slot_t&   kept = m_instant_slots[ done.m_slot - 1 ];
		char              line[ 256 ];

		if( !done.m_ok ) {
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u couldn't %s%s: %s", slot,
			               done.m_load ? "load" : "be saved", whom, done.m_error );
		}
		else if( done.m_load ) {
			bring_back( kept );
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u loaded%s in %.0f ms", slot, whom, done.m_ms );
		}
		else {
			keep_with_savestate( kept );
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u saved%s (%u MB)", slot, whom,
			               static_cast< unsigned >( done.m_bytes >> 20 ) );
		}

		say( m_instant_print, m_instant_print_context, line );

		if( online( ) )
			tell_guest( done );

		m_instant_for_guest = false;
	}

	// ---- online coop, the host ----------------------------------------------------------

	coop_savestate_reply_t Practice::guest_savestate( bool load, std::size_t slot ) {
		const game_state_t& state = *m_sources.m_state;

		// are savestates on here?
		if( !m_installed || !m_sources.m_row( m_sources.m_context, feature_t::savestates ) )
			return { coop_savestate_answer_t::off, "" };

		// does this host let its guest use them now?
		if( m_sources.m_mode( m_sources.m_context ) != run_mode_t::practice )
			return { coop_savestate_answer_t::run_mode, "" };
		if( !m_sources.m_config->toggle( m_guest_savestates_setting ) )
			return { coop_savestate_answer_t::refused, "" };

		// is there a map to save?
		if( !state.m_map[ 0 ] || state.m_loading )
			return { coop_savestate_answer_t::busy, "" };

		if( const char* problem = savestates_problem( ) )
			return { coop_savestate_answer_t::failed, problem };

		if( slot < 1 || slot > bookmark_slots || ( load && !saved_here( slot ) ) )
			return { coop_savestate_answer_t::empty, "" };

		// it runs at the start of a later frame, and this player reads whose it was.
		if( !m_sources.m_instant( m_sources.m_context, load, slot ) )
			return { coop_savestate_answer_t::busy, "" };

		m_instant_print         = action_print;
		m_instant_print_context = this;
		m_instant_for_guest     = true;

		return { coop_savestate_answer_t::taken, "" };
	}

	// the guest hears of each savestate that ran, and of a failed one only when it asked for it.
	void Practice::tell_guest( const instant_done_t& done ) {
		if( !m_sources.m_tell_guest || ( !done.m_ok && !m_instant_for_guest ) )
			return;

		coop_savestate_news_t news = coop_savestate_news_t::failed;
		if( done.m_ok )
			news = done.m_load ? coop_savestate_news_t::loaded : coop_savestate_news_t::saved;

		if( !m_sources.m_tell_guest( m_sources.m_context, news, done.m_slot, done.m_error ) )
			say( m_instant_print, m_instant_print_context,
			     "[p2sr] your coop guest couldn't be told: its timer is wrong until the next attempt" );
	}

	// ---- online coop, the guest ---------------------------------------------------------

	bool Practice::ask_host_for( bool load, std::size_t slot, print_fn_t print, void* context ) {
		// can the host do it now?
		const char* problem = "the coop link isn't running, and only the host's game can save and load";
		if( m_sources.m_ask_savestate && m_sources.m_partner_problem )
			problem = m_sources.m_partner_problem( m_sources.m_context );

		if( problem ) {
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

		if( !m_sources.m_ask_savestate( m_sources.m_context, load, slot ) ) {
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
		if( !m_installed || slot < 1 || slot > bookmark_slots )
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
