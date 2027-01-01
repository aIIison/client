#include "replay.h"

#include "console.h"

#include <algorithm>
#include <cmath>

// a run's shots and uses as our game needs them: a shot waits while the other player goes into its pair,
// aims beside a portal it would take down, and a use names our entity for the run's.
namespace p2sr::recorded_partner {
	namespace {
		constexpr std::uint32_t shot_buttons{ sdk::IN_ATTACK | sdk::IN_ATTACK2 };

		// the button that shoots a portal of the pair, 1 or 2.
		constexpr std::uint32_t button_of( std::int32_t portal ) noexcept {
			return portal == 1 ? sdk::IN_ATTACK : sdk::IN_ATTACK2;
		}

		// the run has this portal of the pair (1, 2) land in the turn of a shot made at a tick.
		bool lands_after( const partner_outcome_t& outcome, std::int32_t portal, std::int32_t tick ) noexcept {
			if( outcome.m_kind != outcome_kind_t::portal || outcome.m_portal != portal )
				return false;

			return outcome.m_tick >= tick && outcome.m_tick <= tick + outcome_late;
		}

		// a portal one of these buttons shoots, not there yet, from a tick on.
		bool still_to_land( const partner_outcome_t& outcome, std::uint32_t buttons, std::int32_t from ) noexcept {
			if( outcome.m_kind != outcome_kind_t::portal || outcome.m_tick < from )
				return false;

			return ( buttons & button_of( outcome.m_portal ) ) != 0 && !settled( outcome );
		}

		bool uses_at( const std::vector< demos::demo_usercmd_t >& commands, std::int32_t tick ) noexcept {
			const demos::demo_usercmd_t* command = demos::usercmd_at( commands, tick );

			return command && ( command->m_command.m_buttons & sdk::IN_USE ) != 0;
		}

		// where the use key that is down at a tick went down.
		std::int32_t use_pressed( const std::vector< demos::demo_usercmd_t >& commands, std::int32_t tick ) noexcept {
			while( uses_at( commands, tick - 1 ) )
				--tick;

			return tick;
		}

		// a portal of the other player's this near where the run had it stands there, in units: a new one that
		// overlaps it by no more than that is moved clear by the game.
		constexpr float same_place{ 16.0f };

		// a player's portal at a place was there in the run too as this shot was made, and still after it: the run
		// itself shows that both fit.
		bool fits_beside( const std::vector< demos::gate_t >& gates, std::int32_t owner, const vector_t& place,
		                  const partner_outcome_t& shot, std::int32_t tick ) noexcept {
			return std::any_of( gates.begin( ), gates.end( ), [ & ]( const demos::gate_t& gate ) {
				return gate.m_kind == demos::gate_kind_t::portal && gate.m_owner == owner && gate.m_open <= tick &&
				       open_at( gate, shot.m_tick ) && apart( gate.m_position, place ) <= same_place;
			} );
		}
	}

	// -- waiting for the other player --

	bool going_into( const player_state_t& other, const vector_t& portal ) noexcept {
		if( !other.m_known )
			return false;

		// a portal takes a player in once their middle is through it: a floor
		// portal's has their feet 36 units below it by then.
		vector_t middle = other.m_position;
		middle.m_z += 0.5f * player_height;

		// is it near enough?
		const vector_t to       = { portal.m_x - middle.m_x, portal.m_y - middle.m_y, portal.m_z - middle.m_z };
		const float    distance = std::sqrt( to.m_x * to.m_x + to.m_y * to.m_y + to.m_z * to.m_z );

		if( distance < 1.0f || distance > shot_wait_reach )
			return false;

		// and do they close on it fast enough to be in it before the shot has to go?
		const float closing =
		    ( other.m_velocity.m_x * to.m_x + other.m_velocity.m_y * to.m_y + other.m_velocity.m_z * to.m_z ) /
		    distance;

		return closing > 0.0f &&
		       closing * static_cast< float >( shot_wait_most ) / ticks_per_second >= distance - portal_mouth;
	}

	// the last run's tick a shot of the run's tick may be fired on, both of the pair placed in our game; -1
	// when it doesn't wait.
	std::int32_t Replay::shot_until( std::uint32_t buttons, std::int32_t tick ) const noexcept {
		const bool both_placed = m_own_portals[ 0 ].m_known && m_own_portals[ 1 ].m_known;

		if( m_exact || !both_placed || ( buttons & shot_buttons ) == 0 )
			return -1;

		const std::int32_t moved = ( buttons & sdk::IN_ATTACK ) != 0 ? 0 : 1;

		// going into the portal it moves, it would take that from under them: until they are through, and no
		// longer than the player's own next step through it allows.
		// (Doors' blue falling into orange's floor portal 2 at 562.)
		if( going_into( m_watched, m_own_portals[ moved ].m_position ) ) {
			std::int32_t until = tick + shot_wait_most;

			for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
				if( outcome.m_needed >= 0 && lands_after( outcome, moved + 1, tick ) )
					until = std::min( until, outcome.m_needed - step_lead - 1 );
			}

			return until > tick ? until : -1;
		}

		if( !going_into( m_watched, m_own_portals[ 1 - moved ].m_position ) )
			return -1;

		// going into the portal that stays, they come out of the new one: it isn't fired to land before the
		// run's did (Infinifling's blue comes out of orange's new portal 1 at 761).
		// on Lasers at 776 orange goes in after blue's portal 2 lands at 777, so nothing waits.
		for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
			if( lands_after( outcome, moved + 1, tick ) )
				return outcome.m_tick - 1 > tick ? outcome.m_tick - 1 : -1;
		}

		return -1;
	}

	// a new shot with the other player going into its pair waits (off the
	// command's buttons) as shot_until has it, then is made with its own view.
	void Replay::wait_shot( const demos::usercmd_t& recorded, const demos::usercmd_t* before, std::int32_t tick,
	                        player_command_t& command ) {
		// the last one was made.
		if( m_shot.m_fire >= 0 && tick > m_shot.m_fire ) {
			m_shot.m_from = -1;
			m_shot.m_fire = -1;
		}

		// decided once for each tick: a batch's older commands come again.
		if( tick > m_shot.m_decided ) {
			m_shot.m_decided = tick;
			decide_shot( recorded, before, tick, command );
		}

		if( m_shot.m_from < 0 )
			return;

		// made now, or still held back.
		if( tick == m_shot.m_fire ) {
			command.m_buttons |= m_shot.m_command.m_buttons;
			command.m_angles = m_shot.m_command.m_angles;
		}
		else if( tick >= m_shot.m_from )
			command.m_buttons &= ~shot_buttons;
	}

	void Replay::decide_shot( const demos::usercmd_t& recorded, const demos::usercmd_t* before, std::int32_t tick,
	                          const player_command_t& command ) {
		// none waits: is there a new one, and does it have to?
		if( m_shot.m_from < 0 ) {
			const std::uint32_t pressed = recorded.m_buttons & shot_buttons & ~( before ? before->m_buttons : 0u );
			const std::int32_t  until   = shot_until( pressed, tick );

			if( until <= tick ) {
				shot_made( pressed, tick );
				return;
			}

			m_shot.m_from              = tick;
			m_shot.m_command           = command;
			m_shot.m_command.m_buttons = pressed;
			console_detail( "[p2sr] %s: the other player is going into its portals at run tick %d, so its shot "
			                "waits (to %d at most)\n",
			                m_name, tick, until );
			return;
		}

		// one waits: is its time up?
		const std::int32_t until = shot_until( m_shot.m_command.m_buttons, m_shot.m_from );
		const bool         over  = until < 0 || tick >= until;

		if( m_shot.m_fire >= 0 || !over )
			return;

		m_shot.m_fire = tick;
		shot_made( m_shot.m_command.m_buttons, tick );
		console_detail( "[p2sr] %s: its shot of run tick %d is made at %d\n", m_name, m_shot.m_from, tick );
	}

	void Replay::shot_made( std::uint32_t buttons, std::int32_t tick ) noexcept {
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;

		for( std::size_t index = m_played.m_next_outcome;
		     index < list.size( ) && list[ index ].m_tick - outcome_early <= tick + 1; ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( outcome.m_kind == outcome_kind_t::portal && ( buttons & button_of( outcome.m_portal ) ) != 0 )
				outcome.m_shot = tick;
		}
	}

	// -- sparing a portal it still needs --

	// a shot that would land on a portal of the player's it still goes through would take that down: it stood
	// elsewhere in the run.
	// it aims beside it, as a person who sees it does, on every command until the portal is there.
	void Replay::spare_portals( std::int32_t tick, player_command_t& command ) {
		const std::uint32_t down = command.m_buttons & shot_buttons;
		path_t              path{ };

		if( down == 0 || m_exact )
			return;

		if( !m_sources.m_entity || !path_at( m_demo.m_moments, tick, path ) )
			return;

		// which portal is it for? one made later than in the run (wait_shot) is still for that one.
		const std::int32_t first = tick == m_shot.m_fire ? m_shot.m_from : tick;
		const auto         found =
		    std::find_if( m_demo.m_outcomes.begin( ), m_demo.m_outcomes.end( ),
		                  [ & ]( const partner_outcome_t& outcome ) { return still_to_land( outcome, down, first ); } );

		if( found == m_demo.m_outcomes.end( ) || found->m_tick > tick + outcome_late + shot_span )
			return;

		// where did the run aim? through a portal it can't be turned.
		const demos::runner_state_t* state = demos::runner_at( m_demo.m_runner_states, tick );
		const vector_t               eye   = raised( path.m_position, state && state->m_ducked ? ducked_eye_height : eye_height );
		const vector_t               was   = facing( eye, offset_by( found->m_position, found->m_beside, -1.0f ) );

		if( view_apart( was, command.m_angles ) > straight_shot )
			return;

		// does it have to go beside the run's place, and is there room? without, it shoots as in the run.
		if( apart( found->m_beside, { } ) == 0.0f )
			move_beside( *found, tick );

		if( apart( found->m_beside, { } ) == 0.0f )
			return;

		// turn the view as far as the new place is from the run's.
		const vector_t aim = facing( eye, found->m_position );
		command.m_angles   = offset_by( command.m_angles,
		                                { aim.m_x - was.m_x, std::remainder( aim.m_y - was.m_y, 360.0f ), 0.0f } );
	}

	// moves a portal of the run's that isn't there yet clear of the ones the partner still goes through.
	void Replay::move_beside( partner_outcome_t& outcome, std::int32_t tick ) {
		demos::gate_t gate{ };
		gate.m_position = outcome.m_position;
		gate.m_angles   = outcome.m_angles;

		const std::int32_t runner = 3 - portal_owner( m_demo.m_robot );

		// theirs stood there in the run too: its own shot took it down, or a late player is about to move it.
		for( const demos::gate_t& one : m_demo.m_gates ) {
			if( one.m_owner == runner && one.m_open <= tick && serves( gate, one.m_position ) )
				return;
		}

		// the first trip through one of theirs that it would take down: until then it has to stay up.
		const live_pair_t theirs     = live_pair( 1 - m_slot );
		const bool        first_down = theirs.m_has_first && serves( gate, theirs.m_first ) &&
		                        !fits_beside( m_demo.m_gates, runner, theirs.m_first, outcome, tick );
		const bool second_down = theirs.m_has_second && serves( gate, theirs.m_second ) &&
		                         !fits_beside( m_demo.m_gates, runner, theirs.m_second, outcome, tick );

		const std::int32_t trips[ 2 ]{
		    first_down ? first_trip( tick, theirs.m_first ) : -1,
		    second_down ? first_trip( tick, theirs.m_second ) : -1,
		};
		const std::int32_t through = trips[ 0 ] < 0 || trips[ 1 ] < 0 ? std::max( trips[ 0 ], trips[ 1 ] )
		                                                              : std::min( trips[ 0 ], trips[ 1 ] );

		// it needs its own there before it is through: one of the two is lost anyway.
		if( through < 0 || ( outcome.m_needed >= 0 && outcome.m_needed <= through ) )
			return;

		// is there room beside them?
		struct surface_t {
			const Replay&            m_replay;
			const partner_outcome_t& m_outcome;
			const demos::gate_t&     m_gate;

			bool usable( const vector_t& at ) const {
				return m_replay.can_stand( m_outcome, m_gate, at );
			}
		};

		surface_t surface{ *this, outcome, gate };
		vector_t  place{ };

		if( !place_clear( gate, other_portals( outcome.m_portal ), member_callback< &surface_t::usable >, &surface, place ) )
			return;

		outcome.m_beside   = offset_by( place, outcome.m_position, -1.0f );
		outcome.m_position = place;

		console_detail( "[p2sr] %s: its shot at run tick %d would take down a portal it still goes through at %d; it "
		                "aims %.0f units beside, at %.1f %.1f %.1f\n",
		                m_name, tick, through, static_cast< double >( apart( outcome.m_beside, { } ) ),
		                static_cast< double >( place.m_x ), static_cast< double >( place.m_y ),
		                static_cast< double >( place.m_z ) );
	}

	// the first trip of its track after a tick through a pair of the player's that is up in our game, when one of
	// that pair is at place; -1 none. one ahead of it may have it up before the run did.
	std::int32_t Replay::first_trip( std::int32_t tick, const vector_t& place ) {
		const std::int32_t runner = 3 - portal_owner( m_demo.m_robot );
		std::int32_t       first{ -1 };

		for( const body_item_t& item : m_demo.m_items ) {
			if( item.m_kind != body_item_kind_t::trip || item.m_tick <= tick )
				continue;

			if( item.m_gates[ 0 ] < 0 || item.m_gates[ 1 ] < 0 )
				continue;

			// was it through the player's pair?
			const demos::gate_t& entry = m_demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ];
			const demos::gate_t& exit  = m_demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ];

			if( entry.m_owner != runner || exit.m_owner != runner )
				continue;

			// does our player's pair serve it?
			vector_t in{ }, out{ };

			if( !portals_shift( 1 - m_slot, entry, exit, in, out ) )
				continue;

			// and is one of the two at the place?
			vector_t shift{ };

			const bool there = portal_shift( entry, place, shift ) || portal_shift( exit, place, shift );

			if( there && ( first < 0 || item.m_tick < first ) )
				first = item.m_tick;
		}

		return first;
	}

	// a portal of the run's can be moved to a place: its own way through there follows a portal only so far.
	bool Replay::can_stand( const partner_outcome_t& outcome, const demos::gate_t& gate, const vector_t& at ) const {
		vector_t shift{ };

		if( outcome.m_needed >= 0 && !portal_shift( gate, at, shift ) )
			return false;

		return on_surface( at, outcome.m_angles );
	}

	// a surface behind the whole of a portal there, and room in front of it.
	bool Replay::on_surface( const vector_t& place, const vector_t& angles ) const {
		const vector_t out   = forward_of( angles );
		const auto     spots = portal_spots( place, angles );

		return m_sources.m_sweep && std::all_of( spots.begin( ), spots.end( ),
		                                         [ & ]( const vector_t& at ) { return surface_behind( at, out ); } );
	}

	bool Replay::surface_behind( const vector_t& at, const vector_t& out ) const {
		constexpr float depth{ 4.0f }, half{ 0.5f };
		sweep_t         hit{ };

		// a small box from in front of the surface to behind it.
		return m_sources.m_sweep( m_sources.m_context, offset_by( at, out, depth ), offset_by( at, out, -depth ),
		                          { -half, -half, -half }, { half, half, half }, nullptr, 0, m_slot + 1, hit ) &&
		       hit.m_hit && !hit.m_start_solid;
	}

	// -- its uses --

	void Replay::use_ours( const demos::usercmd_t& recorded, std::int32_t tick, player_command_t& command ) {
		// the game lets a use take what the other player holds.
		if( ( command.m_buttons & sdk::IN_USE ) != 0 && takes_theirs( tick ) ) {
			command.m_buttons &= ~sdk::IN_USE;
			return;
		}

		if( recorded.m_used <= 0 || !m_sources.m_entity )
			return;

		// through which portal of ours, if any?
		const std::int32_t through = recorded.m_used_through > 0 ? used_through( recorded.m_used_through, tick ) : 0;

		if( through < 0 )
			return;

		// and which of our entities?
		std::int32_t index{ };

		if( !find_used( recorded.m_used, tick, index ) )
			return;

		command.m_used         = static_cast< std::int16_t >( index );
		command.m_used_through = static_cast< std::int16_t >( through );
	}

	// its use at a tick would take what is the runner's in our game, and the run's didn't hand over there.
	bool Replay::takes_theirs( std::int32_t tick ) const {
		if( m_exact )
			return false;

		// what it does is decided where the key went down: left out from there on, it isn't pressed anew later.
		const std::int32_t pressed = use_pressed( m_demo.m_commands, tick );

		if( carries_theirs( pressed ) )
			return true;

		for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
			if( !outcome_in_hand( outcome.m_kind ) || outcome.m_tick < pressed || outcome.m_tick > pressed + use_lead )
				continue;

			// what of ours is it?
			std::int32_t    index{ -1 };
			server_entity_t found{ };

			if( !ours( outcome.m_entity, outcome.m_position, index, found ) )
				continue;

			if( holds( 1 - m_slot, index ) && !may_take( outcome, index, found.m_position ) )
				return true;
		}

		return false;
	}

	// the run has an object in hand at a tick that the runner took in our game: a use there finds empty hands.
	bool Replay::carries_theirs( std::int32_t tick ) const {
		for( const partner_held_t& held : m_demo.m_held ) {
			if( !carries( held, tick ) )
				continue;

			// until its pickup's turn is over, a use can still be the one that takes it.
			const bool may_come = tick <= held.m_from + outcome_late;
			const bool handed   = may_come && handed_over( m_demo, held.m_entity, held.m_from );

			if( holds_ours( 1 - m_slot, held.m_entity ) && !handed )
				return true;

			if( !may_come && theirs( held.m_entity ) )
				return true;
		}

		return false;
	}

	// our portal for the run's one of that index at a tick; -1 for none.
	std::int32_t Replay::used_through( std::int32_t recorded, std::int32_t tick ) {
		const demos::gate_t* portal = gate_of( m_demo.m_gates, demos::gate_kind_t::portal, recorded, tick );

		if( !portal || portal->m_owner <= 0 )
			return -1;

		// with its portal buttons exchanged, its portal 1 is the run's 2.
		const std::int32_t slot    = portal->m_owner - 1;
		const bool         swapped = m_swap_portals && slot == m_slot;

		return live_portal( slot, swapped ? 3 - portal->m_portal : portal->m_portal, m_last_tick );
	}

	// ours of what the run used, by its index there.
	bool Replay::find_used( std::int32_t used, std::int32_t tick, std::int32_t& index ) {
		server_entity_t found{ };

		// an object may be made during the run: found as a pickup's.
		for( const partner_held_t& held : m_demo.m_held ) {
			if( held.m_entity == used && held.m_to >= tick && !held.m_path.empty( ) )
				return ours( used, held.m_path.front( ).m_position, index, found );
		}

		// the map's have the run's index.
		index = used;

		return m_sources.m_entity( m_sources.m_context, index, found ) && !carriable( found.m_class );
	}
}
