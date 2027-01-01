#include "partner_links.h"

#include "demo_files/map_presses.h"
#include "link_build.h"
#include "replay.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

// how each kind of link is found in the recording (docs/recorded_partner.md, "Links").
namespace p2sr::recorded_partner {
	namespace {
		// in the air since its last act there is nowhere to wait, and from its last ground nobody could see
		// a gate that changed only after it (a packet shows the tick before it): whether to jump is the
		// body's and the ties' to say.
		bool nowhere_to_wait( const link_t& link ) noexcept {
			const bool unseen = link.m_kind == link_kind_t::gate && link.m_made - 1 > link.m_block;

			return link.m_block < 0 || unseen;
		}

		// defined with their kinds below.
		void gate_links( const replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t* runner,
		                 std::vector< link_t >& out );
		void press_links( replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t& runner,
		                  std::vector< link_t >& out );
		void object_links( const replay_demo_t& demo, const demos::robot_track_t* runner, std::vector< link_t >& out );
	}

	// -- all of them --

	void build_links( replay_demo_t& demo, const demos::map_io_t* io, const demos::robot_track_t* runner,
	                  const demos::robot_track_t* partner ) {
		std::vector< link_t >& out = demo.m_links;
		out.clear( );
		demo.m_press_spans.clear( );

		// the kinds, each as far as its sources are there.
		if( io )
			gate_links( demo, *io, runner, out );

		if( io && runner )
			press_links( demo, *io, *runner, out );

		object_links( demo, runner, out );

		if( io && partner )
			gel_links( demo, *io, *partner, runner, out );

		// only those it can wait at, by block tick.
		out.erase( std::remove_if( out.begin( ), out.end( ), &nowhere_to_wait ), out.end( ) );
		std::stable_sort( out.begin( ), out.end( ),
		                  []( const link_t& left, const link_t& right ) { return left.m_block < right.m_block; } );
	}

	const char* link_kind_name( link_kind_t kind ) noexcept {
		switch( kind ) {
		case link_kind_t::portal:
			return "portal";
		case link_kind_t::gate:
			return "gate";
		case link_kind_t::press:
			return "press";
		case link_kind_t::object:
			return "object";
		case link_kind_t::gel:
			return "gel";
		}

		return "?";
	}

	// -- where the partner waits --

	namespace {
		// one past the partner's last outcome before limit, at least the run's
		// start.
		std::int32_t lowest( const replay_demo_t& demo, std::int32_t limit ) noexcept {
			std::int32_t earliest = demo.m_run_start;

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				if( outcome.m_tick < limit )
					earliest = std::max( earliest, outcome.m_tick + 1 );
			}

			return earliest;
		}

		// the loitering before the block tick: the earliest moment after earliest
		// from which the partner stays within loiter_reach of its place there.
		std::int32_t loiter_from( const replay_demo_t& demo, std::int32_t block, std::int32_t earliest ) noexcept {
			path_t at{ };

			if( block < 0 || !path_at( demo.m_moments, block, at ) )
				return block;

			std::int32_t from = block;

			for( auto moment = demo.m_moments.rbegin( ); moment != demo.m_moments.rend( ); ++moment ) {
				if( moment->m_tick > block )
					continue;

				if( moment->m_tick < earliest || apart( moment->m_position, at.m_position ) > loiter_reach )
					break;

				from = moment->m_tick;
			}

			return from;
		}
	}

	std::int32_t block_tick( const replay_demo_t& demo, std::int32_t limit ) noexcept {
		const std::int32_t earliest = lowest( demo, limit );

		for( std::size_t index = demo.m_moments.size( ); index-- > 0; ) {
			const std::int32_t tick = demo.m_moments[ index ].m_tick;

			if( tick >= limit )
				continue;

			if( tick < earliest )
				break;

			if( grounded( demo, index ) )
				return tick;
		}

		return none;
	}

	link_t make_link( link_kind_t kind, std::int32_t made, std::int32_t used ) noexcept {
		link_t link{ };
		link.m_kind   = kind;
		link.m_made   = made;
		link.m_used   = used;
		link.m_block  = none;
		link.m_loiter = none;
		link.m_reach  = -1.0f;

		return link;
	}

	void finish_link( const replay_demo_t& demo, link_t& link, std::int32_t limit ) noexcept {
		link.m_block  = block_tick( demo, limit );
		link.m_loiter = loiter_from( demo, link.m_block, lowest( demo, limit ) );

		// a gate swings and gel flies: it has to be as old as it was in the run.
		const bool takes_time = link.m_kind == link_kind_t::gate || link.m_kind == link_kind_t::gel;

		if( takes_time )
			link.m_lag = std::min( std::max( link.m_block - link.m_made, 0 ), settle_cap );
		else
			link.m_lag = 0;
	}

	bool partner_presses( const partner_outcome_t& outcome ) noexcept {
		return outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::use;
	}

	namespace {
		// what the partner waits for was made only after its block tick (tick, its
		// use, when it has none): it goes once the runner is as near place as the
		// run's was at that tick, or it would stand with nobody late.
		void as_near( link_t& link, const demos::robot_track_t& runner, const vector_t& place,
		              std::int32_t tick ) noexcept {
			const std::int32_t from = link.m_block >= 0 ? link.m_block : tick;

			if( link.m_made <= from )
				return;

			const demos::track_moment_t* there = moment_at( runner.m_moments, from );

			if( !there )
				return;

			link.m_place = place;
			link.m_reach = apart( there->m_position, place );
		}

		// -- 3 and 5: gates --

		// a gate, what switches it and the place it is met in.
		struct mapped_gate_t {
			const demos::gate_t&       m_gate;
			std::vector< std::size_t > m_sources;
			volume_t                   m_volume;
		};

		// one activation of a gate's source: its tick, the runner's or the
		// partner's.
		struct activation_t {
			std::int32_t m_tick;
			bool         m_runner;
		};

		// the first tick a track's hull is in a trigger's box; -1 never.
		template < typename moment_t >
		std::int32_t first_in( const std::vector< moment_t >& moments,
		                       const demos::map_io_entity_t&  trigger ) noexcept {
			const volume_t volume = volume_of_box( trigger.m_mins, trigger.m_maxs );
			return first_meet( moments, volume, ( std::numeric_limits< std::int32_t >::min )( ), none );
		}

		// a trigger: when each robot's hull was first in it.
		void trigger_activations( const replay_demo_t& demo, const demos::map_io_entity_t& trigger,
		                          const demos::robot_track_t* runner, std::int32_t latest,
		                          std::vector< activation_t >& out ) {
			const std::int32_t theirs = runner ? first_in( runner->m_moments, trigger ) : none;
			const std::int32_t ours   = first_in( demo.m_moments, trigger );

			if( theirs >= 0 && theirs <= latest )
				out.push_back( { theirs, true } );

			if( ours >= 0 && ours <= latest )
				out.push_back( { ours, false } );
		}

		// a button: those the runner's track pressed down, or the partner's outcomes name.
		void button_activations( const replay_demo_t& demo, const demos::map_io_entity_t& button,
		                         const demos::robot_track_t* runner, std::int32_t latest,
		                         std::vector< activation_t >& out ) {
			static const std::vector< demos::press_change_t > no_presses;

			for( const demos::press_change_t& press : runner ? runner->m_presses : no_presses ) {
				if( press.m_down && press.m_tick <= latest && same_button( button, press.m_name, press.m_position ) )
					out.push_back( { press.m_tick, true } );
			}

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				if( partner_presses( outcome ) && outcome.m_tick <= latest &&
				    same_button( button, outcome.m_name, outcome.m_position ) )
					out.push_back( { outcome.m_tick, false } );
			}
		}

		// the gate's sources' activations up to an outcome_late past its opening.
		std::vector< activation_t > activations( const replay_demo_t& demo, const demos::map_io_t& io,
		                                         const mapped_gate_t& mapped, const demos::robot_track_t* runner ) {
			const std::int32_t          latest = mapped.m_gate.m_open + outcome_late;
			std::vector< activation_t > found;

			for( const std::size_t index : mapped.m_sources ) {
				const demos::map_io_entity_t& source = io.m_entities[ index ];

				if( !gate_source( source ) )
					continue;

				if( demos::button_class( source.m_class_name ) )
					button_activations( demo, source, runner, latest, found );
				else
					trigger_activations( demo, source, runner, latest, found );
			}

			return found;
		}

		// a bridge or funnel projector's: the first tick from its opening the
		// partner used what it projects, before it closed; -1 for none.
		std::int32_t first_carried( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept {
			const std::int32_t own = portal_owner( demo.m_robot );

			for( const demos::carrier_use_t& use : demo.m_carriers ) {
				if( use.m_player == own && use.m_projector == gate.m_entity && open_at( gate, use.m_tick ) )
					return use.m_tick;
			}

			return none;
		}

		// the straight line between two places goes through the entity's box.
		bool crosses( const demos::map_io_entity_t& entity, const vector_t& from, const vector_t& to ) noexcept {
			float enter = 0.0f;
			float leave = 1.0f;

			// which part of the line is between the box's sides, on every axis?
			for( float vector_t::* axis : { &vector_t::m_x, &vector_t::m_y, &vector_t::m_z } ) {
				const float along = to.*axis - from.*axis;
				const float low   = entity.m_mins.*axis - from.*axis;
				const float high  = entity.m_maxs.*axis - from.*axis;

				// along the sides: in between them, or never.
				if( along == 0.0f ) {
					if( low > 0.0f || high < 0.0f )
						return false;

					continue;
				}

				enter = std::max( enter, std::min( low / along, high / along ) );
				leave = std::min( leave, std::max( low / along, high / along ) );
			}

			return entity.m_box && enter <= leave;
		}

		// the partner's first portal shot through a fizzler while it was off:
		// the command's tick, before until (-1: no end); -1 for none.
		std::int32_t first_shot( const replay_demo_t& demo, const demos::map_io_t& io, const demos::gate_t& gate,
		                         std::int32_t until ) noexcept {
			if( gate.m_kind != demos::gate_kind_t::fizzler )
				return none;

			for( const partner_outcome_t& shot : demo.m_outcomes ) {
				if( shot.m_kind != outcome_kind_t::portal )
					continue;

				// was it off as the partner shot?
				const std::int32_t act = press_act( demo, shot_button( shot.m_portal ), shot.m_tick );

				if( !open_at( gate, act ) || ( until >= 0 && act >= until ) )
					continue;

				path_t at{ };

				if( !path_at( demo.m_moments, act, at ) )
					continue;

				// does the shot go through it?
				const vector_t eye     = raised( at.m_position, eye_height );
				const auto     through = [ & ]( const demos::map_io_entity_t& entity ) {
                    return part_of_gate( gate, entity ) && crosses( entity, eye, shot.m_position );
				};

				if( std::any_of( io.m_entities.begin( ), io.m_entities.end( ), through ) )
					return act;
			}

			return none;
		}

		// 3: the partner meets a fizzler it didn't switch off after it went off, shoots
		// through it, or uses the bridge or funnel of a projector switched on. a door or
		// a moving part is its body's.
		void gate_wait( const replay_demo_t& demo, const demos::map_io_t& io, const mapped_gate_t& mapped,
		                const demos::robot_track_t* runner, std::vector< link_t >& out ) {
			const demos::gate_t& gate      = mapped.m_gate;
			const bool           projector = gate.m_kind == demos::gate_kind_t::projector;
			const bool           fizzler   = gate.m_kind == demos::gate_kind_t::fizzler;

			if( gate.m_open <= demo.m_run_start || ( !projector && !fizzler ) )
				return;

			// when did the partner first need it?
			std::int32_t       used = projector ? first_carried( demo, gate )
			                                    : first_meet( demo.m_moments, mapped.m_volume, gate.m_open, none );
			const std::int32_t shot = first_shot( demo, io, gate, used );

			if( shot >= 0 )
				used = shot;

			if( used < 0 )
				return;

			// who opened it: the last activation of its sources, the
			// runner's in a tie. not the partner's own.
			const std::vector< activation_t > found = activations( demo, io, mapped, runner );
			std::int32_t                      last  = none;

			for( const activation_t& one : found )
				last = std::max( last, one.m_tick );

			const bool runners = std::any_of( found.begin( ), found.end( ), [ & ]( const activation_t& one ) {
				return one.m_runner && one.m_tick >= last - outcome_late;
			} );

			if( !found.empty( ) && !runners )
				return;

			link_t link       = make_link( link_kind_t::gate, gate.m_open, used );
			link.m_gates[ 0 ] = gate;
			finish_link( demo, link, used );

			// a fizzler is off at once, with no swing to wait out; not 0, so
			// it is watched from its opening on and seen off counts, though
			// it is on again by b (a quick step on Gel Maze's button).
			if( shot >= 0 )
				link.m_lag = std::min( link.m_lag, 1 );

			out.push_back( link );
		}

		void gate_links( const replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t* runner,
		                 std::vector< link_t >& out ) {
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( !waited_gate( gate.m_kind ) )
					continue;

				const mapped_gate_t mapped{ gate, behind( io, gate ), volume_of( gate, &io ) };
				gate_wait( demo, io, mapped, runner, out );
			}
		}

		// -- 7: presses that need every robot's --

		std::int32_t seconds_ticks( float seconds ) noexcept {
			return static_cast< std::int32_t >( std::lround( seconds * ticks_per_second ) );
		}

		// the group's press that a button (its targetname and place) is: by name,
		// or by place for an unnamed one, the nearest when they share a name;
		// null for none of them.
		const demos::map_press_t* press_of( const demos::press_group_t& group, const char* name,
		                                    const vector_t& position ) noexcept {
			const demos::map_press_t* nearest = nullptr;

			for( const demos::map_press_t& press : group.m_presses ) {
				const float away = apart( press.m_position, position );
				const bool  same = name[ 0 ] ? equal_without_case( press.m_entity, name ) : away <= button_reach;

				if( same && ( !nearest || away < apart( nearest->m_position, position ) ) )
					nearest = &press;
			}

			return nearest;
		}

		// the tick a track's press ended: the next time that button came up; -1 never.
		std::int32_t released( const std::vector< demos::press_change_t >& presses, std::size_t press ) noexcept {
			for( std::size_t later = press + 1; later < presses.size( ); ++later ) {
				if( !presses[ later ].m_down && presses[ later ].m_entity == presses[ press ].m_entity )
					return presses[ later ].m_tick;
			}

			return none;
		}

		// a press group's link for the partner's press of one of its buttons (ours), when the
		// runner pressed another of them so that the group fired: its last button down at that
		// tick, or pressed while the partner's lasts (one that is held: before it comes up).
		void press_link( const replay_demo_t& demo, const demos::robot_track_t& runner,
		                 const partner_outcome_t& outcome, const demos::press_group_t& group,
		                 const demos::map_press_t& ours, std::vector< link_t >& out ) {
			const std::int32_t pressed = outcome.m_tick;
			const std::int32_t lasts   = seconds_ticks( ours.m_lasts );
			const std::int32_t up      = came_up( demo.m_presses, outcome.m_entity, pressed );

			const demos::press_change_t* chosen = nullptr;
			const demos::map_press_t*    theirs = nullptr;

			for( std::size_t index = 0; index < runner.m_presses.size( ); ++index ) {
				const demos::press_change_t& press = runner.m_presses[ index ];

				// another button of the group? by entity: a group's buttons can share one name.
				if( !press.m_down || press.m_entity == outcome.m_entity )
					continue;

				const demos::map_press_t* of_group = press_of( group, press.m_name, press.m_position );

				if( !of_group )
					continue;

				// down as the partner pressed, or pressed after it, in time?
				bool counts{ };

				if( press.m_tick <= pressed ) {
					const std::int32_t off = released( runner.m_presses, index );
					counts                 = off < 0 || off > pressed || pressed - press.m_tick <= seconds_ticks( of_group->m_lasts );
				}
				else if( !chosen )
					counts = lasts > 0 ? press.m_tick - pressed <= lasts : up < 0 || press.m_tick < up;

				if( !counts )
					continue;

				chosen = &press;
				theirs = of_group;
			}

			if( !chosen )
				return;

			link_t link = make_link( link_kind_t::press, chosen->m_tick, pressed );
			copy_text( link.m_target, sizeof( link.m_target ), theirs->m_hears.c_str( ) );
			finish_link( demo, link, pressed );
			as_near( link, runner, chosen->m_position, pressed );
			out.push_back( link );
		}

		// its uses of a group's other buttons before a press of one, as far as they still count then.
		void press_spans( replay_demo_t& demo, const demos::press_group_t& group, const partner_outcome_t& second ) {
			const std::int32_t block = block_tick( demo, second.m_tick );

			for( const partner_outcome_t& first : demo.m_outcomes ) {
				if( first.m_kind != outcome_kind_t::use || first.m_entity == second.m_entity || first.m_tick >= block )
					continue;

				const demos::map_press_t* button = press_of( group, first.m_name, first.m_position );
				const std::int32_t        lasts  = button ? seconds_ticks( button->m_lasts ) : 0;

				// one from before a death of its isn't pressed again.
				if( second.m_tick - first.m_tick < lasts && first_floor( demo, block ) <= first.m_tick )
					demo.m_press_spans.push_back( { first.m_tick, second.m_tick, lasts, block } );
			}
		}

		void press_links( replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t& runner,
		                  std::vector< link_t >& out ) {
			// the map's press groups.
			for( const demos::press_group_t& group : demos::press_groups( io ) ) {
				for( const partner_outcome_t& outcome : demo.m_outcomes ) {
					if( !partner_presses( outcome ) )
						continue;

					const demos::map_press_t* ours = press_of( group, outcome.m_name, outcome.m_position );

					if( !ours )
						continue;

					press_link( demo, runner, outcome, group, *ours, out );
					press_spans( demo, group, outcome );
				}
			}

			// twin levers the runner pressed its half of (press_pairs).
			std::vector< press_pair_t > pairs;
			press_pairs( demo, pairs );

			for( const press_pair_t& pair : pairs ) {
				if( !pair.m_theirs )
					continue;

				link_t link       = make_link( link_kind_t::press, pair.m_other.m_open, pair.m_use );
				link.m_gates[ 0 ] = pair.m_other;
				copy_text( link.m_target, sizeof( link.m_target ), pair.m_other.m_name );
				finish_link( demo, link, pair.m_use );
				as_near( link, runner, pair.m_other.m_position, pair.m_use );
				out.push_back( link );
			}
		}

		// -- 8: objects --

		// an object moves from this many units a tick on.
		constexpr float object_slowest{ 0.5f };

		// the tick somebody else had brought what the partner picks up; -1 when nobody did.
		std::int32_t brought_at( const replay_demo_t& demo, const partner_held_t& held ) noexcept {
			std::int32_t brought = brought_by_runner( demo, held );

			if( brought >= 0 )
				return brought;

			// its own.
			if( had_since( demo, held, none ) )
				return none;

			// what it catches in flight is put on its way for it.
			std::int32_t tick{ };
			vector_t     place{ };

			if( catch_hold( demo, held, tick, place ) )
				return none;

			// or the world brought it on its own clock: a dropper on a timer from the map's spawn, which
			// our game runs off the run's start by its own load (Catapult Catch's cube, at the run's 507
			// and in a test drive at 626).
			for( const demos::demo_moment_t& point : held.m_coming ) {
				if( apart( point.m_position, held.m_path.front( ).m_position ) <= match_reach ) {
					brought = point.m_tick;
					break;
				}
			}

			// and it lay where the partner took it for a while.
			return brought > held.m_from - catch_lead ? none : brought;
		}

		// for how many ticks up to the block tick the run's object had been on its way within reach of the place. 0 for
		// one that lay there.
		std::int32_t comes_for( const partner_held_t& held, const link_t& link ) noexcept {
			std::int32_t ticks{ };
			path_t       at{ }, before{ };

			while( ticks < ramp_ticks && path_at( held.m_coming, link.m_block - ticks, at ) &&
			       path_at( held.m_coming, link.m_block - ticks - 1, before ) ) {
				const bool lies = apart( at.m_position, before.m_position ) < object_slowest;

				if( lies || apart( before.m_position, link.m_place ) > link.m_near )
					break;

				++ticks;
			}

			return ticks;
		}

		// what it catches out of a dropper: whoever sets that off may be late, and then nothing of ours is there yet to
		// put on its way (Turret Ninja).
		void dropper_link( const replay_demo_t& demo, const partner_held_t& held, std::vector< link_t >& out ) {
			demos::demo_moment_t start{ };
			vector_t             velocity{ };

			if( !flight_start( demo, held, start, velocity ) )
				return;

			// was it made in the air, on this fall?
			const auto fell = std::find_if( demo.m_falls.begin( ), demo.m_falls.end( ), [ & ]( const partner_fall_t& fall ) {
				return fall.m_entity == held.m_entity && !fall.m_lay && fall.m_path.front( ).m_tick <= start.m_tick &&
				       fall.m_path.back( ).m_tick >= start.m_tick;
			} );

			if( fell == demo.m_falls.end( ) )
				return;

			link_t link = make_link( link_kind_t::object, fell->m_path.front( ).m_tick, held.m_from );
			copy_text( link.m_target, sizeof( link.m_target ), held.m_name );
			finish_link( demo, link, start.m_tick );

			// as old as the run's was there, and no sooner.
			link.m_lag    = link.m_block - link.m_made;
			link.m_loiter = link.m_block;

			if( link.m_lag >= 0 )
				out.push_back( link );
		}

		// when the run's runner let go of it by a tick; none when they still had it then, or never had.
		std::int32_t let_go_by( const replay_demo_t& demo, std::int32_t entity, std::int32_t tick ) noexcept {
			std::int32_t let_go = none;

			for( const demos::taken_t& taken : demo.m_taken ) {
				if( taken.m_entity == entity && taken.m_tick <= tick )
					let_go = taken.m_dropped <= tick ? taken.m_dropped : none;
			}

			return let_go;
		}

		void object_links( const replay_demo_t& demo, const demos::robot_track_t* runner, std::vector< link_t >& out ) {
			for( const partner_held_t& held : demo.m_held ) {
				if( held.m_from <= demo.m_run_start || held.m_path.empty( ) )
					continue;

				const std::int32_t brought = brought_at( demo, held );

				if( brought < 0 ) {
					dropper_link( demo, held, out );
					continue;
				}

				link_t link  = make_link( link_kind_t::object, brought, held.m_from );
				link.m_place = held.m_path.front( ).m_position;

				// it waits before its press for it: what is thrown to it is caught by that.
				finish_link( demo, link, press_act( demo, sdk::IN_USE, held.m_from ) );

				// it can still be on its way then, in the runner's hands or thrown.
				path_t     was{ };
				const bool comes = !held.m_coming.empty( ) && held.m_coming.front( ).m_tick <= link.m_block;

				if( comes && path_at( held.m_coming, link.m_block, was ) )
					link.m_near = apart( was.m_position, link.m_place ) + hull_half;

				link.m_near = std::max( link.m_near, match_reach );

				// it is brought once the runner lets go of it.
				const std::int32_t let_go = let_go_by( demo, held.m_entity, link.m_block );
				link.m_let_go             = let_go >= 0;

				if( link.m_let_go )
					link.m_made = let_go;

				if( runner )
					as_near( link, *runner, link.m_place, held.m_from );

				// one still on its way is taken as far along it as the run's was.
				if( comes && link.m_reach < 0.0f )
					link.m_lag = comes_for( held, link );

				out.push_back( link );
			}
		}
	}
}
