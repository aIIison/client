#include "replay.h"

#include "console.h"
#include "partner_aside.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>

// the partner's clock (docs/recorded_partner.md, "The partner's clock"): the
// track plays on its recorded time and stops only at a link or for its body.
namespace p2sr::recorded_partner {
	namespace {
		constexpr std::size_t no_link{ static_cast< std::size_t >( -1 ) };
		// past any block tick.
		constexpr double no_stop{ 1e9 };
		// a block tick this little behind the track still counts as at it.
		constexpr double same_tick{ 1e-6 };

		// an event is kept once seen; a state is read again each tick.
		bool kept( const link_t& link ) noexcept {
			// a gel link's source having run, and the runner's portal before a sprayer
			// press: they pass its place long before the block.
			if( link.m_kind == link_kind_t::gel || link.m_kind == link_kind_t::portal )
				return true;

			// a press group's logic heard.
			return link.m_kind == link_kind_t::press && link.m_reach < 0.0f && !link.m_gates[ 0 ].m_name[ 0 ];
		}

		// a link's check is read at a track position: near the link, and for some long before.
		bool watched_at( const link_t& link, double track ) noexcept {
			// is it near?
			if( std::fabs( static_cast< double >( link.m_block ) - track ) <= ramp_ticks )
				return true;

			// a gel link's sprayer runs on the runner's clock, maybe long before the partner
			// comes near, as does the portal before its press: watched from the start.
			if( link.m_kind == link_kind_t::gel || link.m_kind == link_kind_t::portal )
				return true;

			// what is thrown to it: from when it stands there for it, so a late partner sees it too.
			if( link.m_let_go && track >= static_cast< double >( link.m_loiter ) )
				return true;

			// the rest only once the recording had made it.
			if( track < static_cast< double >( link.m_made ) )
				return false;

			// a lag is the thing's age: a gate switched, or a cube dropped, well before the
			// partner came near would hold it in the open.
			return link.m_lag > 0;
		}

		body_reason_t tie_reason( tie_kind_t kind ) noexcept {
			switch( kind ) {
			case tie_kind_t::keep:
				return body_reason_t::keep;
			case tie_kind_t::sync:
				return body_reason_t::sync;
			case tie_kind_t::ready:
			case tie_kind_t::beside:
				break;
			}

			return body_reason_t::ready;
		}
	}

	// -- where the track is --

	std::int32_t Replay::run_tick( std::int32_t server_tick ) const noexcept {
		return static_cast< std::int32_t >( std::floor( track_at( server_tick ) ) );
	}

	double Replay::track_at( std::int32_t server_tick ) const noexcept {
		const double start = static_cast< double >( m_demo.m_run_start );

		// not followed yet: as far in as the server is past the start.
		if( m_track_tick < 0 )
			return start + static_cast< double >( server_tick - m_start_tick );

		// still to come: it plays on at its rate, up to its stop.
		if( server_tick >= m_track_tick )
			return start + std::min( m_into + m_rate * static_cast< double >( server_tick - m_track_tick ),
			                         std::max( m_stop, m_into ) );

		// played: as it was kept, if it still is.
		const std::size_t slot = static_cast< std::size_t >( server_tick ) % track_history;

		if( m_ring_ticks[ slot ] == server_tick )
			return start + m_ring[ slot ];

		return start + m_into - static_cast< double >( m_track_tick - server_tick );
	}

	// -- the step to the server's tick --

	void Replay::advance( std::int32_t server_tick, const player_state_t& player ) {
		// the first step since the start.
		if( m_track_tick < 0 ) {
			m_track_tick = m_start_tick;
			m_into       = 0.0;
		}

		const std::int32_t ran = std::max( server_tick - m_track_tick, 0 );

		watch_runner( server_tick );

		if( !m_exact )
			skip_loitering( );

		// the first link it may not pass.
		const bool  stood = m_rate <= 0.0;
		double      stop{ };
		std::size_t link{ };
		std::size_t held{ };

		if( !next_stop( stop, link, held ) )
			stop = no_stop;

		// full speed up to its block tick, and standing there.
		m_rate = stop - m_into <= 0.0 ? 0.0 : 1.0;
		watch_doors( ran );

		// is there still a floor under it, and can one released go on?
		body_world_t world = m_exact ? body_world_t{ } : body_world( );
		watch_floor( server_tick, ran, stood, world );

		// in step with the run again, a savestate puts it back on its track.
		if( !m_exact && m_fell != body_reason_t::none )
			take_up_jump( server_tick, player, stop, world );

		if( m_fell != body_reason_t::none )
			m_rate = 0.0;

		// a strike on what the run held comes on our laser's think as on the run's.
		if( !m_exact && m_rate > phase_rate && off_phase( track( ) ) ) {
			m_rate = phase_rate;
			console_detail( "[p2sr] %s: slows at track tick %.1f to strike on its laser's think\n", m_name, track( ) );
		}

		m_stop = stop;

		// off its track isn't a wait for the runner.
		const bool standing = m_rate <= 0.0 && ran > 0 && m_fell == body_reason_t::none;

		// play: without a body on the clock alone, else a step at a time.
		if( m_exact || m_fell != body_reason_t::none ) {
			m_into = std::min( m_into + m_rate * static_cast< double >( ran ), std::max( m_stop, m_into ) );
			set_stand( m_fell, server_tick );

			if( m_stand != body_reason_t::none )
				m_stood += ran;
		}
		else
			play_steps( server_tick, ran, player, world );

		// say what it waits for.
		if( standing )
			count_wait( server_tick, ran, link, held );

		m_blocked_link = standing && link != no_link ? static_cast< std::int32_t >( link ) : -1;
		keep_tick( server_tick );
	}

	// it frees links and ties.
	void Replay::watch_runner( std::int32_t server_tick ) {
		if( !m_adapts )
			return;

		watch_hands( );

		// first, as a tie may be about what they have behind them by now.
		watch_uses( server_tick );
		watch_ties( server_tick );
		watch_links( server_tick );
	}

	void Replay::keep_tick( std::int32_t server_tick ) {
		const std::size_t slot = static_cast< std::size_t >( server_tick ) % track_history;

		m_track_tick         = server_tick;
		m_ring[ slot ]       = m_into;
		m_ring_ticks[ slot ] = server_tick;

		// first: it compares with where they were before.
		m_runner_still        = runner_still( ) ? m_runner_still + 1 : 0;
		m_runner_before       = m_watched.m_position;
		m_runner_before_known = m_watched.m_known;
	}

	void Replay::keep_in_step( bool in_step ) {
		if( in_step == m_in_step )
			return;

		m_in_step = in_step;

		if( !m_adapts )
			return;

		m_exact = in_step;

		if( in_step || m_start_tick < 0 )
			return;

		settle_the_past( );
		console_detail( "[p2sr] %s: goes by its own timing from track tick %.1f\n", m_name, track( ) );
	}

	// both robots were on the run up to here, so what the runner had done by now is done, also where a hurried frame
	// ran past it.
	void Replay::settle_the_past( ) {
		const std::int32_t now      = whole_tick( );
		m_recovery.m_next           = { };
		m_recovery.m_next.m_used_to = done_by( m_demo, now );
		m_recovery.m_left_tick      = -1;
		m_recovery.m_left_use       = -1;
		m_recovery.m_alone_since    = -1;

		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			if( m_demo.m_links[ index ].m_made <= now )
				m_states[ index ].m_free = true;
		}

		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			if( m_demo.m_ties[ index ].m_touch.m_last <= now )
				m_tie_states[ index ].m_over = true;
		}
	}

	// -- the links --

	void Replay::watch_links( std::int32_t server_tick ) {
		const double now = track( );

		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			const link_t& link  = m_demo.m_links[ index ];
			link_state_t& state = m_states[ index ];

			if( state.m_free || m_game.m_live[ index ].m_unreadable )
				continue;

			// since when does its check pass? an event already seen isn't asked again.
			if( watched_at( link, now ) && ( state.m_since < 0 || !kept( link ) ) ) {
				if( !passes( index ) )
					state.m_since = -1;
				else if( state.m_since < 0 )
					state.m_since = server_tick;
			}

			// is that long enough ago?
			if( state.m_since < 0 || server_tick - state.m_since < link.m_lag )
				continue;

			state.m_free = true;

			if( state.m_blocked > 0 )
				console_detail( "[p2sr] %s: goes on from track tick %d after %d ticks standing for its %s link\n", m_name,
				                link.m_block, state.m_blocked, link_kind_name( link.m_kind ) );
		}
	}

	void Replay::skip_loitering( ) {
		// what it plays a second time takes as long as in the run.
		if( redoing( whole_tick( ) ) )
			return;

		const double start = static_cast< double >( m_demo.m_run_start );
		const double now   = track( );
		std::int32_t next  = -1;

		// the block tick ahead.
		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			const std::int32_t block = m_demo.m_links[ index ].m_block;

			if( m_game.m_live[ index ].m_unreadable || static_cast< double >( block ) <= now )
				continue;

			if( next < 0 || block < next )
				next = block;
		}

		if( next < 0 || m_fell != body_reason_t::none )
			return;

		// are all links there free, and where does the loitering before them begin?
		std::int32_t loiter = ( std::numeric_limits< std::int32_t >::min )( );

		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			if( m_demo.m_links[ index ].m_block != next || m_game.m_live[ index ].m_unreadable )
				continue;

			if( !m_states[ index ].m_free )
				return;

			loiter = std::max( loiter, m_demo.m_links[ index ].m_loiter );
		}

		// a test's hold on the way there still holds it.
		const bool holds_before = std::any_of( m_holds.begin( ), m_holds.end( ), [ & ]( const test_hold_t& hold ) {
			return !hold.m_state.m_free && hold.m_tick >= now && hold.m_tick <= next;
		} );

		if( holds_before )
			return;

		// up to the link, but never ahead of the recording's own time.
		double on_time = std::min( static_cast< double >( next ) - start,
		                           static_cast< double >( m_track_tick - m_start_tick ) );

		// never past a tie: what it does after one may end what the runner uses.
		for( const tie_t& tie : m_demo.m_ties ) {
			if( static_cast< double >( last_held( tie ) ) >= now )
				on_time = std::min( on_time, std::max( static_cast< double >( tie.m_block ), now ) - start );
		}

		// beside its path it has its way to walk first.
		if( apart( m_aside.m_off, { } ) != 0.0f )
			return;

		// does it loiter now, and is it late?
		if( now < static_cast< double >( loiter ) || on_time <= m_into )
			return;

		console_detail( "[p2sr] %s: skips its recording's loitering from track tick %.1f to %.1f\n", m_name, now,
		                start + on_time );
		m_into = on_time;
	}

	bool Replay::next_stop( double& into, std::size_t& link, std::size_t& held ) const noexcept {
		const double      track = static_cast< double >( m_demo.m_run_start ) + m_into;
		const std::size_t links = m_exact ? 0 : m_demo.m_links.size( );
		double            stop  = no_stop;

		link = no_link;
		held = no_link;

		// the first link ahead that isn't free.
		for( std::size_t index = 0; index < links; ++index ) {
			const std::int32_t block = m_demo.m_links[ index ].m_block;

			if( m_states[ index ].m_free || m_game.m_live[ index ].m_unreadable )
				continue;

			if( static_cast< double >( block ) < track - same_tick || block >= stop )
				continue;

			stop = block;
			link = index;
		}

		// or a test's hold before it.
		for( std::size_t index = 0; index < m_holds.size( ); ++index ) {
			const test_hold_t& hold = m_holds[ index ];

			if( hold.m_state.m_free || static_cast< double >( hold.m_tick ) < track - same_tick || hold.m_tick >= stop )
				continue;

			stop = hold.m_tick;
			link = no_link;
			held = index;
		}

		// or a button of its own that ran out, before the next one of its group: it is pressed again first.
		for( const press_span_t& span : m_demo.m_press_spans ) {
			const double block = static_cast< double >( span.m_block );

			if( !recovers( ) || block < track - same_tick || block >= stop || !ran_out( m_demo, span, m_last_tick ) )
				continue;

			stop = block;
			link = no_link;
			held = no_link;
		}

		into = stop - static_cast< double >( m_demo.m_run_start );

		return stop < no_stop;
	}

	void Replay::count_wait( std::int32_t server_tick, std::int32_t ran, std::size_t link, std::size_t held ) {
		m_waited += ran;

		// a link's, said as the wait begins.
		if( link != no_link ) {
			if( m_states[ link ].m_blocked == 0 ) {
				const link_t& blocked = m_demo.m_links[ link ];
				console_detail( "[p2sr] %s: stands at track tick %d (server tick %d) for its %s link (%s)\n", m_name,
				                blocked.m_block, server_tick, link_kind_name( blocked.m_kind ), link_name( blocked ) );
			}

			m_states[ link ].m_blocked += ran;
			return;
		}

		if( held == no_link )
			return;

		// a test's hold, over once it stood that long.
		test_hold_t& hold = m_holds[ held ];
		hold.m_state.m_blocked += ran;
		hold.m_state.m_free = hold.m_state.m_blocked >= hold.m_ticks;
	}

	void Replay::hold( std::int32_t tick, std::int32_t ticks, bool once ) {
		test_hold_t added{ };
		added.m_tick  = tick;
		added.m_ticks = ticks;
		added.m_once  = once;

		m_holds.push_back( added );
	}

	// what a link is about, for the log: its source's or gate's name, its press
	// group's logic, or nothing.
	const char* Replay::link_name( const link_t& link ) const noexcept {
		if( link.m_source.m_name[ 0 ] )
			return link.m_source.m_name;

		if( link.m_gates[ 0 ].m_name[ 0 ] )
			return link.m_gates[ 0 ].m_name;

		return link.m_target;
	}

	// -- its doors and its floor --

	void Replay::watch_doors( std::int32_t ran ) {
		const double now = track( );

		for( const body_item_t& item : m_demo.m_items ) {
			// only a door or moving part still ahead.
			if( !m_adapts || item.m_state < 0 || now >= static_cast< double >( item.m_tick ) )
				continue;

			// asking whether it is open keeps since when it is.
			const demos::gate_change_t& change = state_of( m_demo, item );

			if( now + ran >= static_cast< double >( change.m_tick ) )
				gate_open( change, 0 );
		}
	}

	void Replay::watch_floor( std::int32_t server_tick, std::int32_t ran, bool stood, const body_world_t& world ) {
		const std::int32_t at       = whole_tick( );
		const bool         on_track = !m_exact && m_fell == body_reason_t::none;

		// is what it stands on there?
		const bool floor     = !on_track || floor_there( m_demo, at, world );
		const bool on_ground = on_track && on_ground_at( m_demo, at );

		m_floorless = floor || !stood ? 0 : m_floorless + ran;
		m_floored   = on_ground && ( floor || m_floored );

		// a lift may come a few ticks later than the run's: the map's button that
		// starts it thinks every 6 (Propulsion Retrieval).
		const std::int32_t patience = m_floored ? 0 : outcome_late;

		if( m_floorless > patience && !( recovers( ) && dead_at( m_demo, at ) ) )
			let_go( rests_at( m_demo, at ) ? body_reason_t::funnel : body_reason_t::floor, server_tick );
	}

	void Replay::take_up_jump( std::int32_t server_tick, const player_state_t& player, double stop,
	                           const body_world_t& world ) {
		const double       start = static_cast< double >( m_demo.m_run_start );
		const std::int32_t at    = whole_tick( );
		loose_body_t&      body  = m_recovery.m_fall.m_body;

		body = moved_on( body, player );

		if( m_recovery.m_fall.m_misses )
			return;

		// never further on than it would be by now.
		const double       most = std::min( track( ) + m_stood, start + stop );
		const std::int32_t last = static_cast< std::int32_t >( std::floor( most ) );

		// on a landing whose floor came too late: from its last tick in the air on.
		std::int32_t from = at;

		if( m_fell == body_reason_t::floor ) {
			const std::int32_t earliest = std::max( at - max_step, 0 );

			while( from > earliest && on_floor( m_demo, from ) && floor_there( m_demo, at, world ) )
				--from;
		}

		if( on_floor( m_demo, from ) )
			from = at;

		// where can it go on?
		const std::int32_t up = takes_up( m_demo, from, last, body, world );

		if( up < 0 )
			return;

		console_detail( "[p2sr] %s: its body takes its jump up again at track tick %d (server tick %d)\n", m_name, up,
		                server_tick );

		// back on its track there.
		m_into                  = static_cast< double >( up ) - start;
		m_played.m_command_tick = -1;
		m_asked                 = -1.0;
		m_fell                  = body_reason_t::none;

		// back a tick or two, but no savestate: what it did stays done.
		m_played.m_outcome_tick = std::min( m_played.m_outcome_tick, up );
		m_played.m_signal_tick  = std::min( m_played.m_signal_tick, up );
		m_played.m_drop_tick    = std::min( m_played.m_drop_tick, up );

		clear_aside( );
		set_stand( body_reason_t::none, server_tick );
	}

	// -- its steps --

	void Replay::play_steps( std::int32_t server_tick, std::int32_t ran, const player_state_t& player,
	                         body_world_t& world ) {
		const double       start = static_cast< double >( m_demo.m_run_start );
		const step_start_t before{ m_into, m_aside };

		// while it stood, at a link too, it was given no commands: it starts with the next one.
		const bool    starts = m_blocked_link >= 0 && m_rate > 0.0;
		std::int32_t  played{ };
		body_reason_t reason = m_rate > 0.0 ? m_stand : body_reason_t::none;

		for( ; m_rate > 0.0 && !starts && played < ran && reason == body_reason_t::none; ++played ) {
			// does it come to a new tick of the track?
			const double next  = std::min( m_into + m_rate, std::max( m_stop, m_into ) );
			const bool   steps = std::floor( start + next ) > std::floor( start + m_into );

			if( steps )
				reason = try_step( m_into, before, server_tick, player.m_grounded, world );

			if( reason != body_reason_t::none )
				break;

			m_into = next;

			if( !steps )
				continue;

			// beside its path it moves along, but not through a portal.
			const std::int32_t arrived = static_cast< std::int32_t >( std::floor( start + next ) );
			set_aside( m_aside.m_next, !trips_on( m_demo, arrived ) );
		}

		if( m_rate > 0.0 )
			set_stand( reason, server_tick );

		// the ticks left over it stood.
		if( starts || reason != body_reason_t::none ) {
			m_stood += ran - played;
			m_waited += ran - played;
		}

		// the commands of the next ticks are only given when it takes the next
		// step. at a link the wait is the link's; the body says why too.
		if( m_fell == body_reason_t::none && ( m_into < m_stop || m_rate <= 0.0 ) ) {
			reason  = try_step( m_into, before, server_tick, player.m_grounded, world );
			m_asked = reason == body_reason_t::none && m_rate > 0.0 ? m_into : -1.0;
			set_stand( reason, server_tick );
		}

		if( m_stand != body_reason_t::none ) {
			m_rate = 0.0;
			m_stop = m_into;
		}

		if( m_rate > 0.0 || m_fell != body_reason_t::none )
			return;

		// walking, it goes on beside its path with the clock still.
		const bool walks = m_stand == body_reason_t::aside;
		set_aside( walks ? m_aside.m_next : m_aside.m_off, walks );
	}

	body_reason_t Replay::try_step( double into, const step_start_t& start, std::int32_t server_tick, bool grounded,
	                                body_world_t& world ) {
		const body_step_t step = step_from( into, server_tick, world );

		if( step.m_choice != body_choice_t::release )
			return step.m_reason;

		// our body isn't in the air yet: it doesn't take off.
		if( grounded ) {
			m_into  = start.m_into;
			m_aside = start.m_aside;
		}
		else
			let_go( step.m_reason, server_tick );

		return step.m_reason;
	}

	body_step_t Replay::step_from( double into, std::int32_t server_tick, body_world_t& world ) {
		// its command is given: the step was free then, and its own shot
		// may have moved its portals since.
		if( into == m_asked )
			return { body_choice_t::go, body_reason_t::none };

		// does a tie hold it?
		const double track = static_cast< double >( m_demo.m_run_start ) + into;
		const auto   here  = static_cast< std::int32_t >( std::floor( track ) );

		m_stand_tie = standing_tie( m_demo, m_watched, here, world.m_behind, m_tie_states );

		if( m_stand_tie >= 0 ) {
			const tie_t& tie = m_demo.m_ties[ static_cast< std::size_t >( m_stand_tie ) ];
			return { body_choice_t::stand, tie_reason( tie.m_kind ) };
		}

		// dead in its run it needs nothing of our game, and that isn't a fall.
		if( recovers( ) && dead_at( m_demo, here ) )
			return { body_choice_t::go, body_reason_t::none };

		if( recovers( ) && awaits_object( here ) )
			return { body_choice_t::stand, body_reason_t::object };

		// through the player's portals where they are.
		const std::int32_t asked = m_aside.m_asked;
		const auto         began = std::chrono::steady_clock::now( );
		const body_step_t  step  = go_aside( m_demo, here, server_tick, m_aside, world );

		// say it when its way was just looked for.
		const bool looked = m_aside.m_item && m_aside.m_asked != asked && m_aside.m_asked == server_tick;

		if( looked && console_details( ) ) {
			const std::chrono::duration< double, std::milli > took = std::chrono::steady_clock::now( ) - began;
			report_way( here, server_tick, took.count( ) );
		}

		// then the step itself.
		return step.m_choice == body_choice_t::go ? next_step( m_demo, here, world ) : step;
	}

	void Replay::report_way( std::int32_t tick, std::int32_t server_tick, double milliseconds ) const {
		const way_stop_t& stop = m_aside.m_stop;
		char              why[ 96 ]{ };

		// what is in its way?
		if( !m_aside.m_free )
			std::snprintf( why, sizeof( why ), "not free: %s at %d, %.0f %.0f %.0f, by %d", stop.m_why, stop.m_tick,
			               static_cast< double >( stop.m_at.m_x ), static_cast< double >( stop.m_at.m_y ),
			               static_cast< double >( stop.m_at.m_z ), stop.m_entity );

		// and how far beside the run's do the portals stand?
		const double in  = static_cast< double >( apart( m_aside.m_in, { } ) );
		const double out = static_cast< double >( apart( m_aside.m_out, { } ) );

		console_detail( "[p2sr] %s: at track tick %d (server tick %d) its way through the portals %.0f and %.0f units "
		                "beside its trip at %d is %s (%.2f ms)\n",
		                m_name, tick, server_tick, in, out, m_aside.m_item->m_tick, m_aside.m_free ? "free" : why,
		                milliseconds );
	}

	// -- its laser's think --

	bool Replay::off_phase( double track ) {
		if( !m_sources.m_field )
			return false;

		const std::size_t count = std::min( m_demo.m_strikes.size( ), m_game.m_lasers.size( ) );

		for( std::size_t index = 0; index < count; ++index ) {
			const demos::laser_strike_t& strike = m_demo.m_strikes[ index ];

			// does this strike come soon?
			if( track < static_cast< double >( strike.m_tick - phase_lead ) ||
			    track >= static_cast< double >( strike.m_tick - 1 ) || !strike.m_name[ 0 ] )
				continue;

			// only once ours is in its hands: slowing before misses a catch in flight.
			const auto in_hands = [ & ]( const partner_held_t& span ) {
				return span.m_from <= strike.m_tick && strike.m_tick <= span.m_to && holds( m_slot, span.m_ours );
			};

			if( std::none_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), in_hands ) )
				continue;

			// our laser.
			watch( m_game.m_lasers[ index ], strike.m_name, m_last_tick );

			const std::int32_t laser = m_game.m_lasers[ index ].m_index;

			if( laser < 0 )
				continue;

			// the server tick of its next think, after the last tick played.
			std::int64_t next{ };

			if( !m_sources.m_field( m_sources.m_context, laser, "m_nNextThinkTick", next ) || next <= m_track_tick )
				continue;

			// the track's tick played just before that think, playing on: is it whole
			// thinks away from the one before the strike?
			const std::int64_t before = static_cast< std::int64_t >( std::floor( track ) ) + next - 1 - m_track_tick;
			return ( before - ( strike.m_tick - 1 ) ) % laser_think_ticks != 0;
		}

		return false;
	}
}
