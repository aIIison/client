#pragma once

// the run the tests of the partner's ties share.

#include "demo_files/demo_carriers.h"
#include "demo_files/demo_robot_track.h"
#include "demo_files/map_io.h"
#include "recorded_partner/partner_body.h"
#include "recorded_partner/partner_links.h"
#include "recorded_partner/partner_relations.h"
#include "test_partner_run.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	using demos::gate_kind_t;
	using demos::robot_track_t;
	using recorded_partner::build_body;
	using recorded_partner::build_relations;
	using recorded_partner::partner_drop_t;
	using recorded_partner::partner_held_t;
	using recorded_partner::replay_demo_t;
	using recorded_partner::thing_kind_name;
	using recorded_partner::thing_kind_t;
	using recorded_partner::tie_kind_name;
	using recorded_partner::tie_kind_t;
	using recorded_partner::tie_t;
	using recorded_partner::touch_t;
	using recorded_partner::trip;
	using recorded_partner::untied_t;
	using recorded_partner::use_t;

	inline void print( std::string& out, const char* format, ... ) {
		char    text[ 512 ];
		va_list arguments;
		va_start( arguments, format );
		std::vsnprintf( text, sizeof( text ), format, arguments );
		va_end( arguments );
		out += text;
	}

	// a touch in one line.
	inline std::string describe( const touch_t& touch ) {
		std::string out;
		print( out, "%s%s k %d..%d made %d e %d", thing_kind_name( touch.m_kind ), touch.m_hit ? " hit" : "",
		       touch.m_first, touch.m_last, touch.m_made, touch.m_end );

		if( touch.m_kind == thing_kind_t::portals || touch.m_kind == thing_kind_t::bridge ||
		    touch.m_kind == thing_kind_t::funnel )
			print( out, " (%s of %d, %s of %d)", touch.m_gates[ 0 ].m_name, touch.m_gates[ 0 ].m_open,
			       touch.m_gates[ 1 ].m_name, touch.m_gates[ 1 ].m_open );
		else if( touch.m_kind == thing_kind_t::gate )
			print( out, " (%s)", touch.m_gates[ 0 ].m_name );
		else if( touch.m_kind == thing_kind_t::object )
			print( out, " (entity %d)", touch.m_entity );

		return out;
	}

	// ---- building a run ---------------------------------------------------------------

	inline constexpr std::int32_t runner_entity{ 1 };
	inline constexpr std::int32_t partner_entity{ 2 };
	inline constexpr std::int32_t exit_entity{ 62 };  // the partner's portal its bridge comes out of
	inline constexpr std::int32_t ball_entity{ 70 };
	inline constexpr vector_t     entry_place{ 1000.0f, 0.0f, 0.0f };
	inline constexpr vector_t     exit_place{ 2000.0f, 0.0f, 0.0f };

	// orange plays the partner (its portals are player 2's), blue the
	// runner; both stand on the world until told otherwise.
	struct tie_run_t {
		replay_demo_t           m_demo;
		robot_track_t           m_partner;
		robot_track_t           m_runner;
		demos::map_io_t         m_io;
		std::vector< untied_t > m_untied;

		tie_run_t( ) {
			m_demo.m_robot     = robot_t::orange;
			m_demo.m_run_start = 0;
			m_partner.m_robot  = robot_t::orange;
			m_runner.m_robot   = robot_t::blue;
			m_partner.m_grounds.push_back( { 0, 0 } );
			m_runner.m_grounds.push_back( { 0, 0 } );
		}

		// a robot from its last moment on to a place it is at on a tick, a
		// moment a tick; its first is at 0, there already.
		void moves( robot_track_t& track, std::int32_t last, const vector_t& to ) {
			const std::int32_t first = track.m_moments.empty( ) ? 0 : track.m_moments.back( ).m_tick;
			const vector_t     from  = track.m_moments.empty( ) ? to : track.m_moments.back( ).m_position;

			for( std::int32_t tick = track.m_moments.empty( ) ? 0 : first + 1; tick <= last; ++tick ) {
				const float part =
				    last > first ? static_cast< float >( tick - first ) / static_cast< float >( last - first ) : 1.0f;
				track.m_moments.push_back(
				    { tick,
				      { from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + ( to.m_y - from.m_y ) * part,
				        from.m_z + ( to.m_z - from.m_z ) * part },
				      { },
				      false } );
			}
		}

		void runner( std::int32_t last, const vector_t& to ) {
			moves( m_runner, last, to );
		}

		void partner( std::int32_t last, const vector_t& to ) {
			moves( m_partner, last, to );
		}

		// a robot through a portal: at a place from one tick to the next.
		void trip( robot_track_t& track, const vector_t& to ) {
			moves( track, track.m_moments.back( ).m_tick + 1, to );
		}

		// off the ground from its first tick there to the tick it lands on:
		// the packet after each shows it.
		void flies( robot_track_t& track, std::int32_t from, std::int32_t landing ) {
			track.m_grounds.push_back( { from + 1, -1 } );
			track.m_grounds.push_back( { landing + 1, 0 } );
		}

		// the partner's portals: the first up from tick 10, the second as
		// given. the shots are outcome_early before what they changed.
		void pair( std::int32_t open, std::int32_t close ) {
			m_demo.m_gates.push_back(
			    gate( "orange portal 1", gate_kind_t::portal, 10, -1, entry_place, partner_entity ) );
			m_demo.m_gates.push_back(
			    gate( "orange portal 2", gate_kind_t::portal, open, close, exit_place, partner_entity ) );
			m_demo.m_gates.back( ).m_entity = exit_entity;

			for( std::size_t index = 0; index < 2; ++index )
				m_demo.m_gates[ index ].m_portal = static_cast< std::int32_t >( index ) + 1;
		}

		// the bridge out of its second portal: 1000 long, flat, at a height.
		void bridge( std::int32_t from, std::int32_t until, float height ) {
			m_demo.m_bridges.push_back(
			    { from, until, 50, exit_entity, { -32.0f, -500.0f, height }, { 32.0f, 500.0f, height } } );
		}

		void carried( demos::carrier_kind_t kind, std::int32_t from, std::int32_t until ) {
			m_demo.m_carriers.push_back( { from, until, runner_entity, kind, 50, 30, exit_entity } );
		}

		// a ball the partner held, let go of at a tick, that came to rest at
		// another; the runner took it.
		void ball( std::int32_t picked, std::int32_t dropped, std::int32_t rest, std::int32_t taken ) {
			partner_held_t held{ };
			held.m_entity = ball_entity;
			held.m_from   = picked;
			held.m_to     = dropped;
			m_demo.m_held.push_back( held );
			partner_drop_t drop{ };
			drop.m_entity = ball_entity;
			drop.m_from   = dropped;
			drop.m_to     = rest;
			drop.m_path   = { { dropped, { }, { }, { }, 0u, 0u, dropped }, { rest, { }, { }, { }, 0u, 0u, rest } };
			m_demo.m_drops.push_back( drop );
			demos::taken_t by_runner{ };
			by_runner.m_entity = ball_entity;
			by_runner.m_tick   = taken;
			m_demo.m_taken.push_back( by_runner );
		}

		void build( ) {
			for( const demos::track_moment_t& one : m_partner.m_moments )
				m_demo.m_moments.push_back( { one.m_tick, one.m_position, { }, one.m_angles, 0u, 0u, one.m_tick } );

			m_demo.m_last_server = m_demo.m_moments.back( ).m_tick;
			build_body( m_demo, m_partner, &m_runner );
			build_relations( m_demo, &m_io, m_runner, m_partner, &m_untied );
		}

		const tie_t* tie( tie_kind_t kind ) const noexcept {
			for( const tie_t& one : m_demo.m_ties ) {
				if( one.m_kind == kind )
					return &one;
			}

			return nullptr;
		}

		// the one touch of the run, tied or not; null for none.
		const touch_t* touched( ) const noexcept {
			if( !m_demo.m_ties.empty( ) )
				return &m_demo.m_ties.front( ).m_touch;

			return m_untied.empty( ) ? nullptr : &m_untied.front( ).m_touch;
		}

		bool touched( thing_kind_t kind, bool hit, std::int32_t first, std::int32_t last ) const noexcept {
			const touch_t* one = touched( );
			return one && one->m_kind == kind && one->m_hit == hit && one->m_first == first && one->m_last == last;
		}

		void print( const char* what ) const {
			std::printf( "    %s: %zu ties, %zu untied\n", what, m_demo.m_ties.size( ), m_untied.size( ) );

			for( const tie_t& one : m_demo.m_ties )
				std::printf( "      %s %s: b %d end %d a_R %d uses %d\n", tie_kind_name( one.m_kind ),
				             describe( one.m_touch ).c_str( ), one.m_block, one.m_end, one.m_takeoff, one.m_uses );

			for( const untied_t& one : m_untied )
				std::printf( "      no tie %s: %s\n", describe( one.m_touch ).c_str( ), one.m_why );
		}
	};

	// ---- the touch table --------------------------------------------------------------------

	// the runner walks to the entry by 49 and is out of the exit at 50.
	inline tie_run_t trip_run( std::int32_t open, std::int32_t close ) {
		tie_run_t run;
		run.runner( 0, { 800.0f, 0.0f, 0.0f } );
		run.runner( 49, { 980.0f, 0.0f, 0.0f } );
		run.trip( run.m_runner, { 2020.0f, 0.0f, 0.0f } );
		run.runner( 200, { 2200.0f, 0.0f, 0.0f } );
		run.partner( 200, { 0.0f, 600.0f, 0.0f } );
		run.pair( open, close );

		return run;
	}

	// the runner takes off after 30 and is caught by a portal shot at 44
	// (up at 50) as it falls to the wall at 69.
	inline tie_run_t catch_run( ) {
		tie_run_t run;
		run.partner( 200, { 0.0f, 600.0f, 0.0f } );
		run.runner( 0, { 700.0f, 0.0f, 0.0f } );
		run.runner( 30, { 850.0f, 0.0f, 0.0f } );
		run.runner( 50, { 920.0f, 0.0f, 100.0f } );
		run.runner( 69, { 980.0f, 0.0f, 20.0f } );
		run.trip( run.m_runner, { 2020.0f, 0.0f, 20.0f } );
		run.runner( 90, { 2200.0f, 0.0f, 0.0f } );
		run.runner( 200, { 2200.0f, 0.0f, 0.0f } );
		run.flies( run.m_runner, 31, 90 );
		run.pair( 50, -1 );

		return run;
	}
}
