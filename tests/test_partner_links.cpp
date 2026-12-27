#include "demo_files/demo_robot_track.h"
#include "demos/demos.h"
#include "files.h"
#include "recorded_partner/partner_links.h"
#include "recorded_partner/replay.h"
#include "server/portal_player.h"
#include "test_partner_run.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "user_data.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

// a partner track's links (docs/recorded_partner.md, "Links"):
// each kind's rule on demos built here, then the world record demos.
namespace p2sr::tests {
	namespace {
		using demos::gate_kind_t;
		using demos::gate_t;
		using recorded_partner::apart;
		using recorded_partner::block_tick;
		using recorded_partner::build_links;
		using recorded_partner::build_relations;
		using recorded_partner::gel_move_t;
		using recorded_partner::gel_moves;
		using recorded_partner::grounded;
		using recorded_partner::link_kind_name;
		using recorded_partner::link_kind_t;
		using recorded_partner::link_side_name;
		using recorded_partner::link_side_t;
		using recorded_partner::link_t;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::outcome_late;
		using recorded_partner::partner_held_t;
		using recorded_partner::path_reach;
		using recorded_partner::read_replay;
		using recorded_partner::replay_demo_t;
		using recorded_partner::settle_cap;
		using recorded_partner::standing_tick;
		using recorded_partner::thing_kind_t;
		using recorded_partner::tie_kind_t;
		using recorded_partner::tie_t;
		using sdk::bounce_gel;
		using sdk::speed_gel;

		// ---- building a run ---------------------------------------------------------

		// orange plays the partner (its portals are player 2's), blue the runner.
		replay_demo_t partner_demo( ) {
			replay_demo_t demo;
			demo.m_robot     = robot_t::orange;
			demo.m_run_start = 0;

			return demo;
		}

		demos::robot_track_t runner_track( ) {
			demos::robot_track_t track;
			track.m_robot = robot_t::blue;

			return track;
		}

		// one moment a tick from first to last, from one place to another.
		void walk( replay_demo_t& demo, std::int32_t first, std::int32_t last, const vector_t& from,
		           const vector_t& to ) {
			for( std::int32_t tick = first; tick <= last; ++tick ) {
				const float part =
				    last > first ? static_cast< float >( tick - first ) / static_cast< float >( last - first ) : 0.0f;
				const vector_t at{ from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + ( to.m_y - from.m_y ) * part,
				                   from.m_z + ( to.m_z - from.m_z ) * part };
				demo.m_moments.push_back( { tick, at, { }, { }, 0u, 0u, tick } );
			}
		}

		void walk( demos::robot_track_t& track, std::int32_t first, std::int32_t last, const vector_t& from,
		           const vector_t& to ) {
			for( std::int32_t tick = first; tick <= last; ++tick ) {
				const float part =
				    last > first ? static_cast< float >( tick - first ) / static_cast< float >( last - first ) : 0.0f;
				track.m_moments.push_back(
				    { tick,
				      { from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + ( to.m_y - from.m_y ) * part,
				        from.m_z + ( to.m_z - from.m_z ) * part },
				      { },
				      false } );
			}
		}

		std::size_t count( const replay_demo_t& demo, link_kind_t kind, link_side_t side ) {
			return static_cast< std::size_t >(
			    std::count_if( demo.m_links.begin( ), demo.m_links.end( ),
			                   [ & ]( const link_t& link ) { return link.m_kind == kind && link.m_side == side; } ) );
		}

		const link_t* find_link( const replay_demo_t& demo, link_kind_t kind, link_side_t side ) {
			for( const link_t& link : demo.m_links ) {
				if( link.m_kind == kind && link.m_side == side )
					return &link;
			}

			return nullptr;
		}

		void print_links( const char* what, const replay_demo_t& demo ) {
			std::printf( "    %s (%s, run start %d):\n", what, demo.m_map, demo.m_run_start );

			for( const link_t& link : demo.m_links ) {
				std::printf( "      %s %s p %d c/k %d b %d loiter %d lag %d", link_kind_name( link.m_kind ),
				             link_side_name( link.m_side ), link.m_made, link.m_used, link.m_block, link.m_loiter,
				             link.m_lag );

				if( link.m_kind == link_kind_t::portal )
					std::printf( " %s (%d) -> %s (%d)", link.m_gates[ 0 ].m_name, link.m_gates[ 0 ].m_open,
					             link.m_gates[ 1 ].m_name, link.m_gates[ 1 ].m_open );
				else if( link.m_kind == link_kind_t::gate )
					std::printf( " %s %s", demos::gate_kind_name( link.m_gates[ 0 ].m_kind ),
					             link.m_gates[ 0 ].m_name );
				else if( link.m_kind == link_kind_t::press )
					std::printf( " %s", link.m_target );

				std::printf( "\n" );
			}
		}

		// ---- the rules ------------------------------------------------------------------

		bool test_grounded( ) {
			// running along the floor.
			replay_demo_t standing = partner_demo( );
			walk( standing, 0, 10, { }, { 100.0f, 0.0f, 0.0f } );

			// a bunny hop: falling, then rising again between two moments.
			replay_demo_t hop = partner_demo( );

			for( const float z : { 40.0f, 20.0f, 8.0f, 12.0f, 40.0f } )
				hop.m_moments.push_back(
				    { static_cast< std::int32_t >( hop.m_moments.size( ) ), { 0.0f, 0.0f, z }, { }, { }, 0u, 0u, 0 } );

			// going up.
			replay_demo_t air = partner_demo( );

			for( const float z : { 0.0f, 50.0f, 90.0f, 120.0f } )
				air.m_moments.push_back(
				    { static_cast< std::int32_t >( air.m_moments.size( ) ), { 0.0f, 0.0f, z }, { }, { }, 0u, 0u, 0 } );

			// only the first two are on the ground.
			const bool stands = grounded( standing, 5 );
			const bool lands  = grounded( hop, 3 ) && !grounded( hop, 2 );
			const bool flies  = !grounded( air, 2 );

			// the top of a jump goes neither up nor down: the demo knows better.
			standing.m_on_ground.assign( 11, true );
			standing.m_on_ground[ 5 ] = false;

			const bool top = !grounded( standing, 5 ) && block_tick( standing, 6 ) == 4 &&
			                 standing_tick( standing, 0, 5 ) == 4;
			if( !( stands && lands && flies && top ) )
				std::printf( "    grounded: stands %d lands %d flies %d top %d\n", stands, lands, flies, top );

			return stands && lands && flies && top;
		}

		// stands from 0 to 147 (148 already rises), jumps from 149 to 170,
		// stands again after.
		replay_demo_t jumping_demo( ) {
			replay_demo_t demo = partner_demo( );
			walk( demo, 0, 148, { }, { 148.0f, 0.0f, 0.0f } );

			for( std::int32_t tick = 149; tick <= 170; ++tick ) {
				const float up = static_cast< float >( ( tick - 148 ) * ( 171 - tick ) );
				demo.m_moments.push_back(
				    { tick, { static_cast< float >( tick ), 0.0f, up }, { }, { }, 0u, 0u, tick } );
			}

			walk( demo, 171, 200, { 171.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } );
			return demo;
		}

		bool test_block_tick( ) {
			// an outcome on the ground, then one a tick later, then one too near the jump.
			replay_demo_t demo = jumping_demo( );
			demo.m_outcomes.push_back( outcome( 120, outcome_kind_t::portal, "orange portal 1" ) );

			// each outcome moves where the partner can still stand.
			const std::int32_t before_jump = block_tick( demo, 160 );
			demo.m_outcomes.push_back( outcome( 146, outcome_kind_t::portal, "orange portal 2" ) );
			const std::int32_t after_outcome = block_tick( demo, 160 );
			demo.m_outcomes.push_back( outcome( 147, outcome_kind_t::portal, "orange portal 1" ) );
			const std::int32_t in_the_air = block_tick( demo, 160 );

			const bool passed = before_jump == 147 && after_outcome == 147 && in_the_air == -1;
			if( !passed )
				std::printf( "    block tick: %d %d %d\n", before_jump, after_outcome, in_the_air );

			return passed;
		}

		// the partner on the bridge of the projector at entity 30, from tick on.
		demos::carrier_use_t on_bridge( std::int32_t tick ) {
			return { tick, tick + 20, 2, demos::carrier_kind_t::bridge, 400, 30, -1 };
		}

		bool test_projector_wait( ) {
			// a projector switched on at 200: c the partner's first use of its
			// bridge after that, not its touch of the projector.
			demos::map_io_t io;
			replay_demo_t   switched = partner_demo( );
			walk( switched, 1, 400, { -500.0f, 0.0f, 0.0f }, { -400.0f, 0.0f, 0.0f } );
			gate_t projector   = gate( "bridge", gate_kind_t::projector, 200, -1, { -450.0f, 0.0f, 0.0f } );
			projector.m_entity = 30;
			switched.m_gates.push_back( projector );
			switched.m_carriers.push_back( on_bridge( 190 ) );
			switched.m_carriers.push_back( on_bridge( 260 ) );
			build_links( switched, &io, nullptr );
			const link_t* gated   = find_link( switched, link_kind_t::gate, link_side_t::wait );
			const bool    enabled = gated && gated->m_made == 200 && gated->m_used == 260 &&
			                     gated->m_gates[ 0 ].m_entity == 30;

			// it jumps at 147 and meets the bridge at 168. switched on before the
			// jump it is waited for; after it, or in the air since its last act,
			// there is nothing to see or nowhere to wait.
			replay_demo_t flying = jumping_demo( );
			projector.m_open     = 140;
			flying.m_gates.push_back( projector );
			flying.m_carriers.push_back( on_bridge( 168 ) );
			build_links( flying, &io, nullptr );
			bool waits                    = flying.m_links.size( ) == 1;
			flying.m_gates.back( ).m_open = 165;
			build_links( flying, &io, nullptr );
			waits                         = waits && flying.m_links.empty( );
			flying.m_gates.back( ).m_open = 140;
			flying.m_outcomes.push_back( outcome( 147, outcome_kind_t::portal, "orange portal 1" ) );
			build_links( flying, &io, nullptr );

			const bool passed = enabled && waits && flying.m_links.empty( );
			if( !passed ) {
				std::printf( "    projector wait: switched on %d before the jump %d\n", enabled, waits );
				print_links( "projector", flying );
			}

			return passed;
		}

		// a fizzler at x 1000 the partner walks into at 250, off at 200.
		replay_demo_t fizzler_demo( ) {
			replay_demo_t demo = partner_demo( );
			demo.m_gates.push_back( gate( "fizz", gate_kind_t::fizzler, 200, -1, { 1000.0f, 0.0f, 0.0f } ) );
			walk( demo, 1, 300, { 0.0f, 0.0f, 0.0f }, { 1200.0f, 0.0f, 0.0f } );

			return demo;
		}

		bool gate_waits( replay_demo_t demo, const demos::map_io_t& io, const demos::robot_track_t& runner ) {
			build_links( demo, &io, &runner );
			return count( demo, link_kind_t::gate, link_side_t::wait ) == 1;
		}

		bool test_gate_wait( ) {
			// a floor button that turns the fizzler off through a relay.
			demos::map_io_t buttoned;
			add_entity( buttoned, "prop_floor_button", "btn", { 500.0f, 500.0f, 0.0f },
			            { { "OnPressed", "relay", "Trigger" } } );
			add_entity( buttoned, "logic_relay", "relay", { }, { { "OnTrigger", "fizz", "Disable" } } );
			add_entity( buttoned, "trigger_portal_cleanser", "fizz", { 1000.0f, 0.0f, 0.0f } );

			// the runner's button switched it off: a link, its lag its age capped.
			demos::robot_track_t runner = runner_track( );
			runner.m_presses.push_back( press( 190, true, "btn" ) );
			replay_demo_t by_runner = fizzler_demo( );
			build_links( by_runner, &buttoned, &runner );
			const link_t* off     = find_link( by_runner, link_kind_t::gate, link_side_t::wait );
			const bool    runners = off && off->m_made == 200 && off->m_used > 200 &&
			                     off->m_lag == std::min( off->m_block - 200, settle_cap );
			const bool capped_once = gate_waits( fizzler_demo( ), buttoned, runner );

			// the partner's own press was the last, after the runner's: no
			// link. within outcome_late of the runner's, the runner's wins.
			demos::robot_track_t earlier = runner_track( );
			earlier.m_presses.push_back( press( 150, true, "btn" ) );
			replay_demo_t own = fizzler_demo( );
			own.m_outcomes.push_back( outcome( 195, outcome_kind_t::press, "btn", 9 ) );
			const bool partners = !gate_waits( own, buttoned, earlier ) && gate_waits( own, buttoned, runner );

			// a trigger only the partner entered.
			demos::map_io_t triggered;
			add_entity( triggered, "trigger_once", "zone", { }, { { "OnStartTouch", "fizz", "Disable" } } );
			triggered.m_entities.back( ).m_box  = true;
			triggered.m_entities.back( ).m_mins = { 100.0f, -50.0f, 0.0f };
			triggered.m_entities.back( ).m_maxs = { 200.0f, 50.0f, 50.0f };
			add_entity( triggered, "trigger_portal_cleanser", "fizz", { 1000.0f, 0.0f, 0.0f } );
			const bool trigger = !gate_waits( fizzler_demo( ), triggered, runner_track( ) );

			// nothing behind it (a laser catcher, a timer): a link.
			demos::map_io_t bare;
			add_entity( bare, "trigger_portal_cleanser", "fizz", { 1000.0f, 0.0f, 0.0f } );
			const bool nobody = gate_waits( fizzler_demo( ), bare, runner_track( ) );

			// a door or a moving part is the body's: none.
			replay_demo_t shut        = fizzler_demo( );
			shut.m_gates[ 0 ].m_kind  = gate_kind_t::door;
			replay_demo_t moves       = fizzler_demo( );
			moves.m_gates[ 0 ].m_kind = gate_kind_t::mover;
			const bool bodys          = !gate_waits( shut, bare, runner_track( ) ) &&
			                   !gate_waits( moves, bare, runner_track( ) );

			const bool passed = runners && capped_once && partners && trigger && nobody && bodys;
			if( !passed )
				std::printf( "    gate wait: runner's %d %d partner's %d trigger %d nobody %d body's %d\n", runners,
				             capped_once, partners, trigger, nobody, bodys );

			return passed;
		}

		// the link's block is before its use, and it goes once the runner is as near
		// as the run's was at the block. Not equal: x87 keeps more digits than the link's float.
		bool near_at_block( const link_t* link, const demos::robot_track_t& runner ) {
			if( !link || link->m_block < 0 || link->m_block + 30 > link->m_used )
				return false;

			const auto there =
			    std::find_if( runner.m_moments.begin( ), runner.m_moments.end( ),
			                  [ & ]( const demos::track_moment_t& one ) { return one.m_tick == link->m_block; } );

			return there != runner.m_moments.end( ) &&
			       std::abs( apart( there->m_position, link->m_place ) - link->m_reach ) < 0.01f;
		}

		bool test_gate_ready( ) {
			// a pedestal that opens the door.
			demos::map_io_t io;
			add_entity( io, "prop_button", "pedestal", { 0.0f, 0.0f, 0.0f }, { { "OnPressed", "door_b-*", "Open" } } );
			add_entity( io, "prop_dynamic", "door_b-door_lower", { 1000.0f, 1000.0f, 0.0f } );

			// the partner uses a timed pedestal at 100: the door opens at 110 and
			// closes by itself at 300; the runner passes it at about 200.
			replay_demo_t ready = partner_demo( );
			walk( ready, 1, 350, { }, { } );
			ready.m_gates.push_back( gate( "door_b", gate_kind_t::door, 110, 300, { 1000.0f, 1000.0f, 0.0f } ) );
			ready.m_outcomes.push_back( outcome( 100, outcome_kind_t::use, "pedestal", 8 ) );
			demos::robot_track_t comes = runner_track( );
			walk( comes, 1, 300, { 1000.0f, -1000.0f, 0.0f }, { 1000.0f, 2000.0f, 0.0f } );
			build_links( ready, &io, &comes );
			const link_t* timed   = find_link( ready, link_kind_t::gate, link_side_t::ready );
			const bool    readies = timed && timed->m_used >= 110 && timed->m_used < 300 && timed->m_block >= 0 &&
			                     timed->m_block < 100 && timed->m_reach > 0.0f && timed->m_lag == 0;

			// it leaves the ground at 60 for its use: the runner as near as at 60, not at 100.
			replay_demo_t jump = ready;
			for( demos::demo_moment_t& moment : jump.m_moments )
				moment.m_position.m_z = moment.m_tick > 60 && moment.m_tick < 140
				                            ? static_cast< float >( moment.m_tick - 60 ) * 5.0f
				                            : 0.0f;

			build_links( jump, &io, &comes );
			const link_t* early = find_link( jump, link_kind_t::gate, link_side_t::ready );
			const bool    jumps = near_at_block( early, comes );

			// closed by its button: the ready tie's.
			demos::map_io_t resets;
			add_entity( resets, "prop_button", "pedestal", { 0.0f, 0.0f, 0.0f },
			            { { "OnPressed", "door_b-*", "Open" }, { "OnButtonReset", "door_b-*", "Close" } } );
			resets.m_entities.back( ).m_values.push_back( { "Delay", "3" } );
			add_entity( resets, "prop_dynamic", "door_b-door_lower", { 1000.0f, 1000.0f, 0.0f } );
			build_links( ready, &resets, &comes );
			const bool of_tie = count( ready, link_kind_t::gate, link_side_t::ready ) == 0;

			// closed by the partner's own outcome: not timed.
			ready.m_outcomes.push_back( outcome( 298, outcome_kind_t::use, "pedestal", 8 ) );
			build_links( ready, &io, &comes );
			const bool not_timed = count( ready, link_kind_t::gate, link_side_t::ready ) == 0;

			const bool passed = readies && jumps && of_tie && not_timed;
			if( !passed )
				std::printf( "    gate ready: ready %d jumps %d a tie's %d not timed %d\n", readies, jumps, of_tie, not_timed );

			return passed;
		}

		// twin levers: the partner uses its own at 640, off the ground since 600,
		// and the runner's opens at 650.
		bool test_press_twins( ) {
			// one lever use, off the ground around it.
			replay_demo_t demo = partner_demo( );
			walk( demo, 1, 700, { }, { } );

			for( demos::demo_moment_t& moment : demo.m_moments )
				moment.m_position.m_z =
				    moment.m_tick > 600 && moment.m_tick < 660 ? static_cast< float >( moment.m_tick - 600 ) : 0.0f;

			demos::demo_usercmd_t use{ };
			use.m_tick              = 640;
			use.m_command.m_buttons = sdk::IN_USE;
			demo.m_commands         = { { }, use };
			demo.m_gates            = { gate( "lever_a-knob", gate_kind_t::mover, 643, 700, { 60.0f, 0.0f, 60.0f } ),
			                            gate( "lever_b-knob", gate_kind_t::mover, 650, 705, { 900.0f, 0.0f, 0.0f } ) };

			// the runner walks to the second lever.
			demos::robot_track_t runner = runner_track( );
			walk( runner, 1, 700, { -1000.0f, 0.0f, 0.0f }, { 900.0f, 0.0f, 0.0f } );
			const demos::map_io_t io;
			build_links( demo, &io, &runner );
			const link_t* link = find_link( demo, link_kind_t::press, link_side_t::wait );

			const bool passed = link && link->m_made == 650 && link->m_used == 640 && near_at_block( link, runner );
			if( !passed )
				print_links( "press twins", demo );

			return passed;
		}

		bool test_press( ) {
			// two buttons that count for a second, both for the manager.
			demos::map_io_t io;
			add_entity(
			    io, "prop_button", "b1", { },
			    { { "OnPressed", "manager", "SetStateATrue" }, { "OnButtonReset", "manager", "SetStateAFalse" } } );
			io.m_entities.back( ).m_values.push_back( { "Delay", "1" } );
			add_entity(
			    io, "prop_button", "b2", { 500.0f, 0.0f, 0.0f },
			    { { "OnPressed", "manager", "SetStateBTrue" }, { "OnButtonReset", "manager", "SetStateBFalse" } } );
			io.m_entities.back( ).m_values.push_back( { "Delay", "1" } );
			add_entity( io, "logic_coop_manager", "manager", { }, { { "OnChangeToAllTrue", "door", "Open" } } );

			// the partner's one press, at 500.
			replay_demo_t demo = partner_demo( );
			walk( demo, 1, 600, { }, { } );
			demo.m_outcomes.push_back( outcome( 500, outcome_kind_t::use, "b1", 8 ) );

			// the runner's button down at the partner's press: a link before it.
			demos::robot_track_t first = runner_track( );
			walk( first, 1, 600, { 500.0f, 0.0f, 0.0f }, { 500.0f, 0.0f, 0.0f } );
			first.m_presses.push_back( press( 490, true, "b2" ) );
			first.m_presses.push_back( press( 600, false, "b2" ) );
			build_links( demo, &io, &first );
			const link_t* down  = find_link( demo, link_kind_t::press, link_side_t::wait );
			const bool    waits = down && down->m_used == 500 && down->m_made == 490 && down->m_block >= 0 &&
			                   down->m_block < 500 && std::strcmp( down->m_target, "manager" ) == 0;

			// the runner pressing after, within the window: the distance kept.
			demos::robot_track_t after = runner_track( );
			walk( after, 1, 600, { 300.0f, 0.0f, 0.0f }, { 500.0f, 0.0f, 0.0f } );
			after.m_presses.push_back( press( 540, true, "b2" ) );
			build_links( demo, &io, &after );
			const link_t* later   = find_link( demo, link_kind_t::press, link_side_t::wait );
			const bool    follows = later && later->m_made == 540 && later->m_reach > 0.0f;

			// long before, and up again: the group didn't fire.
			demos::robot_track_t early = runner_track( );
			walk( early, 1, 600, { 500.0f, 0.0f, 0.0f }, { 500.0f, 0.0f, 0.0f } );
			early.m_presses.push_back( press( 300, true, "b2" ) );
			early.m_presses.push_back( press( 310, false, "b2" ) );
			build_links( demo, &io, &early );
			const bool unfired = count( demo, link_kind_t::press, link_side_t::wait ) == 0;

			// each of the three runners gives what it should.
			const bool passed = waits && follows && unfired;
			if( !passed )
				std::printf( "    press: waits %d follows %d unfired %d\n", waits, follows, unfired );

			return passed;
		}

		// one of the four race buttons going down, at its place.
		demos::press_change_t press_at( std::int32_t tick, std::int32_t button, const vector_t& place ) {
			demos::press_change_t one = press( tick, true, "race", 10 + button );
			one.m_position            = place;

			return one;
		}

		// four buttons of one name on timers of 8 s, their listener nameless:
		// told apart by place, each heard by the branch it sets.
		bool test_press_same_name( ) {
			constexpr vector_t places[]{
			    { }, { 500.0f, 0.0f, 0.0f }, { 1000.0f, 0.0f, 0.0f }, { 1500.0f, 0.0f, 0.0f } };

			// each button sets its own branch, and the listener wants all four.
			constexpr const char* branches[]{ "branch_1", "branch_2", "branch_3", "branch_4" };
			demos::map_io_t       io;

			for( std::size_t index = 0; index < 4; ++index ) {
				add_entity( io, "prop_button", "race", places[ index ],
				            { { "OnPressed", "relay", "Trigger" },
				              { "OnPressed", branches[ index ], "SetValue", "1" },
				              { "OnButtonReset", branches[ index ], "SetValue", "0" } } );
				io.m_entities.back( ).m_values.push_back( { "Delay", "8" } );
			}

			add_entity( io, "logic_branch_listener", "", { }, { { "OnAllTrue", "race", "Lock" } } );

			for( const char* branch : branches )
				io.m_entities.back( ).m_values.push_back( { std::string{ "Branch0" } + branch[ 7 ], branch } );

			// the runner presses the second and the fourth.
			const auto by_runner = [ & ]( std::int32_t tick, std::int32_t button ) {
				return press_at( tick, button, places[ button ] );
			};

			demos::robot_track_t runner = runner_track( );
			walk( runner, 1, 1500, { 500.0f, 0.0f, 0.0f }, { 1500.0f, 0.0f, 0.0f } );

			// each button is up again soon, its timer still running.
			for( const std::int32_t button : { 1, 3 } ) {
				runner.m_presses.push_back( by_runner( button == 1 ? 490 : 560, button ) );
				runner.m_presses.push_back( press( button == 1 ? 495 : 565, false, "race", 10 + button ) );
			}

			// the partner's 0 at 500, after the runner's 1, and 2 at 600, after its 3.
			replay_demo_t demo = partner_demo( );
			walk( demo, 1, 1500, { }, { } );
			demo.m_outcomes.push_back( outcome( 500, outcome_kind_t::use, "race", 10, places[ 0 ] ) );
			demo.m_outcomes.push_back( outcome( 600, outcome_kind_t::use, "race", 12, places[ 2 ] ) );
			replay_demo_t late = demo;
			replay_demo_t jump = demo;

			// each press is heard by its own button's branch.
			build_links( demo, &io, &runner );
			const link_t* first  = find_link( demo, link_kind_t::press, link_side_t::wait );
			const link_t* second = first && first + 1 < demo.m_links.data( ) + demo.m_links.size( ) ? first + 1
			                                                                                        : nullptr;
			const bool    heard  = count( demo, link_kind_t::press, link_side_t::wait ) == 2 && second &&
			                   first->m_used == 500 && first->m_made == 490 && first->m_reach < 0.0f &&
			                   std::strcmp( first->m_target, "branch_2" ) == 0 && second->m_used == 600 &&
			                   second->m_made == 560 && std::strcmp( second->m_target, "branch_4" ) == 0;

			// the runner's long run out at 1100.
			late.m_outcomes = { outcome( 1100, outcome_kind_t::use, "race", 12, places[ 2 ] ) };
			build_links( late, &io, &runner );
			const bool ran_out = count( late, link_kind_t::press, link_side_t::wait ) == 0;

			// off the ground from 540 on, before the runner's press at 560: the
			// runner as near its button as it was at 540, not its press.
			jump.m_outcomes.erase( jump.m_outcomes.begin( ) );

			for( demos::demo_moment_t& moment : jump.m_moments )
				moment.m_position.m_z = moment.m_tick > 540 && moment.m_tick < 700
				                            ? static_cast< float >( moment.m_tick - 540 ) * 5.0f
				                            : 0.0f;

			build_links( jump, &io, &runner );
			const link_t* ahead = find_link( jump, link_kind_t::press, link_side_t::wait );
			const bool    near  = ahead && ahead->m_made == 560 && ahead->m_block <= 540 && ahead->m_block > 530 &&
			                  ahead->m_reach > 0.0f && ahead->m_place.m_x == 1500.0f;

			const bool passed = heard && ran_out && near;
			if( !passed ) {
				std::printf( "    press same name: heard %d ran out %d near %d\n", heard, ran_out, near );
				print_links( "press same name", demo );
				print_links( "in the air", jump );
			}

			return passed;
		}

		// the partner's shot at a tick, to a place, with or without its own plate press, and its links.
		replay_demo_t shot_demo( const demos::map_io_t& io, const demos::robot_track_t& runner, std::int32_t tick,
		                         const vector_t& at, bool own ) {
			replay_demo_t demo = partner_demo( );
			walk( demo, 1, 300, { }, { } );
			demo.m_gates.push_back( gate( "fizzler", gate_kind_t::fizzler, 200, 260, { 1000.0f, 0.0f, 64.0f } ) );
			demo.m_outcomes.push_back( outcome( tick, outcome_kind_t::portal, "orange portal 1", -1, at ) );

			if( own )
				demo.m_outcomes.push_back( outcome( 199, outcome_kind_t::press, "plate", 9 ) );

			build_links( demo, &io, own ? nullptr : &runner );
			return demo;
		}

		// the partner's shot at 244 (up at 250) from x 0 to x 2000 through the
		// fizzler at x 1000, which the runner's plate put out at 200.
		bool test_gate_shot( ) {
			demos::map_io_t io;
			add_entity( io, "prop_floor_button", "plate", { 0.0f, 500.0f, 0.0f },
			            { { "OnPressed", "fizzler", "Disable" } } );

			// two of one name: the shot's is the second.
			for( const float height : { 500.0f, 0.0f } ) {
				add_entity( io, "trigger_portal_cleanser", "fizzler", { 1000.0f, 0.0f, height } );
				io.m_entities.back( ).m_box  = true;
				io.m_entities.back( ).m_mins = { 999.0f, -64.0f, height };
				io.m_entities.back( ).m_maxs = { 1001.0f, 64.0f, height + 128.0f };
			}

			// the runner's plate, down at 195.
			demos::robot_track_t runner = runner_track( );
			walk( runner, 1, 300, { 0.0f, 500.0f, 0.0f }, { 0.0f, 500.0f, 0.0f } );
			runner.m_presses.push_back( press( 195, true, "plate" ) );
			const auto shot = [ & ]( std::int32_t tick, const vector_t& at, bool own ) {
				return shot_demo( io, runner, tick, at, own );
			};

			// through the fizzler while it was out: the partner waits for that.
			const replay_demo_t through = shot( 250, { 2000.0f, 0.0f, 64.0f }, false );
			const link_t*       wait    = find_link( through, link_kind_t::gate, link_side_t::wait );
			const bool          waits   = wait && wait->m_made == 200 && wait->m_used == 244 && wait->m_block == 243 &&
			                   wait->m_lag == 1;

			// beside it, short of it, after it was on again, or its own plate.
			const bool none =
			    count( shot( 250, { 2000.0f, 200.0f, 64.0f }, false ), link_kind_t::gate, link_side_t::wait ) == 0 &&
			    count( shot( 250, { 900.0f, 0.0f, 64.0f }, false ), link_kind_t::gate, link_side_t::wait ) == 0 &&
			    count( shot( 280, { 2000.0f, 0.0f, 64.0f }, false ), link_kind_t::gate, link_side_t::wait ) == 0 &&
			    count( shot( 250, { 2000.0f, 0.0f, 64.0f }, true ), link_kind_t::gate, link_side_t::wait ) == 0;
			if( !( waits && none ) ) {
				std::printf( "    gate shot: waits %d none %d\n", waits, none );
				print_links( "through", through );
			}

			return waits && none;
		}

		bool test_object( ) {
			// the partner holds object 7 from 400 to 450, never taken from anywhere.
			replay_demo_t demo = partner_demo( );
			walk( demo, 1, 500, { }, { 500.0f, 0.0f, 0.0f } );
			partner_held_t held{ };
			held.m_entity = 7;
			held.m_from   = 400;
			held.m_to     = 450;
			held.m_path.push_back( { 400, { 400.0f, 0.0f, 0.0f }, { }, { }, 0u, 0u, 400 } );
			demo.m_held.push_back( held );
			build_links( demo, nullptr, nullptr );
			const bool none = count( demo, link_kind_t::object, link_side_t::wait ) == 0;

			// the runner took it from its place at 300.
			demos::taken_t taken{ };
			taken.m_entity = 7;
			taken.m_tick   = 300;
			demo.m_taken.push_back( taken );
			build_links( demo, nullptr, nullptr );
			const link_t* brought = find_link( demo, link_kind_t::object, link_side_t::wait );

			bool lies = brought && brought->m_made == 300 && brought->m_used == 400 && brought->m_block == 399 &&
			            brought->m_reach < 0.0f && brought->m_near == 0.0f;

			// still 120 units off when it set out for it (Bridge Catch): as near will do.
			demo.m_held[ 0 ].m_coming.push_back( { 390, { 400.0f, 120.0f, 0.0f }, { }, { }, 0u, 0u, 390 } );
			demo.m_held[ 0 ].m_coming.push_back( { 399, { 400.0f, 120.0f, 0.0f }, { }, { }, 0u, 0u, 399 } );
			build_links( demo, nullptr, nullptr );
			brought = find_link( demo, link_kind_t::object, link_side_t::wait );
			lies    = lies && brought && brought->m_near == 120.0f + hull_half;

			// caught in a jump from 250 on, before the runner has it.
			for( demos::demo_moment_t& moment : demo.m_moments )
				moment.m_position.m_z =
				    moment.m_tick > 250 && moment.m_tick < 450 ? static_cast< float >( moment.m_tick - 250 ) : 0.0f;

			// the runner comes near while the partner is in the air.
			demos::robot_track_t runner = runner_track( );
			walk( runner, 1, 500, { 900.0f, 0.0f, 0.0f }, { 400.0f, 0.0f, 0.0f } );
			build_links( demo, nullptr, &runner );
			const link_t* caught = find_link( demo, link_kind_t::object, link_side_t::wait );

			const bool passed = none && lies && caught && caught->m_made == 300 && near_at_block( caught, runner );
			if( !passed )
				print_links( "object", demo );

			return passed;
		}

		// one change of one gate's prop.
		demos::gate_change_t gate_change( std::int32_t tick, std::int32_t entity, gate_kind_t kind,
		                                  demos::gate_prop_t prop, std::int64_t value, const char* name ) {
			demos::gate_change_t one{ };
			one.m_tick   = tick;
			one.m_entity = entity;
			one.m_kind   = kind;
			one.m_prop   = prop;
			one.m_value  = value;
			copy_text( one.m_name, sizeof( one.m_name ), name );

			return one;
		}

		bool test_gate_values( ) {
			// a door's sequence values while open, a fizzler's disabled 1, and
			// every gate's entity.
			std::vector< demos::gate_change_t > changes;

			const auto change = [ & ]( std::int32_t tick, std::int32_t entity, gate_kind_t kind,
			                           demos::gate_prop_t prop, std::int64_t value, const char* name ) {
				changes.push_back( gate_change( tick, entity, kind, prop, value, name ) );
			};

			// a door of two panels, a fizzler, and a bridge projector; then the door moves again.
			change( 100, 40, gate_kind_t::door, demos::gate_prop_t::sequence, 3, "door_a-door_lower" );
			change( 101, 41, gate_kind_t::door, demos::gate_prop_t::sequence, 4, "door_a-door_upper" );
			change( 150, 50, gate_kind_t::fizzler, demos::gate_prop_t::disabled, 1, "fizz" );
			change( 160, 60, gate_kind_t::projector, demos::gate_prop_t::enabled, 1, "bridge" );
			change( 200, 40, gate_kind_t::door, demos::gate_prop_t::sequence, 1, "door_a-door_lower" );

			// one gate per thing, opened and closed.
			const std::vector< gate_t > gates = demos::gates_from( changes );

			const bool passed = gates.size( ) == 3 && gates[ 0 ].m_entity == 40 &&
			                    gates[ 0 ].m_prop == demos::gate_prop_t::sequence && gates[ 0 ].m_value_count == 2 &&
			                    gates[ 0 ].m_values[ 0 ] == 3 && gates[ 0 ].m_values[ 1 ] == 4 &&
			                    gates[ 0 ].m_close == 200 && gates[ 1 ].m_entity == 50 && gates[ 1 ].m_value_count == 1 &&
			                    gates[ 1 ].m_values[ 0 ] == 1 && gates[ 2 ].m_kind == gate_kind_t::projector &&
			                    gates[ 2 ].m_prop == demos::gate_prop_t::enabled;
			if( !passed )
				std::printf( "    gate values: %zu gates\n", gates.size( ) );

			return passed;
		}

		// ---- the world record demos -----------------------------------------------------

		// ticks of a guest's demo may be off by its packet step.
		bool near_tick( std::int32_t tick, std::int32_t wanted ) noexcept {
			return std::abs( tick - wanted ) <= outcome_late;
		}

		// a keep of the partner's thing for the runner's touch at k.
		const tie_t* keep( const replay_demo_t& demo, thing_kind_t kind, std::int32_t k ) {
			for( const tie_t& tie : demo.m_ties ) {
				if( tie.m_kind == tie_kind_t::keep && tie.m_touch.m_kind == kind &&
				    near_tick( tie.m_touch.m_first, k ) )
					return &tie;
			}

			return nullptr;
		}

		// of its portals, until e, standing at b.
		bool keeps( const replay_demo_t& demo, std::int32_t k, std::int32_t b, std::int32_t e ) {
			const tie_t* tie = keep( demo, thing_kind_t::portals, k );
			return tie && tie->m_block == b && near_tick( tie->m_end, e ) && tie->m_uses >= 1;
		}

		struct pair_t {
			const char* m_name;
			const char* m_partner;
			const char* m_runner;
			bool ( *m_check )( const replay_demo_t& demo, const demos::robot_track_t& runner,
			                   const demos::robot_track_t& partner );
		};

		bool flings( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return keeps( demo, 619, 684, 703 );
		}

		bool flings_other_way( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return keeps( demo, 929, 949, 978 );
		}

		// orange keeps blue's way through its pairs at 765 and 836; at 793 it is in
		// the air from before the trip to its shot: no tick to stand on.
		bool vertical_flings( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return keeps( demo, 765, 781, 782 ) && keeps( demo, 836, 865, 866 ) &&
			       !keep( demo, thing_kind_t::portals, 793 );
		}

		bool bridge_testing( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return keeps( demo, 2235, 2429, 2465 );
		}

		// blue on orange's bridge at 650 and 1017.
		bool wall_block( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return keep( demo, thing_kind_t::bridge, 646 ) && keep( demo, thing_kind_t::bridge, 1017 );
		}

		bool buttons( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return keeps( demo, 755, 922, 948 );
		}

		// blue lands on orange at 1121 and stays there to the end: orange
		// never moves away, so nothing is held.
		bool laser_funnel( const replay_demo_t& demo, const demos::robot_track_t& runner,
		                   const demos::robot_track_t& ) {
			return demos::ground_at( runner, 1121 ) == 2 && !keep( demo, thing_kind_t::body, 1121 );
		}

		// the dropper's cube, on a timer from the map's spawn, lies at its
		// foot from 501; orange takes it at 567: it waits for it.
		bool catapult_catch_orange( const replay_demo_t& demo, const demos::robot_track_t&,
		                            const demos::robot_track_t& ) {
			return std::any_of( demo.m_links.begin( ), demo.m_links.end( ), [ & ]( const link_t& link ) {
				return link.m_kind == link_kind_t::object && link.m_side == link_side_t::wait && link.m_made == 501 &&
				       link.m_used == 567 && link.m_block >= 0;
			} );
		}

		// every gel link of the partner waits on the sprayer, with the runner's
		// pair its stream went through ("": none of the runner's), from made on.
		bool gel_from( const replay_demo_t& demo, const char* sprayer, const char* entry, const char* exit,
		               std::int32_t made ) {
			std::size_t gels{ };

			for( const link_t& link : demo.m_links ) {
				if( link.m_kind != link_kind_t::gel )
					continue;

				++gels;

				if( std::strcmp( link.m_source.m_name, sprayer ) != 0 ||
				    std::strcmp( link.m_gates[ 0 ].m_name, entry ) != 0 ||
				    std::strcmp( link.m_gates[ 1 ].m_name, exit ) != 0 || ( made >= 0 && link.m_made != made ) )
					return false;
			}

			return gels > 0;
		}

		// the speed gel blue runs on came through orange's floor portal under
		// paint_speed_2 (on 1788) and out of its wall portal (1776).
		bool vault_entrance_blue( const replay_demo_t& demo, const demos::robot_track_t&,
		                          const demos::robot_track_t& ) {
			return gel_from( demo, "paint_speed_2", "orange portal 2", "orange portal 1", 1788 );
		}

		// paint_sprayer2 (on 672) into orange's floor portal, out of its wall
		// portal (727), then through blue's own pair.
		bool speed_catch_blue( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return gel_from( demo, "paint_sprayer2", "orange portal 2", "orange portal 1", 727 );
		}

		// the three speed runs on gel paint_sprayer1 sprays through blue's own
		// portals: the sprayer alone.
		bool speed_fling_blue_gel( const replay_demo_t& demo, const demos::robot_track_t&,
		                           const demos::robot_track_t& ) {
			return gel_from( demo, "paint_sprayer1", "", "", 612 );
		}

		bool test_world_records( ) {
			constexpr pair_t pairs[]{
			    { "Flings", "131850", "131849", flings },
			    { "Flings, blue", "131849", "131850", flings_other_way },
			    { "Vertical Flings", "95164", "95163", vertical_flings },
			    { "Bridge Testing", "129453", "129454", bridge_testing },
			    { "Buttons", "111780", "111781", buttons },
			    { "Laser + Funnel", "187336", "187335", laser_funnel },
			    { "Wall Block", "111165", "111166", wall_block },
			    { "Catapult Catch", "56452", "56453", catapult_catch_orange },
			    { "Vault Entrance, blue", "175094", "175095", vault_entrance_blue },
			    { "Speed Catch, blue", "151101", "151102", speed_catch_blue },
			    { "Speed Fling, blue gel", "144628", "144627", speed_fling_blue_gel },
			};

			// every pair that has its demos is checked.
			int ran{ };

			for( const pair_t& pair : pairs ) {
				replay_demo_t        demo;
				demos::robot_track_t runner, partner;
				demos::map_io_t      io;

				if( !board_links( pair.m_partner, pair.m_runner, demo, runner, partner, io ) ) {
					std::printf(
					    "    world record links: %s skipped (no P2SR_TEST_DEMOS demos or P2SR_TEST_GAME map)\n",
					    pair.m_name );
					continue;
				}

				++ran;
				build_relations( demo, &io, runner, partner );

				const bool right = pair.m_check( demo, runner, partner );
				if( !right )
					print_links( pair.m_name, demo );

				if( !right )
					return false;
			}

			std::printf( "    world record links: %d of %zu pairs ran\n", ran, sizeof( pairs ) / sizeof( pairs[ 0 ] ) );
			return true;
		}

		// ---- 11: gel ---------------------------------------------------------------------

		// a robot falling at 600 onto the floor at tick 12 and leaving it as
		// fast (a bounce), a moment every 3 ticks; the floor under it only at 12.
		void bounce_onto( replay_demo_t& demo, demos::robot_track_t& track ) {
			for( std::int32_t tick = 0; tick <= 24; tick += 3 ) {
				const float time = static_cast< float >( std::abs( tick - 12 ) ) / 60.0f;
				demo.m_moments.push_back(
				    { tick, { 0.0f, 0.0f, 600.0f * time - 300.0f * time * time }, { }, { }, 0u, 0u, tick } );
			}

			track.m_grounds = { { 12, 0 }, { 13, -1 } };
		}

		// every gel case says what it expects, and it is printed when wrong.
		bool gel_expect( bool right, const char* what ) {
			if( !right )
				std::printf( "    gel: wrong: %s\n", what );

			return right;
		}

		// the gel moves of a run on the floor, made of steps of so many ticks and units.
		std::vector< gel_move_t > gel_moves_of( const demos::map_io_t&                                    sprayed,
		                                        std::initializer_list< std::pair< std::int32_t, float > > steps ) {
			replay_demo_t        demo = partner_demo( );
			demos::robot_track_t track;
			track.m_grounds = { { 0, 0 } };
			demo.m_moments.clear( );
			demos::demo_moment_t moment{ };

			for( const auto& [ ticks, moved ] : steps ) {
				moment.m_tick += ticks;
				moment.m_position.m_x += moved;
				demo.m_moments.push_back( moment );
			}

			std::vector< gel_move_t > moves;
			gel_moves( demo.m_moments, track, sprayed, 0, moves );

			return moves;
		}

		// a bounce: one bounce move, on the floor it left; a gel link with a sprayer in the map, none without.
		bool gel_bounce( const demos::map_io_t& sprayed ) {
			bool                 passed = true;
			replay_demo_t        demo   = partner_demo( );
			demos::robot_track_t track;
			bounce_onto( demo, track );
			std::vector< gel_move_t > moves;
			gel_moves( demo.m_moments, track, sprayed, 0, moves );
			passed = gel_expect( moves.size( ) == 1 && moves[ 0 ].m_tick == 15 && moves[ 0 ].m_power == bounce_gel &&
			                         moves[ 0 ].m_place.m_z == 0.0f,
			                     "a bounce off the floor is a bounce gel move" ) &&
			         passed;
			build_links( demo, &sprayed, nullptr, &track );
			passed = gel_expect( demo.m_links.size( ) == 1 && demo.m_links[ 0 ].m_kind == link_kind_t::gel &&
			                         demo.m_links[ 0 ].m_power == bounce_gel &&
			                         demo.m_links[ 0 ].m_side == link_side_t::wait &&
			                         !demo.m_links[ 0 ].m_source.m_name[ 0 ],
			                     "a bounce in a map with a sprayer waits for the gel, with no sprayer switched on: at "
			                     "its place" ) &&
			         passed;
			demos::map_io_t bare;
			demo.m_links.clear( );
			build_links( demo, &bare, nullptr, &track );
			passed = gel_expect( demo.m_links.empty( ), "no gel link without a sprayer in the map" ) && passed;

			return passed;
		}

		// it stands up in the air: its feet drop, no bounce.
		bool gel_standing_up( const demos::map_io_t& sprayed ) {
			replay_demo_t        demo = partner_demo( );
			demos::robot_track_t track;
			bounce_onto( demo, track );

			for( std::int32_t tick = 0; tick <= 24; ++tick ) {
				demos::track_moment_t moment{ };
				moment.m_tick   = tick;
				moment.m_ducked = tick < 14;
				track.m_moments.push_back( moment );
			}

			std::vector< gel_move_t > moves;
			gel_moves( demo.m_moments, track, sprayed, 0, moves );
			return gel_expect( moves.empty( ), "standing up in the air is no gel move" );
		}

		// a step up a ledge: up 8 in a moment, standing all along.
		bool gel_step_up( const demos::map_io_t& sprayed ) {
			replay_demo_t        demo = partner_demo( );
			demos::robot_track_t track;

			for( std::int32_t tick = 0; tick <= 24; tick += 3 )
				demo.m_moments.push_back( { tick, { 0.0f, 0.0f, tick >= 12 ? 8.0f : 0.0f }, { }, { }, 0u, 0u, tick } );

			track.m_grounds = { { 0, 0 } };
			std::vector< gel_move_t > moves;
			gel_moves( demo.m_moments, track, sprayed, 0, moves );
			return gel_expect( moves.empty( ), "a step up is no gel move" );
		}

		// running at 400 on the floor for 8 moments: one speed move.
		bool gel_fast_run( const demos::map_io_t& sprayed ) {
			replay_demo_t        demo = partner_demo( );
			demos::robot_track_t track;
			walk( demo, 0, 30, { 0.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } );
			track.m_grounds = { { 0, 0 } };
			std::vector< gel_move_t > moves;
			gel_moves( demo.m_moments, track, sprayed, 0, moves );
			return gel_expect( moves.size( ) == 1 && moves[ 0 ].m_power == speed_gel && moves[ 0 ].m_tick == 1,
			                   "a run faster than walking is a speed gel move" );
		}

		// a guest's on gel, its server's steps uneven (Vault Entrance's orange, 175095, from 1904):
		// one move. sliding out of a fling: none.
		bool gel_uneven_steps( const demos::map_io_t& sprayed ) {
			bool                            passed = true;
			const std::vector< gel_move_t > moves  = gel_moves_of( sprayed, { { 1, 0.0f },
			                                                                  { 3, 35.1f },
			                                                                  { 3, 21.0f },
			                                                                  { 3, 43.8f },
			                                                                  { 3, 23.0f },
			                                                                  { 4, 48.6f },
			                                                                  { 2, 26.2f },
			                                                                  { 4, 57.1f },
			                                                                  { 2, 31.5f },
			                                                                  { 3, 68.1f },
			                                                                  { 3, 35.4f },
			                                                                  { 3, 71.7f } } );
			passed                                 = gel_expect( moves.size( ) == 1 && moves[ 0 ].m_power == speed_gel,
			                                                     "a run on gel in uneven steps is one speed move" ) &&
			         passed;
			passed = gel_expect( gel_moves_of( sprayed, { { 1, 0.0f },
			                                              { 3, 60.0f },
			                                              { 3, 50.0f },
			                                              { 3, 42.0f },
			                                              { 3, 35.0f },
			                                              { 3, 29.0f },
			                                              { 3, 24.0f },
			                                              { 3, 20.0f },
			                                              { 3, 16.0f },
			                                              { 3, 13.0f } } )
			                         .empty( ),
			                     "sliding to a stop is no gel move" ) &&
			         passed;

			return passed;
		}

		// speed gel switched on at 10 onto the runner's floor portal and out of its wall portal (12):
		// the link waits on the sprayer and that pair. orange's portal and a later bounce sprayer don't count.
		bool gel_source( ) {
			replay_demo_t        demo = partner_demo( );
			demos::robot_track_t track;
			walk( demo, 40, 70, { 0.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } );
			track.m_grounds = { { 0, 0 } };
			demos::map_io_t io;
			add_entity( io, "info_paint_sprayer", "speed", { 500.0f, 0.0f, 400.0f } );
			io.m_entities.back( ).m_values = { { "angles", "90 0 0" }, { "PaintType", "2" } };
			add_entity( io, "info_paint_sprayer", "bounce", { 500.0f, 0.0f, 400.0f } );
			io.m_entities.back( ).m_values = { { "angles", "90 0 0" } };

			gate_t floor   = gate( "blue portal 1", gate_kind_t::portal, 5, -1, { 500.0f, 4.0f, 0.0f }, 1 );
			gate_t wall    = gate( "blue portal 2", gate_kind_t::portal, 12, -1, { -200.0f, 0.0f, 64.0f }, 1 );
			gate_t ours    = gate( "orange portal 1", gate_kind_t::portal, 3, -1, { 500.0f, -4.0f, 0.0f }, 2 );
			floor.m_portal = ours.m_portal = 1;
			wall.m_portal                  = 2;

			demo.m_gates = { ours, floor, gate( "speed", gate_kind_t::sprayer, 10, 30, { 500.0f, 0.0f, 400.0f } ), wall,
			                 gate( "bounce", gate_kind_t::sprayer, 20, -1, { 500.0f, 0.0f, 400.0f } ) };
			build_links( demo, &io, nullptr, &track );
			const link_t* link = find_link( demo, link_kind_t::gel, link_side_t::wait );

			bool passed = gel_expect( link && std::strcmp( link->m_source.m_name, "speed" ) == 0 &&
			                              std::strcmp( link->m_gates[ 0 ].m_name, "blue portal 1" ) == 0 &&
			                              std::strcmp( link->m_gates[ 1 ].m_name, "blue portal 2" ) == 0 &&
			                              link->m_made == 12 && link->m_lag == link->m_block - 12,
			                          "a speed run waits on its sprayer and the runner's pair its stream went through" );

			// the floor portal off the stream: the sprayer alone.
			demo.m_gates[ 1 ].m_position = { 700.0f, 0.0f, 0.0f };
			build_links( demo, &io, nullptr, &track );
			link   = find_link( demo, link_kind_t::gel, link_side_t::wait );
			passed = gel_expect( link && std::strcmp( link->m_source.m_name, "speed" ) == 0 &&
			                         !link->m_gates[ 0 ].m_name[ 0 ] && link->m_made == 10,
			                     "a stream through no portal of the runner's waits on the sprayer alone" ) &&
			         passed;

			return passed;
		}

		// the partner's press of the sprayer's button at 108 (as Vault Entrance's blue) waits on the
		// runner's floor portal, the stream's first; or, placed late, on the runner on its path.
		bool gel_button_press( ) {
			bool                 passed = true;
			replay_demo_t        demo   = partner_demo( );
			demos::robot_track_t track, runner = runner_track( );
			walk( demo, 0, 139, { }, { } );
			walk( demo, 140, 170, { 0.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } );
			walk( runner, 0, 170, { 800.0f, 0.0f, 0.0f }, { 600.0f, 0.0f, 0.0f } );
			track.m_grounds = { { 0, 0 } };
			demos::map_io_t io;
			add_entity( io, "info_paint_sprayer", "speed", { 500.0f, 0.0f, 400.0f } );
			io.m_entities.back( ).m_values = { { "angles", "90 0 0" }, { "PaintType", "2" } };
			add_entity( io, "prop_under_button", "", { 100.0f, 0.0f, 0.0f }, { { "OnPressed", "speed", "Start" } } );
			gate_t floor   = gate( "blue portal 1", gate_kind_t::portal, 105, -1, { 500.0f, 4.0f, 0.0f }, 1 );
			gate_t wall    = gate( "blue portal 2", gate_kind_t::portal, 112, -1, { -200.0f, 0.0f, 64.0f }, 1 );
			floor.m_portal = 1;
			wall.m_portal  = 2;
			demo.m_gates   = { floor, gate( "speed", gate_kind_t::sprayer, 110, 160, { 500.0f, 0.0f, 400.0f } ), wall };
			demo.m_outcomes.push_back( outcome( 108, outcome_kind_t::use, "", 7, { 100.0f, 0.0f, 0.0f } ) );
			build_links( demo, &io, &runner, &track );
			const link_t* before = find_link( demo, link_kind_t::portal, link_side_t::wait );

			passed = gel_expect( before && before->m_used == 108 &&
			                         std::strcmp( before->m_gates[ 0 ].m_name, "blue portal 1" ) == 0 &&
			                         !before->m_gates[ 1 ].m_name[ 0 ] && before->m_made == 105 && before->m_block >= 0 &&
			                         before->m_block < 108 && before->m_reach < 0.0f,
			                     "the partner's press of the sprayer's button waits on the runner's first portal of "
			                     "the stream" ) &&
			         passed;
			demo.m_gates[ 0 ].m_open = 109;
			build_links( demo, &io, &runner, &track );
			before                     = find_link( demo, link_kind_t::portal, link_side_t::wait );
			const std::int32_t at      = before ? before->m_block - 24 : 0;
			const float        on_path = 800.0f - 200.0f * static_cast< float >( at ) / 170.0f;
			passed                     = gel_expect( before && before->m_made == 109 && before->m_reach == path_reach &&
			                                             std::fabs( before->m_place.m_x - on_path ) < 1.0f,
			                                         "a portal placed after the block: the runner that far on its path "
			                                                             "frees it too" ) &&
			         passed;
			demo.m_gates[ 1 ].m_close = -1;
			build_links( demo, &io, &runner, &track );
			passed = gel_expect( !find_link( demo, link_kind_t::portal, link_side_t::wait ),
			                     "a sprayer that never stops needs no wait before its press" ) &&
			         passed;

			return passed;
		}

		bool test_gel( ) {
			// a map with a gel sprayer.
			demos::map_io_t sprayed;
			add_entity( sprayed, "info_paint_sprayer", "sprayer", { } );

			// every case runs, so that each says what is wrong with it.
			bool passed = gel_bounce( sprayed );
			passed      = gel_standing_up( sprayed ) && passed;
			passed      = gel_step_up( sprayed ) && passed;
			passed      = gel_fast_run( sprayed ) && passed;
			passed      = gel_uneven_steps( sprayed ) && passed;
			passed      = gel_source( ) && passed;

			return gel_button_press( ) && passed;
		}

		// how many moves of one gel a board demo's chamber has.
		struct gel_count_t {
			const char*  m_id;
			std::int32_t m_power;
			std::int32_t m_count;
		};

		bool sprayer_in( const demos::map_io_t& io ) {
			return std::any_of(
			    io.m_entities.begin( ), io.m_entities.end( ),
			    []( const demos::map_io_entity_t& entity ) { return entity.m_class_name == "info_paint_sprayer"; } );
		}

		// whether a chamber's moves are just the ones wanted, saying so when not.
		bool gel_moves_match( const std::vector< gel_move_t >& moves, const gel_count_t& one, const std::string& name,
		                      const char* map ) {
			const auto found = std::count_if( moves.begin( ), moves.end( ),
			                                  [ & ]( const gel_move_t& move ) { return move.m_power == one.m_power; } );

			if( found == one.m_count && static_cast< std::int32_t >( moves.size( ) ) == one.m_count )
				return true;

			std::printf( "    gel world records: %s (%s) has %zu gel moves, wanted %d\n", name.c_str( ), map,
			             moves.size( ), one.m_count );

			return false;
		}

		// every world record board demo in P2SR_TEST_DEMOS: no gel move in a
		// map without an info_paint_sprayer, and the gel moves of the gel
		// chambers found (docs/recorded_partner.md, "Links").
		bool test_gel_world_records( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			const std::string game   = os::environment_variable( "P2SR_TEST_GAME" );
			std::error_code   error;

			if( folder.empty( ) || game.empty( ) || !std::filesystem::is_directory( folder, error ) ) {
				std::printf( "    gel world records: skipped (no P2SR_TEST_DEMOS demos or P2SR_TEST_GAME)\n" );
				return true;
			}

			// the gel moves each of these chambers has.

			constexpr gel_count_t wanted[]{
			    { "139238", bounce_gel, 1 },  // Bridge Gels: a bounce off blue gel
			    { "144628", speed_gel, 3 },   // Propulsion Crushers
			    { "151101", speed_gel, 1 },   // Propulsion Retrieval
			    { "175094", speed_gel, 1 },   // Vault Entrance
			    { "175095", speed_gel, 1 },
			};

			bool passed = true;
			int  read = 0, sprayed = 0;

			// every board demo of the folder.
			for( const std::string& name : names_in( std::filesystem::u8path( folder ) ) ) {
				if( name.rfind( "board_", 0 ) != 0 || !ends_with( name, ".dem" ) )
					continue;

				std::string          bytes;
				replay_demo_t        demo;
				demos::robot_track_t track;
				demos::map_io_t      io;

				if( !read_file( folder + "/" + name, bytes, 64u << 20 ) )
					continue;

				// the demo's own robot, with its map's entities.
				const robot_t robot = demos::recorded_robot( bytes_of( bytes ), bytes.size( ) );
				if( !read_replay( bytes_of( bytes ), bytes.size( ), robot == robot_t::orange ? 1 : 0, 0, demo ) ||
				    !demos::read_robot_track( bytes_of( bytes ), bytes.size( ), robot, track ) ||
				    !demos::read_map_io( demos::map_file( game, demo.m_map ), io ) )
					continue;

				++read;
				const bool sprayer = sprayer_in( io );
				sprayed += sprayer ? 1 : 0;
				std::vector< gel_move_t > moves;
				gel_moves( demo.m_moments, track, io, demo.m_run_start, moves );
				const std::string id = name.substr( 6, name.size( ) - 10 );

				if( !sprayer && !moves.empty( ) ) {
					std::printf( "    gel world records: %s (%s) has %zu gel moves without gel, the first at %d\n",
					             name.c_str( ), demo.m_map, moves.size( ), moves[ 0 ].m_tick );
					passed = false;
				}

				// a chamber in the table has exactly its count.
				for( const gel_count_t& one : wanted ) {
					if( id == one.m_id )
						passed &= gel_moves_match( moves, one, name, demo.m_map );
				}
			}

			std::printf( "    gel world records: %d demos read, %d in maps with gel\n", read, sprayed );
			return passed;
		}

		constexpr test_t tests[]{
		    { "partner links grounded", test_grounded },
		    { "partner links block tick", test_block_tick },
		    { "partner links projector wait", test_projector_wait },
		    { "partner links gate wait", test_gate_wait },
		    { "partner links gate ready", test_gate_ready },
		    { "partner links press", test_press },
		    { "partner links press same name", test_press_same_name },
		    { "partner links press twins", test_press_twins },
		    { "partner links gate shot", test_gate_shot },
		    { "partner links object", test_object },
		    { "partner links gate values", test_gate_values },
		    { "partner links world records", test_world_records },
		    { "partner links gel", test_gel },
		    { "partner links gel world records", test_gel_world_records },
		};
	}

	// partner link tests go here, in this file only.
	test_table_t partner_links_tests( ) noexcept {
		return make_table( tests );
	}
}
