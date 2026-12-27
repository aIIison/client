#include "replay.h"

#include "console.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>

// the run's outcomes in our game: each is heard when it happens there on its own, and done for the player
// when it doesn't (docs/recorded_partner.md, "The run's outcomes").
namespace p2sr::recorded_partner {
	namespace {
		// its name in the log: the entity's, else what it is.
		const char* label( const partner_outcome_t& outcome ) noexcept {
			if( outcome.m_name[ 0 ] )
				return outcome.m_name;

			return outcome_in_hand( outcome.m_kind ) ? "an object" : "an unnamed button";
		}

		const char* portal_name( const partner_outcome_t& outcome ) noexcept {
			return outcome.m_name[ 0 ] ? outcome.m_name : "a portal";
		}

		// this portal of the pair (0, 1), in the outcome's turn.
		bool in_turn( const partner_outcome_t& outcome, std::int32_t portal, std::int32_t tick ) noexcept {
			if( outcome.m_kind != outcome_kind_t::portal || outcome.m_portal != portal + 1 )
				return false;

			return tick >= outcome.m_tick - outcome_early && tick <= outcome.m_tick + outcome_late;
		}

		// what the run's entity did, going down or coming up.
		bool outcome_matches( const partner_outcome_t& outcome, std::int32_t entity, bool down ) noexcept {
			return outcome.m_entity == entity && outcome_down( outcome.m_kind ) == down;
		}

		// a press group's logic of this name is the link's.
		bool hears( const link_t& link, const char* target ) noexcept {
			if( link.m_kind != link_kind_t::press || link.m_reach >= 0.0f )
				return false;

			if( link.m_gates[ 0 ].m_name[ 0 ] || !link.m_target[ 0 ] )
				return false;

			return equal_without_case( target, link.m_target );
		}

		// was it done in our game before this server tick?
		bool done_before( const partner_outcome_t& outcome, std::int32_t server_tick ) noexcept {
			const bool landed    = outcome.m_landed >= 0 && outcome.m_landed < server_tick;
			const bool delivered = outcome.m_delivered >= 0 && outcome.m_delivered < server_tick;

			return landed || delivered;
		}
	}

	// -- one outcome --

	const char* outcome_kind_name( outcome_kind_t kind ) noexcept {
		switch( kind ) {
		case outcome_kind_t::press:
			return "press";
		case outcome_kind_t::release:
			return "release";
		case outcome_kind_t::use:
			return "use";
		case outcome_kind_t::pickup:
			return "pickup";
		case outcome_kind_t::drop:
			return "drop";
		case outcome_kind_t::portal:
			return "portal";
		}

		return "?";
	}

	bool outcome_down( outcome_kind_t kind ) noexcept {
		return kind != outcome_kind_t::release && kind != outcome_kind_t::drop;
	}

	bool outcome_in_hand( outcome_kind_t kind ) noexcept {
		return kind == outcome_kind_t::pickup || kind == outcome_kind_t::drop;
	}

	bool settled( const partner_outcome_t& outcome ) noexcept {
		return outcome.m_landed >= 0 || outcome.m_delivered >= 0 || outcome.m_missed;
	}

	void still_to_come( partner_outcome_t& outcome ) noexcept {
		outcome.m_landed    = -1;
		outcome.m_delivered = -1;
		outcome.m_armed     = -1;
		outcome.m_shot      = -1;
		outcome.m_echoed    = false;
		outcome.m_missed    = false;
		outcome.m_so        = false;
		outcome.m_misplaced = false;
	}

	void to_run_place( partner_outcome_t& outcome ) noexcept {
		outcome.m_position = offset_by( outcome.m_position, outcome.m_beside, -1.0f );
		outcome.m_beside   = { };
	}

	bool portal_lands( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position,
	                   std::int32_t tick ) noexcept {
		return in_turn( outcome, portal, tick ) && apart( position, outcome.m_position ) <= portal_reach;
	}

	bool misplaced( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position,
	                std::int32_t tick ) noexcept {
		return in_turn( outcome, portal, tick ) && apart( position, outcome.m_position ) > portal_reach;
	}

	bool takes_room( const std::vector< demos::gate_t >& gates, std::int32_t runner, const partner_outcome_t& outcome,
	                 const vector_t& position, const std::vector< vector_t >& live ) noexcept {
		demos::gate_t place{ };
		place.m_position = outcome.m_position;
		place.m_angles   = outcome.m_angles;

		if( !place_free( place, live ) )
			return false;

		for( const demos::gate_t& gate : gates ) {
			if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != runner )
				continue;

			// was it up beside the run's as that was shot?
			const bool stood = gate.m_open < outcome.m_tick && ( gate.m_close < 0 || gate.m_close > outcome.m_tick );

			if( !stood || !serves( gate, position ) || serves( gate, outcome.m_position ) )
				continue;

			// is it still to come in our game?
			if( std::none_of( live.begin( ), live.end( ), [ & ]( const vector_t& one ) { return serves( gate, one ); } ) )
				return true;
		}

		return false;
	}

	std::int32_t due_tick( const partner_outcome_t& outcome ) noexcept {
		if( outcome.m_misplaced )
			return outcome.m_tick;

		// a floor button the tick after the run's: our own foot was never later in the records, and more would mix
		// up a button let go of and pressed again (Fling Crushers' orange, off it from 683 to 687).
		if( outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::release )
			return outcome.m_tick + 1;

		std::int32_t due = outcome.m_tick + outcome_late;

		// a portal is there the tick after its shot: once ours is made and it isn't, it missed, and waiting
		// longer only makes the portal late (14 of the records' guests' came 0.1 s after the run's).
		if( outcome.m_shot >= 0 )
			due = std::min( due, std::max( outcome.m_tick, outcome.m_shot + 1 ) );

		if( outcome.m_needed < 0 )
			return due;

		// and one its own path goes through no later than that step needs, once its shot had its tick.
		return std::min( due, std::max( outcome.m_needed - step_lead, outcome.m_tick + 1 ) );
	}

	// -- the player's own portals --

	std::int32_t linked_portal( entity_fn_t entity, void* context, std::int32_t slot, std::int32_t portal ) {
		const bool known_player = slot == 0 || slot == 1;
		const bool known_portal = portal == 1 || portal == 2;

		if( !entity || !known_player || !known_portal )
			return -1;

		// what does the player hold? the players are the entities after the world.
		server_entity_t found{ };

		if( !entity( context, slot + 1, found ) || found.m_weapon < 0 )
			return -1;

		if( !entity( context, found.m_weapon, found ) || !found.m_class )
			return -1;

		// its portal gun says which pair is theirs.
		if( std::strcmp( found.m_class, "weapon_portalgun" ) != 0 || found.m_linkage < 0 )
			return -1;

		const std::int32_t linkage = found.m_linkage;

		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( !entity( context, index, found ) || !found.m_class )
				continue;

			if( std::strcmp( found.m_class, "prop_portal" ) != 0 || found.m_linkage != linkage )
				continue;

			if( found.m_second == ( portal == 2 ) )
				return index;
		}

		return -1;
	}

	portal_fallback_t portal_fallback( const partner_outcome_t& outcome, const own_portal_t& ours,
	                                   std::int32_t linked ) noexcept {
		if( outcome.m_landed >= 0 )
			return portal_fallback_t::landed;

		if( linked >= 0 )
			return portal_fallback_t::linked;

		return ours.m_known ? portal_fallback_t::place : portal_fallback_t::no_portal;
	}

	// -- each tick --

	// the run's outcomes up to its tick; one passed over by a jump ahead is missed, not done.
	void Replay::outcomes( std::int32_t tick, std::int32_t server_tick ) {
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;

		if( list.empty( ) )
			return;

		if( tick < m_played.m_outcome_tick )
			rewind_outcomes( tick, server_tick );

		close_portals( tick, server_tick );
		m_played.m_outcome_tick = tick;

		// go on from the first one still open.
		while( m_played.m_next_outcome < list.size( ) && settled( list[ m_played.m_next_outcome ] ) )
			++m_played.m_next_outcome;

		for( std::size_t index = m_played.m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_arm <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( settled( outcome ) )
				continue;

			arm( outcome );

			// is it time to do it for the player?
			const std::int32_t due = due_tick( outcome );

			if( tick < due )
				continue;

			if( tick - due > outcome_late )
				pass_over( outcome, tick );
			else if( !leaves( outcome, server_tick ) )
				deliver( outcome, server_tick );
		}
	}

	// back in time (a savestate, a restart) those still ahead come again. the entities may have lost the relay's
	// outputs: they are set up again, and a doubled one is heard once.
	void Replay::rewind_outcomes( std::int32_t tick, std::int32_t server_tick ) {
		const std::vector< partner_outcome_t >& list = m_demo.m_outcomes;

		m_relayed.clear( );
		m_played.m_next_outcome = 0;

		while( m_played.m_next_outcome < list.size( ) && list[ m_played.m_next_outcome ].m_tick + outcome_late < tick )
			++m_played.m_next_outcome;

		reset_outcomes( m_played.m_next_outcome, tick, server_tick );
	}

	void Replay::reset_outcomes( std::size_t from, std::int32_t tick, std::int32_t server_tick ) {
		std::vector< partner_outcome_t >& outcomes = m_demo.m_outcomes;

		for( std::size_t index = from; index < outcomes.size( ); ++index ) {
			partner_outcome_t& outcome = outcomes[ index ];

			// the game that came back has it already: a second press would undo it.
			if( done_before( outcome, server_tick ) )
				continue;

			still_to_come( outcome );

			// a shot from before that tick went where it went.
			if( outcome.m_tick >= tick )
				to_run_place( outcome );
		}

		// what it held is looked for anew, and flies again. a carry that is done stays done.
		for( partner_held_t& held : m_demo.m_held )
			look_anew( held );
	}

	// its death took its portals down in the run. ours doesn't die, and one still up is in the way of the runner's
	// next (Propulsion Crushers). where it plays a second time they stay up.
	void Replay::close_portals( std::int32_t tick, std::int32_t server_tick ) {
		const bool died = std::any_of( m_demo.m_deaths.begin( ), m_demo.m_deaths.end( ), [ & ]( std::int32_t death ) {
			return death > m_played.m_outcome_tick && death <= tick && death > m_recovery.m_said_until;
		} );

		if( !died )
			return;

		for( const std::int32_t portal : { 1, 2 } ) {
			const std::int32_t index = live_portal( m_slot, portal, server_tick );

			if( index < 0 || !m_sources.m_run )
				continue;

			// is it up?
			server_entity_t ours{ };

			if( !m_sources.m_entity( m_sources.m_context, index, ours ) || !ours.m_placed )
				continue;

			m_sources.m_run( m_sources.m_context, close_portal_command( index ).c_str( ) );
			console_detail( "[p2sr] %s: its portal %d goes with its death at run tick %d\n", m_name, portal, tick );
		}
	}

	// once its turn is near, our entity is set up to say when it does what
	// the run's did (relay_command), once a level for each entity.
	void Replay::arm( partner_outcome_t& outcome ) {
		constexpr std::int32_t look_again{ 8 };

		if( outcome.m_kind == outcome_kind_t::portal || !m_sources.m_run )
			return;

		if( std::find( m_relayed.begin( ), m_relayed.end( ), outcome.m_entity ) != m_relayed.end( ) )
			return;

		// an object not found yet is looked for again every few ticks.
		if( outcome.m_armed >= 0 && m_played.m_outcome_tick - outcome.m_armed < look_again )
			return;

		outcome.m_armed = m_played.m_outcome_tick;

		// which of our entities is it?
		const bool      object = outcome_in_hand( outcome.m_kind );
		std::int32_t    index{ -1 };
		server_entity_t found{ };

		if( object ? !ours( outcome.m_entity, outcome.m_position, index, found ) : !our_button( outcome, found ) )
			return;

		std::string command;

		if( !relay_command( outcome, m_slot, found.m_class, found.m_position, command ) )
			return;

		m_relayed.push_back( outcome.m_entity );
		m_sources.m_run( m_sources.m_context, command.c_str( ) );
		console_detail( "[p2sr] %s: listens for what %s (the run's entity %d) does in our game\n", m_name,
		                object ? found.m_class : label( outcome ), outcome.m_entity );
	}

	bool Replay::our_button( const partner_outcome_t& outcome, server_entity_t& found ) const {
		// a named one is found by its name (find_script).
		if( outcome.m_name[ 0 ] )
			return true;

		if( !m_sources.m_entity || !m_sources.m_entity( m_sources.m_context, outcome.m_entity, found ) ||
		    !found.m_class )
			return false;

		found.m_position = outcome.m_position;

		return true;
	}

	// -- done for the player --

	// it didn't happen in our game: done for the player as the run's player did it.
	void Replay::deliver( partner_outcome_t& outcome, std::int32_t server_tick ) {
		if( outcome.m_kind == outcome_kind_t::portal ) {
			place_portal( outcome, server_tick );
			return;
		}

		// what of ours is it to be done to?
		std::int32_t    index{ -1 };
		server_entity_t found{ };

		if( !find_delivery( outcome, server_tick, index, found ) )
			return;

		const vector_t at = bring_pickup( outcome, index, found.m_position );
		std::string    command;

		if( !m_sources.m_run || !deliver_command( outcome, m_slot, found.m_class, at, command ) ) {
			miss( outcome, "it can't be done for it" );
			return;
		}

		m_sources.m_run( m_sources.m_context, command.c_str( ) );
		outcome.m_delivered = server_tick;
		++m_counts.m_delivered;

		// a button pressed in for it has to be let out again.
		if( outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::release )
			set_forced( outcome.m_entity, outcome.m_kind == outcome_kind_t::press );

		console_detail(
		    "[p2sr] %s: its %s of %s at run tick %d didn't happen in our game by run tick %d, so it is done for it\n",
		    m_name, outcome_kind_name( outcome.m_kind ), label( outcome ), outcome.m_tick, run_tick( server_tick ) );
	}

	bool Replay::find_delivery( partner_outcome_t& outcome, std::int32_t server_tick, std::int32_t& index,
	                            server_entity_t& found ) {
		if( !outcome_in_hand( outcome.m_kind ) ) {
			if( our_button( outcome, found ) )
				return true;

			miss( outcome, "our game has no such button there" );
			return false;
		}

		const bool pickup = outcome.m_kind == outcome_kind_t::pickup;

		// an object in its hands (or out of them) already is.
		if( ours( outcome.m_entity, outcome.m_position, index, found ) ) {
			const bool held = holds( m_slot, index );

			if( pickup && !held && !may_take( outcome, index, found.m_position ) ) {
				miss( outcome, "the runner has it" );
				return false;
			}

			if( held != pickup )
				return true;

			land( outcome, server_tick, held ? ", in its hands already" : ", out of its hands already" );
			return false;
		}

		// a drop needs no object: the player lets go of what it holds.
		if( !pickup )
			return true;

		miss_pickup( outcome );
		return false;
	}

	namespace {
		// the run's runner still held what the partner picks up.
		bool handed_over( const replay_demo_t& demo, const partner_outcome_t& pickup ) noexcept {
			return std::any_of( demo.m_taken.begin( ), demo.m_taken.end( ), [ & ]( const demos::taken_t& taken ) {
				return taken.m_entity == pickup.m_entity && taken.m_tick < pickup.m_tick &&
				       ( taken.m_dropped < 0 || taken.m_dropped >= pickup.m_tick );
			} );
		}
	}

	// what the runner holds, or put down elsewhere, stays theirs, unless the run took it out of their hands there.
	bool Replay::may_take( const partner_outcome_t& outcome, std::int32_t index, const vector_t& at ) const {
		if( !recovers( ) )
			return true;

		if( holds( 1 - m_slot, index ) )
			return handed_over( m_demo, outcome ) && apart( at, outcome.m_position ) <= match_reach;

		if( !runner_had( index ) || apart( at, outcome.m_position ) <= match_reach )
			return true;

		// or did they bring it for the partner, and put it down nearby?
		return std::any_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
			return held.m_entity == outcome.m_entity && held.m_from == outcome.m_tick && brought( held ) == index;
		} );
	}

	// ours still on its way (a dropper's cube that comes later in our game
	// than in the run) is put where the run took it first.
	vector_t Replay::bring_pickup( const partner_outcome_t& outcome, std::int32_t index, const vector_t& at ) {
		const bool off_place = apart( at, outcome.m_position ) > match_reach;

		if( outcome.m_kind != outcome_kind_t::pickup || !off_place || !m_sources.m_move )
			return at;

		const vector_t still{ };

		if( !m_sources.m_move( m_sources.m_context, index, &outcome.m_position, nullptr, &still ) )
			return at;

		console_detail( "[p2sr] %s: ours for its pickup at run tick %d (%d) was %.0f units from the run's "
		                "object, so it is put there first\n",
		                m_name, outcome.m_tick, index, static_cast< double >( apart( at, outcome.m_position ) ) );

		return outcome.m_position;
	}

	// its own portal of that pair, the one of its portal gun's linkage group
	// or where our game last placed it, goes to the run's place and facing.
	void Replay::place_portal( partner_outcome_t& outcome, std::int32_t server_tick ) {
		own_portal_t& ours = m_own_portals[ outcome.m_portal == 2 ? 1 : 0 ];

		// with its portal buttons exchanged, the run's portal 1 is its 2.
		const std::int32_t      portal   = m_swap_portals ? 3 - outcome.m_portal : outcome.m_portal;
		const std::int32_t      linked   = linked_portal( m_sources.m_entity, m_sources.m_context, m_slot, portal );
		const portal_fallback_t fallback = portal_fallback( outcome, ours, linked );
		const bool              known    = fallback == portal_fallback_t::linked || fallback == portal_fallback_t::place;
		std::string             command;

		// without one to find, or without a way to run the line, it is missed.
		if( !known || !m_sources.m_run || !place_portal_command( outcome, fallback, ours, linked, command ) ) {
			outcome.m_missed = true;
			++m_counts.m_missed;

			console_detail(
			    "[p2sr] %s: its %s at run tick %d (%.0f %.0f %.0f) didn't land in our game, and %s\n", m_name,
			    portal_name( outcome ), outcome.m_tick, static_cast< double >( outcome.m_position.m_x ),
			    static_cast< double >( outcome.m_position.m_y ), static_cast< double >( outcome.m_position.m_z ),
			    known ? "it can't be placed for it" : "it has no portal of that pair in our game to place" );
			return;
		}

		m_sources.m_run( m_sources.m_context, command.c_str( ) );
		outcome.m_delivered = server_tick;
		++m_counts.m_delivered;

		if( console_details( ) )
			report_placed( outcome, ours, linked, server_tick );

		ours = { outcome.m_position, true };
	}

	void Replay::report_placed( const partner_outcome_t& outcome, const own_portal_t& ours, std::int32_t linked,
	                            std::int32_t server_tick ) const {
		char from[ 64 ];

		if( linked >= 0 )
			std::snprintf( from, sizeof( from ), "its prop_portal %d (its portal gun's pair)", linked );
		else
			std::snprintf( from, sizeof( from ), "%.0f units from ours",
			               static_cast< double >( apart( ours.m_position, outcome.m_position ) ) );

		console_detail(
		    "[p2sr] %s: its %s at run tick %d didn't land in our game by run tick %d, so it is placed for it at "
		    "%.1f %.1f %.1f (%.1f %.1f %.1f), %s\n",
		    m_name, portal_name( outcome ), outcome.m_tick, run_tick( server_tick ),
		    static_cast< double >( outcome.m_position.m_x ), static_cast< double >( outcome.m_position.m_y ),
		    static_cast< double >( outcome.m_position.m_z ), static_cast< double >( outcome.m_angles.m_x ),
		    static_cast< double >( outcome.m_angles.m_y ), static_cast< double >( outcome.m_angles.m_z ), from );
	}

	// -- what became of it --

	void Replay::land( partner_outcome_t& outcome, std::int32_t server_tick, const char* how ) {
		outcome.m_landed = server_tick;
		++m_counts.m_landed;

		if( outcome.m_kind == outcome_kind_t::release )
			set_forced( outcome.m_entity, false );

		console_detail( "[p2sr] %s: its %s of %s (run tick %d) happened in our game at run tick %d%s\n", m_name,
		                outcome_kind_name( outcome.m_kind ), label( outcome ), outcome.m_tick, run_tick( server_tick ),
		                how );
	}

	void Replay::miss( partner_outcome_t& outcome, const char* why ) {
		outcome.m_missed = true;
		++m_counts.m_missed;

		console_detail( "[p2sr] %s: its %s of %s at run tick %d (%.0f %.0f %.0f) didn't happen in our game, and %s\n",
		                m_name, outcome_kind_name( outcome.m_kind ), label( outcome ), outcome.m_tick,
		                static_cast< double >( outcome.m_position.m_x ),
		                static_cast< double >( outcome.m_position.m_y ),
		                static_cast< double >( outcome.m_position.m_z ), why );
	}

	// nothing of ours to pick up: the nearest that can be carried tells why.
	void Replay::miss_pickup( partner_outcome_t& outcome ) {
		constexpr float    anywhere{ ( std::numeric_limits< float >::max )( ) };
		const std::int32_t nearest = match_entity( outcome.m_entity, outcome.m_position, m_sources.m_entity,
		                                           m_sources.m_context, anywhere );
		server_entity_t    found{ };
		char               why[ 160 ];

		if( nearest >= 0 && m_sources.m_entity( m_sources.m_context, nearest, found ) )
			std::snprintf(
			    why, sizeof( why ),
			    "nothing of ours is near the run's object (our nearest, %d, is %.0f units off at %.0f %.0f %.0f)",
			    nearest, static_cast< double >( apart( found.m_position, outcome.m_position ) ),
			    static_cast< double >( found.m_position.m_x ), static_cast< double >( found.m_position.m_y ),
			    static_cast< double >( found.m_position.m_z ) );
		else
			copy_text( why, sizeof( why ), "nothing of ours is near the run's object" );

		miss( outcome, why );

		for( const partner_held_t& held : m_demo.m_held ) {
			if( held.m_entity == outcome.m_entity && held.m_from == outcome.m_tick && had_object( held ) )
				lose( held, held.m_from );
		}
	}

	void Replay::pass_over( partner_outcome_t& outcome, std::int32_t tick ) {
		outcome.m_missed = true;
		++m_counts.m_missed;

		console_detail( "[p2sr] %s: its %s of %s at run tick %d is passed over (run tick %d)\n", m_name,
		                outcome_kind_name( outcome.m_kind ), label( outcome ), outcome.m_tick, tick );
	}

	void Replay::report_outcomes( ) {
		if( m_counts.m_reported || m_played.m_outcome_tick < 0 || m_demo.m_outcomes.empty( ) )
			return;

		m_counts.m_reported = true;
		console_detail( "[p2sr] %s: of its run's %zu outcomes, %u happened in our game, %u were done for it and %u "
		                "were missed (to run tick %d)\n",
		                m_name, m_demo.m_outcomes.size( ), m_counts.m_landed, m_counts.m_delivered, m_counts.m_missed,
		                m_played.m_outcome_tick );
	}

	// -- what our game says --

	void Replay::portal( const portal_placed_event_t& event ) {
		m_game.m_bridges_looked = -1;

		if( !ready( ) || m_start_tick < 0 || event.m_player != m_slot )
			return;

		// with its portal buttons exchanged, its portal 1 is the run's 2.
		const std::int32_t tick    = run_tick( event.m_tick );
		const bool         of_pair = event.m_portal == 0 || event.m_portal == 1;
		const std::int32_t portal  = m_swap_portals && of_pair ? 1 - event.m_portal : event.m_portal;

		console_detail( "[p2sr] %s: portal %d at %.1f %.1f %.1f, run tick %d\n", m_name, event.m_portal,
		                static_cast< double >( event.m_position.m_x ), static_cast< double >( event.m_position.m_y ),
		                static_cast< double >( event.m_position.m_z ), tick );

		if( of_pair )
			m_own_portals[ portal ] = { event.m_position, true };

		// on its way back to its run it does nothing of it.
		if( m_way.m_phase != way_phase_t::none )
			return;

		// the run's portal it is: the same one, near its place, near its time.
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;

		for( std::size_t index = m_played.m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( settled( outcome ) || !portal_lands( outcome, portal, event.m_position, tick ) )
				continue;

			if( takes_room( m_demo.m_gates, 3 - portal_owner( m_demo.m_robot ), outcome, event.m_position,
			                other_portals( outcome.m_portal ) ) ) {
				outcome.m_misplaced = true;
				console_detail( "[p2sr] %s: its shot put %s where the runner's stood beside it; it goes to the run's place\n",
				                m_name, portal_name( outcome ) );
				return;
			}

			land( outcome, event.m_tick, "" );
			return;
		}

		// else the one whose shot put it elsewhere.
		for( std::size_t index = m_played.m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( settled( outcome ) || outcome.m_misplaced || !misplaced( outcome, portal, event.m_position, tick ) )
				continue;

			outcome.m_misplaced = true;
			console_detail(
			    "[p2sr] %s: its shot put %s %.0f units from the run's place; it is placed for it at run tick %d\n",
			    m_name, outcome.m_name, static_cast< double >( apart( event.m_position, outcome.m_position ) ),
			    outcome.m_tick );
			return;
		}
	}

	void Replay::heard( const char* target, const char* input, const char* parameter, std::int32_t server_tick ) {
		if( !ready( ) || m_start_tick < 0 )
			return;

		if( m_adapts )
			hear_links( target, input, parameter, server_tick );

		// what is pressed on its way back isn't its run's.
		if( m_way.m_phase != way_phase_t::none )
			return;

		// is it the relay's, about this player?
		std::int32_t slot{ }, entity{ };
		bool         down{ };

		if( !relay_heard( target, input, parameter, slot, entity, down ) || slot != m_slot )
			return;

		// a doubled one counts once.
		const std::int32_t heard_key = entity * 2 + ( down ? 1 : 0 );

		if( server_tick == m_heard_tick && heard_key == m_heard_key )
			return;

		m_heard_tick = server_tick;
		m_heard_key  = heard_key;

		hear_outcome( entity, down, server_tick );
	}

	// the events of press group links, kept until a press's undoing.
	void Replay::hear_links( const char* target, const char* input, const char* parameter, std::int32_t server_tick ) {
		for( std::size_t index = 0; index < m_demo.m_links.size( ) && index < m_states.size( ); ++index ) {
			link_state_t& state = m_states[ index ];

			if( state.m_free || !hears( m_demo.m_links[ index ], target ) )
				continue;

			// the runner's part, or its undoing: the partner's own comes after the link.
			const bool taken_back = std::strstr( input, "Subtract" ) || std::strstr( input, "False" );
			const bool zeroed     = equal_without_case( input, "SetValue" ) && std::strcmp( parameter, "0" ) == 0;

			if( taken_back || zeroed )
				state.m_since = -1;
			else if( state.m_since < 0 )
				state.m_since = server_tick;
		}
	}

	void Replay::hear_outcome( std::int32_t entity, bool down, std::int32_t server_tick ) {
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;

		// what was done for it, heard back: a button's output can come a few
		// ticks after its input.
		for( partner_outcome_t& outcome : list ) {
			if( !outcome_matches( outcome, entity, down ) || outcome.m_delivered < 0 || outcome.m_echoed )
				continue;

			if( server_tick - outcome.m_delivered <= 2 * outcome_late ) {
				outcome.m_echoed = true;
				return;
			}
		}

		// else it happened on its own.
		const std::int32_t tick = run_tick( server_tick );

		for( std::size_t index = m_played.m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( !settled( outcome ) && outcome_matches( outcome, entity, down ) &&
			    tick <= outcome.m_tick + outcome_late ) {
				land( outcome, server_tick, "" );
				return;
			}
		}
	}
}
