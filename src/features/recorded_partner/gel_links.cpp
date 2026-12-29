#include "link_build.h"

#include "maths.h"
#include "replay.h"
#include "server/portal_player.h"
#include "text.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

// the links of kind 11: a robot's moves that only gel makes, and the sprayer
// and portals that brought the gel there (docs/recorded_partner.md, "Links").
namespace p2sr::recorded_partner {
	namespace {
		// faster across than a robot walks (walk_speed): speed gel.
		constexpr float gel_speed{ 280.0f };
		constexpr int   speed_moments{ 6 };
		// a rise this much faster than before: bounce gel. a jump is 222.
		constexpr float        bounce_gain{ 150.0f };
		constexpr std::int32_t gel_look{ 5 };
		// a jump off bounce gel goes higher than a jump alone.
		constexpr float jump_cap{ 300.0f };
		// then it flies up under gravity (10 a tick) for so many moments or more, looked at for so long.
		constexpr float        least_fall{ 5.0f };
		constexpr float        most_fall{ 15.0f };
		constexpr int          flying_moments{ 2 };
		constexpr std::int32_t flight_ticks{ 8 };
		// moments further apart than this don't make a step of motion.
		constexpr std::int32_t gel_gap{ 4 };

		// -- what else moves a robot --

		bool robot_entity( std::int32_t entity ) noexcept {
			return entity == 1 || entity == 2;
		}

		// the hull at feet meets a trigger_catapult's or trigger_push's box.
		bool pushed( const demos::map_io_t& io, const vector_t& feet ) noexcept {
			for( const demos::map_io_entity_t& entity : io.m_entities ) {
				if( !entity.m_box )
					continue;

				const bool pushes = equal_without_case( entity.m_class_name, "trigger_catapult" ) ||
				                    equal_without_case( entity.m_class_name, "trigger_push" );

				if( pushes && meets( volume_of_box( entity.m_mins, entity.m_maxs ), feet ) )
					return true;
			}

			return false;
		}

		bool tripped( const demos::robot_track_t& track, std::int32_t from, std::int32_t to ) noexcept {
			return std::any_of( track.m_trips.begin( ), track.m_trips.end( ),
			                    [ & ]( std::int32_t tick ) { return tick >= from && tick <= to; } );
		}

		// it crouched or stood up in (from, to]: in the air that moves its feet.
		bool crouched( const demos::robot_track_t& track, std::int32_t from, std::int32_t to ) noexcept {
			for( std::size_t index = 1; index < track.m_moments.size( ); ++index ) {
				const demos::track_moment_t& now = track.m_moments[ index ];

				if( now.m_tick > from && now.m_tick <= to && now.m_ducked != track.m_moments[ index - 1 ].m_ducked )
					return true;
			}

			return false;
		}

		// -- a gel's moves --

		// the moment is one on speed gel: standing (not on a robot, no funnel), faster across than gel_speed and
		// not slower than the slowest of the last three of its row, which began at first (index: none yet).
		bool runs_fast( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track,
		                std::size_t index, std::size_t first ) noexcept {
			const std::int32_t was    = moments[ index - 1 ].m_tick;
			const std::int32_t now    = moments[ index ].m_tick;
			const std::int32_t ground = demos::ground_at( track, now );

			// does it stand on the world?
			if( demos::ground_at( track, was ) < 0 || ground < 0 || robot_entity( ground ) )
				return false;

			if( demos::funnel_at( track, now ) >= 0 )
				return false;

			// a guest's server runs 2 of its commands, then 4: one step's speed says little.
			float slowest = across( moment_velocity( moments, index - 1 ) );

			for( std::size_t at = index - 1; at > first && at + 2 >= index; --at )
				slowest = std::min( slowest, across( moment_velocity( moments, at - 1 ) ) );

			const float speed = across( moment_velocity( moments, index ) );

			return speed > gel_speed && speed + standing_speed >= slowest;
		}

		// after a rise at index it flies up, slower by gravity: a step up a ledge
		// rises for a moment too, but on the ground.
		bool flies_up( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track,
		               std::size_t index, float rise ) noexcept {
			const std::int32_t until  = moments[ index ].m_tick + flight_ticks;
			int                flying = 0;
			float              last   = rise;
			std::int32_t       tick   = moments[ index ].m_tick;

			for( std::size_t at = index + 1; at < moments.size( ) && moments[ at ].m_tick <= until; ++at ) {
				const float        speed = moment_velocity( moments, at ).m_z;
				const std::int32_t gap   = moments[ at ].m_tick - tick;

				if( gap <= 0 )
					continue;

				const float fall   = ( last - speed ) / static_cast< float >( gap );
				const bool  in_air = demos::ground_at( track, moments[ at ].m_tick ) < 0;

				// the moment after may still rise: velocities are from the
				// moments around, so a bounce between two shows in both.
				const bool still_rises = at == index + 1 && speed > last && in_air;

				if( !still_rises ) {
					if( !in_air || speed <= 0.0f )
						return false;

					if( fall < least_fall || fall > most_fall )
						return false;

					++flying;
				}

				last = speed;
				tick = moments[ at ].m_tick;
			}

			return flying >= flying_moments;
		}

		// the moment is the first after a bounce: a rise bounce_gain faster than before, then flying up, that
		// nothing else gave it.
		bool bounce( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track,
		             const demos::map_io_t& io, std::size_t index ) {
			const demos::demo_moment_t& before = moments[ index - 1 ];
			const demos::demo_moment_t& now    = moments[ index ];
			const float                 was    = moment_velocity( moments, index - 1 ).m_z;
			const float                 rise   = moment_velocity( moments, index ).m_z;

			if( was > standing_speed || rise <= bounce_gain )
				return false;

			// faster than the fastest of the last ticks, not only the last: a robot
			// standing up in the air drops its feet 18 units for one moment.
			float top = was;

			for( std::size_t at = index - 1; at-- > 0 && moments[ at ].m_tick >= now.m_tick - gel_look; )
				top = std::max( top, moment_velocity( moments, at ).m_z );

			if( rise - top < bounce_gain )
				return false;

			// crouching, nobody bounces off gel: the other robot's body threw it up.
			if( ( before.m_buttons & sdk::IN_DUCK ) != 0 )
				return false;

			// a jump of its own?
			bool jump = false;

			for( std::size_t at = index >= 3 ? index - 3 : 0; at <= index; ++at )
				jump |= ( ( moments[ at ].m_buttons | moments[ at ].m_buttons_seen ) & sdk::IN_JUMP ) != 0;

			if( jump && rise < jump_cap )
				return false;

			// a portal, a robot under it, or its own crouch?
			if( tripped( track, before.m_tick - 3, now.m_tick + 1 ) ||
			    robot_entity( demos::ground_at( track, before.m_tick ) ) )
				return false;

			if( crouched( track, moments[ index >= 2 ? index - 2 : 0 ].m_tick, now.m_tick + 1 ) )
				return false;

			// a funnel, or a trigger that pushes?
			if( demos::funnel_at( track, before.m_tick ) >= 0 || demos::funnel_at( track, now.m_tick ) >= 0 )
				return false;

			if( pushed( io, before.m_position ) || pushed( io, now.m_position ) )
				return false;

			return flies_up( moments, track, index, rise );
		}
	}

	// shortcut: a wall bounce (sideways) isn't found, no demo had one to measure; add a
	// rule when a chamber's partner waits on one.
	void gel_moves( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track,
	                const demos::map_io_t& io, std::int32_t from, std::vector< gel_move_t >& out ) {
		out.clear( );

		// the row of fast moments it is in, and where that began.
		int         running{ };
		std::size_t first{ };

		// one past the end, to end a row there.
		for( std::size_t index = 1; index <= moments.size( ); ++index ) {
			const bool step = index < moments.size( ) && moments[ index ].m_tick > from &&
			                  moments[ index ].m_tick - moments[ index - 1 ].m_tick <= gel_gap;
			const bool fast = step && runs_fast( moments, track, index, running > 0 ? first : index );

			if( fast ) {
				if( running == 0 )
					first = index;

				++running;
			}
			else {
				// a long enough row was speed gel.
				if( running >= speed_moments )
					out.push_back( { moments[ first ].m_tick, moments[ first ].m_position, sdk::speed_gel } );

				running = 0;
			}

			if( step && bounce( moments, track, io, index ) )
				out.push_back( { moments[ index ].m_tick, moments[ index - 1 ].m_position, sdk::bounce_gel } );
		}

		std::sort( out.begin( ), out.end( ),
		           []( const gel_move_t& left, const gel_move_t& right ) { return left.m_tick < right.m_tick; } );
	}

	// -- where the gel came from --

	namespace {
		bool sprays_gel( const demos::map_io_entity_t& entity ) noexcept {
			return equal_without_case( entity.m_class_name, "info_paint_sprayer" );
		}

		// a map sprayer of a name, any of them (a name may be on two) that test
		// holds for.
		template < typename test_t >
		bool any_sprayer( const demos::map_io_t& io, const char* name, test_t test ) {
			for( const demos::map_io_entity_t& entity : io.m_entities ) {
				if( sprays_gel( entity ) && equal_without_case( entity.m_target_name, name ) && test( entity ) )
					return true;
			}

			return false;
		}

		// a sprayer's gel: its PaintType, bounce when unset.
		std::int32_t sprayer_power( const demos::map_io_entity_t& sprayer ) noexcept {
			const std::string* type = demos::map_value( sprayer, "PaintType" );
			return type ? std::atoi( type->c_str( ) ) : sdk::bounce_gel;
		}

		// a place in a sprayer's stream: ahead of it, within gate_reach of the line it aims along. shortcut: a
		// straight line; blobs fall, so a portal far under the arc of a sprayer aimed across is missed. Follow the arc
		// when a map needs it.
		bool in_stream( const demos::map_io_entity_t& sprayer, const vector_t& place ) noexcept {
			// the way it aims.
			const std::string* angles = demos::map_value( sprayer, "angles" );
			char*              yaw_text{ };
			const float        pitch = angles ? std::strtof( angles->c_str( ), &yaw_text ) : 0.0f;
			const float        yaw   = angles ? std::strtof( yaw_text, nullptr ) : 0.0f;

			const vector_t aim{ std::cos( pitch * radians_per_degree ) * std::cos( yaw * radians_per_degree ),
			                    std::cos( pitch * radians_per_degree ) * std::sin( yaw * radians_per_degree ),
			                    -std::sin( pitch * radians_per_degree ) };

			// how far along that is the place?
			const vector_t& from  = sprayer.m_origin;
			const float     ahead = ( place.m_x - from.m_x ) * aim.m_x + ( place.m_y - from.m_y ) * aim.m_y +
			                    ( place.m_z - from.m_z ) * aim.m_z;

			return ahead > 0.0f && apart( place, offset_by( from, aim, ahead ) ) <= gate_reach;
		}

		// the runner's portal a sprayer's stream went in through while it ran, up to end:
		// the last of them; null for none.
		const demos::gate_t* stream_entry( const replay_demo_t& demo, const demos::map_io_t& io,
		                                   const demos::gate_t& source, std::int32_t end ) {
			const std::int32_t own = portal_owner( demo.m_robot );

			if( own == 0 )
				return nullptr;

			const demos::gate_t* entry = nullptr;

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != 3 - own )
					continue;

				// did it stand while the sprayer ran?
				if( gate.m_open >= end || ( gate.m_close >= 0 && gate.m_close <= source.m_open ) )
					continue;

				const auto aims_at = [ & ]( const demos::map_io_entity_t& sprayer ) {
					return in_stream( sprayer, gate.m_position );
				};

				if( any_sprayer( io, source.m_name, aims_at ) )
					entry = &gate;
			}

			return entry;
		}

		// a gel move's source: the last sprayer of its gel switched on before
		// it, and the runner's pair its stream went in through while it ran,
		// the one standing last before it ended or the move came.
		void gel_source( const replay_demo_t& demo, const demos::map_io_t& io, const gel_move_t& move, link_t& link ) {
			const auto its_gel = [ & ]( const demos::map_io_entity_t& sprayer ) {
				return sprayer_power( sprayer ) == move.m_power;
			};

			// the sprayer.
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind == demos::gate_kind_t::sprayer && gate.m_open < move.m_tick &&
				    any_sprayer( io, gate.m_name, its_gel ) )
					link.m_source = gate;
			}

			const demos::gate_t& source = link.m_source;

			if( !source.m_name[ 0 ] )
				return;

			link.m_made = source.m_open;

			// the portal its stream went into, up to its end or the move.
			const bool           stopped = source.m_close >= 0 && source.m_close <= move.m_tick;
			const std::int32_t   end     = stopped ? source.m_close : move.m_tick;
			const demos::gate_t* entry   = stream_entry( demo, io, source, end );

			if( !entry )
				return;

			// and the one it came out of, as the first stood last.
			const bool           closed = entry->m_close >= 0 && entry->m_close <= end;
			const std::int32_t   last   = ( closed ? entry->m_close : end ) - 1;
			const demos::gate_t* exit   = paired( demo.m_gates, *entry, last );

			if( !exit )
				return;

			link.m_gates[ 0 ] = *entry;
			link.m_gates[ 1 ] = *exit;
			link.m_made       = std::max( { source.m_open, entry->m_open, exit->m_open } );
		}

		// a link for this press, through this portal.
		bool link_for_press( const link_t& link, std::int32_t pressed, const demos::gate_t& portal ) noexcept {
			if( link.m_kind != link_kind_t::portal || link.m_used != pressed )
				return false;

			return link.m_gates[ 0 ].m_entity == portal.m_entity && link.m_gates[ 0 ].m_open == portal.m_open;
		}

		// 1: before the partner's own press of a button that switched a gel link's sprayer on, the stream's
		// portal the runner placed first, alone. the sprayer runs for a while only, so pressed before the
		// runner got that far, its gel misses the pair for good.
		void pressed_source( const replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t* runner,
		                     const link_t& gel, std::vector< link_t >& out ) {
			const demos::gate_t& source = gel.m_source;

			// one that never stops needs no wait. the recording's close is the map's timer that
			// stops it (2.5 s after Propulsion Retrieval's press, 1.3 s after Vault Entrance's).
			if( !gel.m_gates[ 1 ].m_name[ 0 ] || source.m_close < 0 )
				return;

			const bool                       entry_first = gel.m_gates[ 0 ].m_open <= gel.m_gates[ 1 ].m_open;
			const demos::gate_t&             first       = entry_first ? gel.m_gates[ 0 ] : gel.m_gates[ 1 ];
			const std::vector< std::size_t > sources     = behind( io, source );

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				const std::int32_t pressed = outcome.m_tick;

				// did this press switch it on?
				if( !partner_presses( outcome ) || pressed > source.m_open || pressed < source.m_open - settle_cap )
					continue;

				if( !leads_to( io, sources, outcome.m_name, outcome.m_position ) )
					continue;

				// one link for a press, however many moves its gel makes.
				const auto same = [ & ]( const link_t& link ) { return link_for_press( link, pressed, first ); };

				if( std::any_of( out.begin( ), out.end( ), same ) )
					continue;

				link_t link       = make_link( link_kind_t::portal, first.m_open, pressed );
				link.m_gates[ 0 ] = first;
				finish_link( demo, link, pressed );

				// when the recording's portal came after the block, an on-time runner would hold the partner up:
				// the runner on its path at the block minus half the time the stream outlasted the pair frees it
				// too. that late, the pair still stands while the sprayer runs.
				const std::int32_t           late  = ( source.m_close - gel.m_made ) / 2;
				const bool                   after = runner && link.m_block >= 0 && first.m_open > link.m_block;
				const demos::track_moment_t* there = after ? moment_at( runner->m_moments, link.m_block - late )
				                                           : nullptr;

				// their place, not how far they are from the portal: it is shot from
				// afar, and Propulsion Retrieval's orange walks away from it.
				if( there && there->m_tick > demo.m_run_start ) {
					link.m_place = there->m_position;
					link.m_reach = path_reach;
				}

				out.push_back( link );
			}
		}
	}

	// -- the links --

	void gel_links( const replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t& partner,
	                const demos::robot_track_t* runner, std::vector< link_t >& out ) {
		if( std::none_of( io.m_entities.begin( ), io.m_entities.end( ), &sprays_gel ) )
			return;

		std::vector< gel_move_t > moves;
		gel_moves( demo.m_moments, partner, io, demo.m_run_start, moves );

		for( const gel_move_t& move : moves ) {
			link_t link  = make_link( link_kind_t::gel, move.m_tick, move.m_tick );
			link.m_place = move.m_place;
			link.m_power = move.m_power;
			gel_source( demo, io, move, link );
			finish_link( demo, link, move.m_tick );
			out.push_back( link );

			// and before the partner's own press of its button.
			pressed_source( demo, io, runner, link, out );
		}
	}
}
