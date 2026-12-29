#include "replay.h"

#include "console.h"
#include "given_objects.h"
#include "live_read.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>

// an object the partner carries is lost, or another is to take its place (docs/recorded_partner.md, "A lost cube"):
// which carry it does again, and what it waits for before that.
namespace p2sr::recorded_partner {
	const partner_fall_t* fall_before( const replay_demo_t& demo, const partner_held_t& held ) noexcept {
		const partner_fall_t* last = nullptr;

		for( const partner_fall_t& fall : demo.m_falls ) {
			if( fall.m_entity == held.m_entity && !fall.m_path.empty( ) && fall.m_path.front( ).m_tick < held.m_from )
				last = &fall;
		}

		if( !last )
			return nullptr;

		// it was carried since.
		for( const partner_held_t& other : demo.m_held ) {
			if( other.m_entity == held.m_entity && other.m_from > last->m_path.front( ).m_tick && other.m_from < held.m_from )
				return nullptr;
		}

		return last;
	}

	namespace {
		// an object that isn't known as a carry's own does its work only this near where it ended: the button beside that
		// is another's.
		constexpr float same_place{ 48.0f };

		bool taken_between( const replay_demo_t& demo, std::int32_t entity, std::int32_t from, std::int32_t to ) noexcept {
			return std::any_of( demo.m_taken.begin( ), demo.m_taken.end( ), [ & ]( const demos::taken_t& taken ) {
				return taken.m_entity == entity && taken.m_tick > from && taken.m_tick <= to;
			} );
		}

		// the runner had it in the run before the partner took it, and the partner not since: they brought it.
		bool given_by_runner( const replay_demo_t& demo, const partner_held_t& held ) noexcept {
			std::int32_t before = -1;

			for( const partner_held_t& earlier : demo.m_held ) {
				if( earlier.m_entity == held.m_entity && earlier.m_from < held.m_from )
					before = std::max( before, earlier.m_from );
			}

			return taken_between( demo, held.m_entity, before, held.m_from - 1 );
		}

		// the last tick it can wait at for what a carry takes: before it presses for it, or before its flight comes.
		std::int32_t wait_before( const replay_demo_t& demo, const partner_held_t& held ) noexcept {
			std::int32_t         act = std::min( press_act( demo, sdk::IN_USE, held.m_from ), held.m_from - 1 );
			demos::demo_moment_t start{ };
			vector_t             velocity{ };

			if( !fall_before( demo, held ) && flight_start( demo, held, start, velocity ) )
				act = std::min( act, start.m_tick );

			for( std::int32_t tick = act - 1; tick >= demo.m_run_start; --tick ) {
				if( on_floor( demo, tick ) )
					return dead_at( demo, tick ) ? -1 : tick;
			}

			return -1;
		}

		// what is known of ours of an object of the run: one is there, or one was and is no more.
		struct known_t {
			bool m_there{ };
			bool m_gone{ };
		};

		void look_at( const replay_sources_t& sources, std::int32_t index, known_t& known ) {
			server_entity_t found{ };

			// not looked for yet.
			if( index == -2 )
				return;

			if( read_entity( sources, index, found ) && carriable( found.m_class ) )
				known.m_there = true;
			else
				known.m_gone = true;
		}

		// a template of the map makes objects of a name.
		bool makes( const demos::map_io_entity_t& entity, const char* name ) noexcept {
			return equal_without_case( entity.m_class_name, "point_template" ) &&
			       std::any_of( entity.m_values.begin( ), entity.m_values.end( ), [ & ]( const auto& value ) {
				       return starts_without_case( value.first.c_str( ), "Template" ) && equal_without_case( value.second, name );
			       } );
		}
	}

	void find_waits( replay_demo_t& demo ) noexcept {
		for( partner_held_t& held : demo.m_held )
			held.m_wait_at = held.m_path.empty( ) ? -1 : wait_before( demo, held );
	}

	void find_only_ones( const demos::map_io_t& io, std::vector< partner_held_t >& held ) noexcept {
		for( partner_held_t& one : held ) {
			const bool again = std::any_of( io.m_entities.begin( ), io.m_entities.end( ),
			                                [ & ]( const demos::map_io_entity_t& entity ) { return makes( entity, one.m_name ); } );

			// a template makes things by their names: one without is the map's own.
			one.m_only = !one.m_name[ 0 ] || !again;
		}
	}

	// -- whose it is --

	// what the runner had in hand last is theirs, until the partner takes it or it is gone.
	void Replay::watch_hands( ) {
		if( !recovers( ) )
			return;

		const char*        field = touch_field( thing_kind_t::object );
		const std::int32_t own   = handle_of( m_slot + 1, field );
		const std::int32_t taken = handle_of( 2 - m_slot, field );
		server_entity_t    found{ };

		for( std::int32_t& index : m_recovery.m_runners ) {
			const bool there = index >= 0 && read_entity( m_sources, index, found ) && carriable( found.m_class );

			if( !there || index == own )
				index = -1;
		}

		next_try_t& next = m_recovery.m_next;
		next.m_gone      = std::any_of( m_demo.m_uses.begin( ), m_demo.m_uses.end( ), [ & ]( const use_t& use ) {
            return use.m_touch.m_given && use.m_touch.m_made == next.m_given && given_lost( use.m_touch );
        } );

		if( taken < 0 || runner_had( taken ) )
			return;

		take_given( m_demo, m_watched, taken, next );

		// the newest first, the oldest goes.
		std::copy_backward( std::begin( m_recovery.m_runners ), std::end( m_recovery.m_runners ) - 1,
		                    std::end( m_recovery.m_runners ) );
		m_recovery.m_runners[ 0 ] = taken;
	}

	// what the partner's button dropped for the runner is no more, or they came too late to catch it.
	bool Replay::given_lost( const touch_t& touch ) const {
		const std::int32_t object = m_recovery.m_next.m_object;
		server_entity_t    found{ };

		if( !read_entity( m_sources, object, found ) || !carriable( found.m_class ) )
			return true;

		return !runner_had( object ) && not_caught( touch, whole_tick( ), found.m_position );
	}

	bool Replay::runner_had( std::int32_t index ) const noexcept {
		return index >= 0 && std::find( std::begin( m_recovery.m_runners ), std::end( m_recovery.m_runners ), index ) !=
		                         std::end( m_recovery.m_runners );
	}

	bool Replay::theirs( std::int32_t entity ) const {
		if( holds_ours( 1 - m_slot, entity ) || runner_had( known_object( entity ) ) )
			return true;

		return std::any_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
			return held.m_entity == entity && runner_had( held.m_had );
		} );
	}

	// one of ours that can be carried and is in nobody's hands.
	bool Replay::in_no_hands( std::int32_t index ) const {
		server_entity_t found{ };

		return index >= 0 && read_entity( m_sources, index, found ) && carriable( found.m_class ) && !holds( 0, index ) &&
		       !holds( 1, index );
	}

	// the nearest free one within reach of a place; -1 for none.
	std::int32_t Replay::free_near( const vector_t& place, float reach ) const {
		std::int32_t    nearest{ -1 };
		server_entity_t found{ };

		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( !read_entity( m_sources, index, found ) || !carriable( found.m_class ) )
				continue;

			const float away = apart( found.m_position, place );

			if( away > reach || !in_no_hands( index ) )
				continue;

			nearest = index;
			reach   = away;
		}

		return nearest;
	}

	// ours is what the partner's run had as an entity.
	bool Replay::known_as( std::int32_t index, std::int32_t entity ) const noexcept {
		const bool carried = std::any_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
			return held.m_entity == entity && ( held.m_ours == index || held.m_had == index );
		} );

		return carried || std::any_of( m_demo.m_drops.begin( ), m_demo.m_drops.end( ), [ & ]( const partner_drop_t& drop ) {
			       return drop.m_entity == entity && drop.m_ours == index;
		       } );
	}

	// the nearest free one where a carry ended: the carry's own, or one that lies in its very place. none that is known
	// as another object of the run's.
	std::int32_t Replay::laid_near( const partner_held_t& held, const vector_t& place ) const {
		std::int32_t    nearest{ -1 };
		float           nearest_away{ match_reach };
		server_entity_t found{ };

		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( !read_entity( m_sources, index, found ) || !carriable( found.m_class ) || !in_no_hands( index ) )
				continue;

			const bool  own  = index == held.m_entity || known_as( index, held.m_entity );
			const float away = apart( found.m_position, place );

			if( away > nearest_away || ( !own && away > same_place ) )
				continue;

			const bool anothers = std::any_of(
			    m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& other ) {
				    return other.m_entity != held.m_entity && known_as( index, other.m_entity );
			    } );

			if( anothers && !known_as( index, held.m_entity ) )
				continue;

			nearest      = index;
			nearest_away = away;
		}

		return nearest;
	}

	// what the runner brought for a carry, as the run's did, and put down not quite where that did; -1 for none.
	std::int32_t Replay::brought( const partner_held_t& held ) const {
		std::int32_t    nearest{ -1 };
		float           nearest_away{ own_reach };
		server_entity_t found{ };

		if( !recovers( ) || !given_by_runner( m_demo, held ) )
			return -1;

		for( const std::int32_t index : m_recovery.m_runners ) {
			if( !in_no_hands( index ) || !read_entity( m_sources, index, found ) )
				continue;

			const float away = apart( found.m_position, held.m_path.front( ).m_position );

			if( away > nearest_away )
				continue;

			nearest      = index;
			nearest_away = away;
		}

		return nearest;
	}

	// -- it is gone --

	// ours of what a carry took is no more, seen at a tick of it or of its way once dropped. one the run itself had no
	// longer than this, or the runner has, isn't lost. one the map makes no other of is, for good: it goes on without it.
	void Replay::lose( const partner_held_t& held, std::int32_t tick ) {
		if( !recovers( ) || held.m_done || held.m_only || theirs( held.m_entity ) )
			return;

		const partner_drop_t* drop = drop_of( m_demo, held );
		const std::int32_t    ends = drop ? drop->m_to : held.m_to;

		if( ends - tick <= lost_ticks )
			return;

		const auto     index = static_cast< std::int32_t >( &held - m_demo.m_held.data( ) );
		lost_object_t& lost  = m_recovery.m_lost;

		// the first one is gone back for, and the others come again with it.
		if( lost.m_held >= 0 && lost.m_held <= index )
			return;

		lost = { index, m_last_tick };
		console_detail( "[p2sr] %s: the object it picks up at run tick %d (the run's entity %d) is lost at track tick %d "
		                "(server tick %d)\n",
		                m_name, held.m_from, held.m_entity, tick, m_last_tick );
	}

	// it was found in our game before: its relay is set up, it was in its hands, or on the flight it catches it on.
	bool Replay::had_object( const partner_held_t& held ) const noexcept {
		return held.m_ours >= 0 || held.m_had >= 0 ||
		       std::find( m_relayed.begin( ), m_relayed.end( ), held.m_entity ) != m_relayed.end( );
	}

	// the indices of what is gone are forgotten: another entity may have them by now, and the next one is another's. its
	// relay is set up on that anew.
	void Replay::forget_gone( ) {
		for( const partner_held_t& carried : m_demo.m_held ) {
			known_t known{ };

			for( const partner_held_t& held : m_demo.m_held ) {
				if( held.m_entity != carried.m_entity )
					continue;

				look_at( m_sources, held.m_ours, known );
				look_at( m_sources, held.m_had < 0 ? -2 : held.m_had, known );
			}

			for( const partner_drop_t& drop : m_demo.m_drops ) {
				if( drop.m_entity == carried.m_entity )
					look_at( m_sources, drop.m_ours, known );
			}

			if( known.m_gone && !known.m_there )
				forget_object( carried.m_entity );
		}
	}

	void Replay::forget_object( std::int32_t entity ) {
		for( partner_held_t& held : m_demo.m_held ) {
			if( held.m_entity == entity ) {
				held.m_ours = -2;
				held.m_had  = -1;
			}
		}

		for( partner_drop_t& drop : m_demo.m_drops ) {
			if( drop.m_entity == entity )
				drop.m_ours = -2;
		}

		m_relayed.erase( std::remove( m_relayed.begin( ), m_relayed.end( ), entity ), m_relayed.end( ) );
	}

	// -- the next one --

	// the fall one of ours is on is that of what it is about to take a second time.
	bool Replay::awaited( const partner_fall_t& fall ) const noexcept {
		return std::any_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
			return held.m_entity == fall.m_entity && takes_again( held ) && fall_before( m_demo, held ) == &fall;
		} );
	}

	bool Replay::takes_again( const partner_held_t& held ) const noexcept {
		return recovers( ) && !held.m_done && redoing( held.m_from ) && whole_tick( ) < held.m_from;
	}

	// one of ours came onto the run's fall of it: that is the next one, while none is known.
	void Replay::know_next( const partner_fall_t& fall ) noexcept {
		if( !awaited( fall ) )
			return;

		for( partner_held_t& held : m_demo.m_held ) {
			if( held.m_entity == fall.m_entity && held.m_had < 0 )
				held.m_had = fall.m_ours;
		}
	}

	// is there something for it to take? up to then it stands, on the last floor before that. the one it is stays known.
	bool Replay::awaits_object( std::int32_t tick ) {
		for( partner_held_t& held : m_demo.m_held ) {
			if( held.m_wait_at != tick || held.m_done )
				continue;

			if( !redoing( held.m_from ) ) {
				if( !lies_there( held ) && !gone_for_good( held ) )
					return true;

				// what lies in its place comes first.
				const bool         near  = free_near( held.m_path.front( ).m_position, match_reach ) >= 0;
				const std::int32_t given = near ? -1 : brought( held );

				if( given >= 0 )
					held.m_ours = given;

				continue;
			}

			// what the runner holds isn't waited for.
			if( holds_ours( m_slot, held.m_entity ) || holds_ours( 1 - m_slot, held.m_entity ) || carry_done( held ) )
				continue;

			const std::int32_t next = next_object( held );

			if( next >= 0 )
				held.m_ours = next;
			else if( !gone_for_good( held ) )
				return true;
		}

		return false;
	}

	// the map had only this one, which has the same index in every game, and ours is no more: nothing brings it.
	bool Replay::gone_for_good( const partner_held_t& held ) const {
		server_entity_t found{ };
		const bool      there = read_entity( m_sources, held.m_entity, found ) && carriable( found.m_class ) &&
		                   equal_without_case( found.m_name ? found.m_name : "", held.m_name );

		return held.m_only && !there;
	}

	// the first time: what lay there in the run does in our game, and the runner doesn't still have it. one that was still
	// on its way in the run, or that they moved elsewhere, isn't asked for.
	bool Replay::lies_there( const partner_held_t& held ) const {
		const bool lay = !held.m_guessed && held.m_moved >= 0 && held.m_moved <= held.m_wait_at;

		if( !lay || !m_sources.m_entity )
			return true;

		const std::int32_t index = match_entity( held.m_entity, held.m_path.front( ).m_position, m_sources.m_entity,
		                                         m_sources.m_context );

		if( index >= 0 )
			return !holds( 1 - m_slot, index );

		// one they bring in the run is waited for, unless it is where the partner takes it already.
		if( given_by_runner( m_demo, held ) )
			return brought( held ) >= 0 || rests_after( held, held );

		return theirs( held.m_entity ) || runner_had( held.m_entity );
	}

	// ours for a carry it does again; -1 while there is none.
	std::int32_t Replay::next_object( const partner_held_t& held ) const {
		// one lies where the run took it, whoever brought it, or comes by there on its way down.
		const partner_fall_t* fall = fall_before( m_demo, held );
		const std::int32_t    near = free_near( held.m_path.front( ).m_position, match_reach );

		if( near >= 0 && ( !fall || near != fall->m_ours ) )
			return near;

		// one falls as the run's did: in step with it.
		if( fall && fall->m_ours >= 0 )
			return fall->m_at >= held.m_wait_at ? fall->m_ours : -1;

		// the runner put it down nearby.
		const std::int32_t given = brought( held );

		if( given >= 0 )
			return given;

		// the one it had lies elsewhere, where nobody but itself or its fall left it: it is put there for it.
		if( in_no_hands( held.m_had ) && !runner_had( held.m_had ) )
			return held.m_had;

		// one it catches is put on the run's flight.
		demos::demo_moment_t start{ };
		vector_t             velocity{ };
		float                away{ };

		if( fall || !flight_start( m_demo, held, start, velocity ) )
			return -1;

		return nearest_named( held.m_name, start.m_position, away );
	}

	// -- which carry it does again --

	std::int32_t first_carry( const replay_demo_t& demo, std::int32_t index, std::int32_t from ) noexcept {
		for( std::int32_t before = index - 1; before >= 0; --before ) {
			const partner_held_t& earlier = demo.m_held[ static_cast< std::size_t >( before ) ];
			const partner_held_t& later   = demo.m_held[ static_cast< std::size_t >( index ) ];

			if( earlier.m_entity != later.m_entity )
				continue;

			const partner_drop_t* drop = drop_of( demo, earlier );
			const bool            kept = drop && earlier.m_from >= from && !later.m_path.empty( ) &&
			                  !taken_between( demo, later.m_entity, earlier.m_from, later.m_from );

			if( !kept || apart( drop->m_path.back( ).m_position, later.m_path.front( ).m_position ) > match_reach )
				break;

			index = before;
		}

		return index;
	}

	redo_t redo_carry( const partner_held_t& held ) noexcept {
		const std::int32_t lead = held.m_from - use_lead;

		return { held.m_from, held.m_from, held.m_wait_at >= 0 ? std::min( held.m_wait_at, lead ) : lead };
	}

	// what is lost has been for long enough. false when there is nothing to do about it now.
	bool Replay::lost_work( std::int32_t server_tick, redo_t& redo ) {
		lost_object_t& lost = m_recovery.m_lost;

		if( lost.m_held < 0 )
			return false;

		if( lost.m_since < 0 )
			lost.m_since = server_tick;

		const std::int32_t gone_for = server_tick - lost.m_since + 1;

		if( gone_for < lost_ticks )
			return false;

		const partner_held_t& held = m_demo.m_held[ static_cast< std::size_t >( lost.m_held ) ];

		// the runner has the next one, or it is where the run's carry took it.
		if( carry_done( held ) ) {
			lost = { };
			return false;
		}

		const std::int32_t first = first_carry( m_demo, lost.m_held, first_floor( m_demo, whole_tick( ) ) );
		redo                     = redo_carry( m_demo.m_held[ static_cast< std::size_t >( first ) ] );

		return true;
	}
}
