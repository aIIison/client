#include "compare.h"

#include "demo_files/demo_carried.h"
#include "demos/demos.h"
#include "vector_maths.h"

#include <algorithm>
#include <cstdio>
#include <string>

using namespace p2sr;

namespace {
	using partner_check::change_t;

	// how far from a button its presser is at most, in units. a map's other animated props count as buttons in a
	// track, and move while the robot is nowhere near them.
	constexpr float press_reach{ 128.0f };

	bool within_reach( const demos::robot_track_t& track, const demos::press_change_t& press ) {
		for( const demos::track_moment_t& moment : track.m_moments ) {
			if( moment.m_tick >= press.m_tick )
				return apart( moment.m_position, press.m_position ) <= press_reach;
		}

		return false;
	}

	void add_presses( const demos::robot_track_t& track, std::vector< change_t >& changes ) {
		// the buttons it pressed and didn't let go of yet: their release counts, however far it went.
		std::vector< std::int32_t > held;

		for( const demos::press_change_t& press : track.m_presses ) {
			const auto found = std::find( held.begin( ), held.end( ), press.m_entity );

			if( press.m_down ? !within_reach( track, press ) : found == held.end( ) )
				continue;

			if( press.m_down )
				held.push_back( press.m_entity );
			else
				held.erase( found );

			changes.push_back( { press.m_tick, press.m_name[ 0 ] ? press.m_name : "a button", press.m_position,
			                     press.m_down } );
		}
	}

	// a pickup, and its end when it was let go.
	template < typename object_t >
	void add_object( const object_t& object, std::int32_t picked, std::vector< change_t >& changes ) {
		const std::string name = object.m_name[ 0 ] ? object.m_name : object.m_class;

		changes.push_back( { picked, name, { }, true } );

		if( object.m_dropped >= 0 )
			changes.push_back( { object.m_dropped, name, { }, false } );
	}

	// what the demo's own player held, and what the other one did.
	void read_held( const std::string& bytes, std::vector< change_t >& own, std::vector< change_t >& others ) {
		std::vector< demos::carried_t > carried;
		std::vector< demos::taken_t >   taken;
		demos::read_carried( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), carried, &taken );

		for( const demos::carried_t& object : carried )
			add_object( object, object.m_picked, own );

		for( const demos::taken_t& object : taken )
			add_object( object, object.m_tick, others );
	}

	bool read_track( const std::string& bytes, robot_t robot, demos::robot_track_t& track ) {
		demos::read_robot_track( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), robot, track );
		return !track.m_moments.empty( );
	}

	robot_t recorder( const std::string& bytes ) {
		return demos::recording_robot( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ) ).m_robot;
	}

	void print( const partner_check::difference_t& one ) {
		using partner_check::kind_t;

		if( one.m_kind == kind_t::off )
			std::printf( "off its run: session ticks %d to %d (run tick %d), up to %.0f units\n", one.m_first,
			             one.m_last, one.m_run_tick, static_cast< double >( one.m_off ) );
		else if( one.m_kind == kind_t::crouch )
			std::printf( "crouched in the air, its run didn't: session ticks %d to %d (run tick %d)\n", one.m_first,
			             one.m_last, one.m_run_tick );
		else if( one.m_kind == kind_t::missing )
			std::printf( "run tick %d: %s\n", one.m_run_tick, one.m_text.c_str( ) );
		else
			std::printf( "session tick %d (run tick %d): %s\n", one.m_first, one.m_run_tick, one.m_text.c_str( ) );
	}
}

// partner_check <session.dem> <the partner's run.dem>: reads both and prints where they differ. exits 0 when nothing
// does, 1 when something does, 2 when they can't be compared.
int main( int argc, char** argv ) {
	std::string session_bytes;
	std::string run_bytes;

	if( argc != 3 || !demos::read_demo( argv[ 1 ], session_bytes ) || !demos::read_demo( argv[ 2 ], run_bytes ) ) {
		std::fprintf( stderr, "usage: partner_check <session.dem> <the partner's run.dem>\n" );
		return 2;
	}

	const robot_t player = recorder( session_bytes );
	const robot_t robot  = player == robot_t::blue ? robot_t::orange : robot_t::blue;

	partner_check::session_t session;
	partner_check::run_t     run;
	demos::robot_track_t     player_track;

	if( player == robot_t::none || !read_track( session_bytes, robot, session.m_partner ) ||
	    !read_track( run_bytes, robot, run.m_partner ) ) {
		std::fprintf( stderr, "partner_check: no coop partner's track in both demos\n" );
		return 2;
	}

	read_track( session_bytes, player, player_track );
	add_presses( player_track, session.m_player_changes );
	add_presses( session.m_partner, session.m_partner_changes );
	add_presses( run.m_partner, run.m_partner_changes );
	read_held( session_bytes, session.m_player_changes, session.m_partner_changes );

	// the run's demo may be either robot's.
	std::vector< change_t > other_robot;

	if( recorder( run_bytes ) == robot )
		read_held( run_bytes, run.m_partner_changes, other_robot );
	else
		read_held( run_bytes, other_robot, run.m_partner_changes );

	const auto differences = partner_check::compare( session, run );

	std::printf( "partner: %s, %zu moments in the session, %zu in its run\n", robot_name( robot ),
	             session.m_partner.m_moments.size( ), run.m_partner.m_moments.size( ) );

	if( session.m_partner.m_grounds.empty( ) )
		std::printf( "the session demo has no ground of the partner: every crouch counts as one in the air\n" );

	for( const auto& one : differences )
		print( one );

	std::printf( "%zu differences\n", differences.size( ) );
	return differences.empty( ) ? 0 : 1;
}
