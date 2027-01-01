#include "test_drive.h"

#include "callback.h"
#include "console.h"
#include "recorded_partner.h"
#include "runner_way.h"
#include "server/entities.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <system_error>

// how the test mode drives a player: a drive reads its demo, starts with the next level of its map and
// follows its run each frame. how it is measured is in drive_report.cpp.
namespace p2sr::recorded_partner {
	// -- set up --

	TestDrive::TestDrive( ) : SelfAdding{ "test_drive", stage_t::run } {
		// it starts with the partner's clock, so the partner hears of a level first.
		after< RecordedPartner >( );
	}

	TestDrive::~TestDrive( ) {
		remove( );
	}

	bool TestDrive::install( const test_drive_sources_t& sources ) {
		remove( );

		// what it can't do without.
		if( !sources.m_events || !sources.m_player )
			return false;

		if( !sources.m_replay.m_set_source || !sources.m_replay.m_teleport || !sources.m_replay.m_run )
			return false;

		m_sources = sources;
		use_sources( );

		for( drive_t& drive : m_drives ) {
			drive.m_replay.set_gives_way( false );

			// it stands in for a person: it plays its run, never waiting
			// (unless told to adapt( )).
			drive.m_replay.set_exact( true );
		}

		// the events it follows.
		Events& events = *sources.m_events;
		m_installed    = events.add_listener< map_loaded_event_t >( member_callback< &TestDrive::on_map_loaded >, this ) &&
		              events.add_listener< level_start_event_t >( member_callback< &TestDrive::on_level_start >, this ) &&
		              events.add_listener< frame_event_t >( member_callback< &TestDrive::on_frame >, this ) &&
		              events.add_listener< portal_placed_event_t >( member_callback< &TestDrive::on_portal >, this ) &&
		              events.add_listener< cm_timer_start_event_t >( member_callback< &TestDrive::on_timer_start >, this ) &&
		              events.add_listener< entity_input_event_t >( member_callback< &TestDrive::on_input >, this );

		if( !m_installed )
			remove( );

		return m_installed;
	}

	void TestDrive::remove( ) {
		stop( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		for( drive_t& drive : m_drives )
			drive.m_replay.set_sources( { }, "test_drive" );

		m_installed = false;
		m_sources   = { };
		m_watch     = { };
	}

	// a person walks round the partner: their body never stands for it, or the two could stand for each other for good.
	// one who is to be in its way does stand for it.
	void TestDrive::use_sources( ) {
		replay_sources_t sources = m_sources.m_replay;
		if( !m_in_way )
			sources.m_players_collide = []( void* ) { return false; };

		for( drive_t& drive : m_drives )
			drive.m_replay.set_sources( sources, "test_drive" );
	}

	// -- what the test asks for --

	bool TestDrive::drive( std::int32_t slot, const std::string& path, std::int32_t run_ticks,
	                       const std::string& other ) {
		if( !m_installed || ( slot != 0 && slot != 1 ) ) {
			console_print( "[p2sr] test_drive: player %d can't be driven (0 or 1)\n", slot );
			return false;
		}

		std::error_code error;

		if( !std::filesystem::is_regular_file( std::filesystem::u8path( path ), error ) ) {
			console_print( "[p2sr] test_drive: no demo at %s, so player %d isn't driven\n", path.c_str( ), slot );
			return false;
		}

		run_files_t files{ };
		files.m_path  = path;
		files.m_other = other;
		files.m_ticks = run_ticks;

		// only a drive with a body has links, which need the game's maps.
		if( m_adapt && m_sources.m_game_root )
			files.m_game_root = m_sources.m_game_root( );

		// read on a thread of its own.
		drive_t& drive = m_drives[ slot ];
		drive.m_replay.load( files, slot );
		drive.m_run_ticks = run_ticks;
		drive.m_shared    = false;
		drive.m_full_run  = false;
		drive.m_checked   = -1;
		drive.m_compared  = { };
		console_print( "[p2sr] test_drive: player %d reads %s, its run %d ticks long%s\n", slot, path.c_str( ),
		               run_ticks, run_ticks > 0 ? "" : " (not known)" );

		return true;
	}

	bool TestDrive::play_level( std::int32_t slot, replay_demo_t& demo, std::int32_t level_tick ) {
		if( !m_installed || ( slot != 0 && slot != 1 ) )
			return false;

		// its clock is the partner's by itself: both halves have the same server ticks.
		drive_t& drive = m_drives[ slot ];
		drive.m_replay.clear( );
		drive.m_replay.use( demo, slot );
		drive.m_run_ticks = 0;
		drive.m_shared    = true;
		drive.m_full_run  = true;
		drive.m_checked   = -1;
		drive.m_compared  = { };

		if( !drive.m_replay.ready( ) )
			return false;

		tell_run( drive );

		if( level_tick >= 0 )
			begin( drive, { drive.m_replay.demo( ).m_map, level_tick } );

		return true;
	}

	bool TestDrive::hold( std::int32_t slot, std::int32_t into, std::int32_t ticks ) {
		const bool driven = m_installed && ( slot == 0 || slot == 1 );

		if( !driven || into < 0 || ticks <= 0 ) {
			console_print( "[p2sr] test_drive: player %d can't wait %d ticks at %d into its run\n", slot, ticks, into );
			return false;
		}

		drive_t& drive     = m_drives[ slot ];
		drive.m_hold_into  = into;
		drive.m_hold_ticks = ticks;

		// now, or once its demo is read.
		if( drive.m_replay.ready( ) )
			apply_hold( drive );

		return true;
	}

	bool TestDrive::miss( std::int32_t slot, std::int32_t into, std::int32_t back, std::int32_t again ) {
		const bool driven    = m_installed && ( slot == 0 || slot == 1 );
		const bool by_itself = driven && back < 0 && m_drives[ slot ].m_replay.may_go_back( );

		if( !driven || into < 0 || ( back < 0 && !by_itself ) || back > into || again > back ) {
			console_print( "[p2sr] test_drive: player %d can't miss at %d into its run and go on from %d\n", slot, into,
			               back );
			return false;
		}

		miss_t& miss = m_drives[ slot ].m_miss;
		miss.m_into  = into;
		miss.m_back  = back;
		miss.m_again = again;
		console_print( "[p2sr] test_drive: player %d will miss at %d into its run, and go on from %d\n", slot, into,
		               back );

		return true;
	}

	void TestDrive::adapt( bool adapt ) {
		m_adapt = adapt;

		for( drive_t& drive : m_drives )
			drive.m_replay.set_exact( !adapt );

		console_print( "[p2sr] test_drive: the driven players %s\n",
		               adapt ? "have a body" : "are placed on their runs' own clocks" );
	}

	void TestDrive::recover( bool recovers ) {
		for( drive_t& drive : m_drives )
			drive.m_replay.set_recovers( recovers );

		console_print( "[p2sr] test_drive: the driven players %s\n",
		               recovers ? "go back in their run when they have to" : "never go back in their run by themselves" );
	}

	void TestDrive::stand_in_way( bool in_way ) {
		m_in_way = in_way;
		use_sources( );

		console_print( "[p2sr] test_drive: the driven players %s\n",
		               in_way ? "stand in the partner's way" : "keep out of the partner's way" );
	}

	void TestDrive::swap_portals( bool swap ) {
		for( drive_t& drive : m_drives )
			drive.m_replay.set_swap_portals( swap );

		console_print( "[p2sr] test_drive: the driven players shoot each portal with %s button\n",
		               swap ? "the other" : "its own" );
	}

	void TestDrive::apply_hold( drive_t& drive ) {
		if( drive.m_hold_into < 0 )
			return;

		const std::int32_t tick = drive.m_replay.demo( ).m_run_start + drive.m_hold_into;
		drive.m_replay.hold( tick, drive.m_hold_ticks );
		console_print( "[p2sr] test_drive: player %d waits %d ticks at run tick %d (%d into the run)\n",
		               drive.m_replay.slot( ), drive.m_hold_ticks, tick, drive.m_hold_into );
		drive.m_hold_into = -1;
	}

	void TestDrive::stop( ) {
		for( drive_t& drive : m_drives ) {
			if( drive.m_replay.started( ) && !drive.m_compared.m_reported )
				print_comparison( drive );

			if( drive.m_replay.slot( ) >= 0 )
				console_print( "[p2sr] test_drive: player %d has its own controls again\n", drive.m_replay.slot( ) );

			drive.m_replay.clear( );
			drive.m_run_ticks = 0;
			drive.m_shared    = false;
			drive.m_full_run  = false;
			drive.m_miss      = { };
		}
	}

	// -- a drive's start --

	namespace {
		const char* player_name( robot_t robot ) noexcept {
			if( robot == robot_t::blue )
				return "blue";

			return robot == robot_t::orange ? "orange" : "single player";
		}
	}

	void TestDrive::take( drive_t& drive ) {
		const std::int32_t slot = drive.m_replay.slot( );

		if( !drive.m_replay.take( ) ) {
			console_print( "[p2sr] test_drive: player %d's demo couldn't be read as a demo with inputs and positions, "
			               "so it isn't driven\n",
			               slot );
			drive.m_replay.clear( );
			return;
		}

		tell_run( drive );
	}

	// what was read.
	void TestDrive::tell_run( drive_t& drive ) {
		const replay_demo_t& demo   = drive.m_replay.demo( );
		const char*          runner = demo.m_runner[ 0 ] ? demo.m_runner : "a runner";
		const char*          start  = demo.m_timer_start >= 0 ? "its timer's start" : "no timer in the demo";

		console_print( "[p2sr] test_drive: player %d plays %s's demo of %s (%s) from the next level start of it: %zu "
		               "commands, its run from server tick %d (%s) to %d, "
		               "its commands %d ticks late, %zu pings and taunts, %zu drops\n",
		               drive.m_replay.slot( ), runner, demo.m_map, player_name( demo.m_robot ), demo.m_commands.size( ), demo.m_run_start,
		               start, drive.m_replay.last_command( ), demo.m_lag > 0 ? demo.m_lag : 0, demo.m_signals.size( ),
		               demo.m_drops.size( ) );
		apply_hold( drive );
	}

	// a drive starts on its demo's map and lets go on any other. the
	// recorded partner's player stays the partner's.
	void TestDrive::begin( drive_t& drive, const level_start_event_t& event ) {
		Replay&            replay = drive.m_replay;
		const std::int32_t slot   = replay.slot( );

		if( replay.done( ) )
			take( drive );

		if( !replay.ready( ) ) {
			if( slot >= 0 )
				console_print( "[p2sr] test_drive: player %d's demo isn't read yet at the level's start, so it waits "
				               "for the next one\n",
				               slot );

			return;
		}

		// is this its map, and its player free?
		if( !event.m_map || std::strcmp( event.m_map, replay.demo( ).m_map ) != 0 ) {
			replay.release( );
			return;
		}

		if( m_sources.m_partner_slot && m_sources.m_partner_slot( m_sources.m_replay.m_context ) == slot ) {
			console_print( "[p2sr] test_drive: player %d is the recorded partner's, so it isn't driven\n", slot );
			replay.release( );
			return;
		}

		// from here, or from where our timer starts. an instant restart can come back to after a full run's start.
		const std::int32_t started = drive.m_full_run ? drive.m_start.tick( ) : -1;
		const std::int32_t from    = started >= 0 ? started : event.m_tick;
		const bool         waits   = m_sources.m_run_start_waits && m_sources.m_run_start_waits( m_sources.m_replay.m_context );

		if( !replay.start( waits ? starts_later : from ) ) {
			console_print( "[p2sr] test_drive: player %d's controls can't be taken over in this game, so it isn't "
			               "driven\n",
			               slot );
			replay.clear( );
			return;
		}

		// nothing is measured yet, and it lives.
		drive.m_miss.m_dead   = false;
		drive.m_miss.m_falls  = false;
		drive.m_miss.m_stands = false;
		drive.m_room_until    = -1;
		drive.m_checked       = -1;
		drive.m_compared      = { };
		drive.m_time          = 0.0f;
		drive.m_drawn         = -1.0;
		drive.m_server_tick   = -1;
		drive.m_frames.clear( );
		drive.m_frames.reserve( max_frames );
		console_print( "[p2sr] test_drive: player %d drives from level start tick %d, the run's server tick %d\n", slot,
		               event.m_tick, replay.demo( ).m_run_start );
	}

	// without the run's time, the recorded partner's clock when it plays the
	// same run on the map and had the run's timer last (take_timer).
	void TestDrive::share_clock( drive_t& drive, const char* map ) {
		if( drive.m_shared || drive.m_run_ticks > 0 )
			return;

		// the partner's, once it plays there.
		std::int32_t run_start{ };
		std::int32_t timer_seen{ };
		std::int32_t last_command{ };

		if( !m_sources.m_partner_clock ||
		    !m_sources.m_partner_clock( m_sources.m_replay.m_context, map, run_start, timer_seen, last_command ) )
			return;

		drive.m_shared = true;

		// does it know the start any better, and is it of the same run?
		const replay_demo_t& demo = drive.m_replay.demo( );

		if( demo.m_timer_start >= 0 && ( timer_seen <= demo.m_timer_seen || run_start == demo.m_run_start ) )
			return;

		if( !same_run( drive.m_replay.last_command( ), last_command ) ) {
			console_print( "[p2sr] test_drive: player %d's demo isn't of the recorded partner's run (last commands at "
			               "%d and %d), so it keeps its own start\n",
			               drive.m_replay.slot( ), drive.m_replay.last_command( ), last_command );
			return;
		}

		console_print( "[p2sr] test_drive: player %d's run starts with the recorded partner's at server tick %d (its "
		               "own was %d)\n",
		               drive.m_replay.slot( ), run_start, drive.m_replay.demo( ).m_run_start );
		drive.m_replay.set_run_start( run_start );
	}

	// -- a player who misses, or died --

	std::int32_t tick_near( const replay_demo_t& demo, const vector_t& place ) noexcept {
		std::int32_t nearest{ demo.m_run_start };
		float        least{ ( std::numeric_limits< float >::max )( ) };

		for( const demos::demo_moment_t& moment : demo.m_moments ) {
			if( moment.m_tick < demo.m_run_start || !on_floor( demo, moment.m_tick ) )
				continue;

			if( apart( moment.m_position, place ) <= ready_reach )
				return moment.m_tick;

			// a respawn is a tube over the floor.
			const float across = std::hypot( moment.m_position.m_x - place.m_x, moment.m_position.m_y - place.m_y );

			if( across < least ) {
				least   = across;
				nearest = moment.m_tick;
			}
		}

		return nearest;
	}

	std::int32_t out_of_way( const replay_demo_t& demo, std::int32_t tick, std::int32_t partner ) noexcept {
		for( ; tick > demo.m_run_start; --tick ) {
			const bool in_way = was_near( demo.m_runner_moments, partner, partner + make_room_ticks, place_at( demo, tick ),
			                              make_room_reach );

			if( on_floor( demo, tick ) && !in_way )
				return tick;
		}

		return demo.m_run_start;
	}

	std::int32_t run_respawn( const replay_demo_t& demo, std::int32_t died_at ) noexcept {
		for( const std::int32_t death : demo.m_deaths ) {
			const std::int32_t respawn = respawn_after( demo, death );

			if( respawn > death && died_at >= death - outcome_late && died_at < respawn )
				return respawn;
		}

		return none;
	}

	// one who died isn't followed. back from it, it goes on from its run's respawn when that died there too, else from
	// where its run was there.
	bool TestDrive::lives( drive_t& drive, const player_state_t& player ) {
		const replay_sources_t& game = m_sources.m_replay;
		std::int64_t            life{ sdk::LIFE_ALIVE };

		if( game.m_field )
			game.m_field( game.m_context, drive.m_replay.slot( ) + 1, "m_lifeState", life );

		if( life != sdk::LIFE_ALIVE || !player.m_known ) {
			drive.m_miss.m_dead = drive.m_miss.m_dead || life != sdk::LIFE_ALIVE;
			return !drive.m_miss.m_dead;
		}

		if( !drive.m_miss.m_dead )
			return true;

		drive.m_miss.m_dead   = false;
		drive.m_miss.m_falls  = false;
		drive.m_miss.m_stands = false;

		const std::int32_t respawn = run_respawn( drive.m_replay.demo( ), drive.m_replay.whole_tick( ) );

		if( respawn >= 0 && drive.m_replay.put_back( respawn ) ) {
			console_print( "[p2sr] test_drive: player %d died where its run did, and goes on from its respawn at run "
			               "tick %d\n",
			               drive.m_replay.slot( ), respawn );
			return true;
		}

		stand_again( drive, tick_near( drive.m_replay.demo( ), player.m_position ) );

		return true;
	}

	void TestDrive::fall( drive_t& drive, std::int32_t server_tick, const player_state_t& player ) {
		miss_t&            miss  = drive.m_miss;
		const std::int32_t start = drive.m_replay.demo( ).m_run_start;

		// does it miss now?
		if( miss.m_into >= 0 && drive.m_replay.whole_tick( ) >= start + miss.m_into ) {
			miss.m_into   = -1;
			miss.m_landed = -1;
			miss.m_falls  = drive.m_replay.let_fall( server_tick );
			console_print( "[p2sr] test_drive: player %d %s at run tick %d\n", drive.m_replay.slot( ),
			               miss.m_falls ? "is let fall" : "can't be let fall", drive.m_replay.whole_tick( ) );

			// one that may go back gets up by itself.
			miss.m_falls = miss.m_falls && miss.m_back >= 0;
			return;
		}

		// it stood there long enough: back further, once.
		if( miss.m_stands && drive.m_replay.whole_tick( ) > start + miss.m_back ) {
			miss.m_stands   = false;
			const bool back = drive.m_replay.put_back( start + miss.m_again );
			console_print( "[p2sr] test_drive: player %d %s run tick %d\n", drive.m_replay.slot( ),
			               back ? "goes back further, to" : "can't go back further, to", start + miss.m_again );
			return;
		}

		if( !miss.m_falls || !player.m_grounded )
			return;

		if( miss.m_landed < 0 )
			miss.m_landed = server_tick;

		if( server_tick - miss.m_landed < lie_ticks )
			return;

		miss.m_falls  = false;
		miss.m_stands = miss.m_again >= 0;
		stand_again( drive, start + miss.m_back );
	}

	void TestDrive::stand_again( drive_t& drive, std::int32_t tick ) {
		const bool back = drive.m_replay.put_back( tick );

		if( back )
			drive.m_replay.hold( tick, stand_ticks, true );

		console_print( "[p2sr] test_drive: player %d %s run tick %d\n", drive.m_replay.slot( ),
		               back ? "stands on its run again, at" : "can't go on from", tick );
	}

	// the partner waits for it to get out of its way: as a person would, it goes back to where its run last stood clear of
	// the partner's next steps, and comes on once they had time for them.
	void TestDrive::make_room( drive_t& drive, std::int32_t server_tick ) {
		Replay&            replay  = drive.m_replay;
		void*              context = m_sources.m_replay.m_context;
		const std::int32_t blocked = m_sources.m_partner_blocked ? m_sources.m_partner_blocked( context ) : -1;

		if( blocked < 0 || m_in_way || !replay.recovers( ) || replay.fell( ) != body_reason_t::none ||
		    server_tick < drive.m_room_until )
			return;

		const std::int32_t tick = out_of_way( replay.demo( ), replay.whole_tick( ), blocked );

		if( !replay.put_back( tick ) )
			return;

		replay.hold( tick, make_room_ticks, true );
		drive.m_room_until = server_tick + 2 * make_room_ticks;
		console_print( "[p2sr] test_drive: player %d makes room for the partner, from run tick %d to %d\n", replay.slot( ),
		               replay.whole_tick( ), tick );
	}

	// -- the events --

	void TestDrive::on_map_loaded( const map_loaded_event_t& ) {
		for( drive_t& drive : m_drives ) {
			// it isn't placed across the load either.
			if( drive.m_full_run )
				drive.m_replay.release( );

			drive.m_start = { };
		}
	}

	void TestDrive::on_level_start( const level_start_event_t& event ) {
		for( drive_t& drive : m_drives )
			begin( drive, event );
	}

	void TestDrive::on_frame( const frame_event_t& event ) {
		if( !event.m_state )
			return;

		for( drive_t& drive : m_drives )
			play( drive, *event.m_state, event.m_frame_time );

		watch_partner( *event.m_state );
	}

	// as the partner: its clock starts with the level's run, and the level's end lets it go.
	bool TestDrive::follows_level( drive_t& drive, std::int32_t server_tick ) {
		Replay&    replay  = drive.m_replay;
		void*      context = m_sources.m_replay.m_context;
		const bool waits   = m_sources.m_run_start_waits && m_sources.m_run_start_waits( context );

		const std::int32_t started = drive.m_start.sees( waits, server_tick, replay.demo( ).m_run_start );

		if( started >= 0 )
			replay.timer_started( started );

		if( !m_sources.m_level_over || !m_sources.m_level_over( context ) )
			return true;

		console_print( "[p2sr] test_drive: player %d is let go at the level's end, at server tick %d\n", replay.slot( ),
		               server_tick );
		print_comparison( drive );
		replay.release( );

		return false;
	}

	// one frame of a drive.
	void TestDrive::play( drive_t& drive, const game_state_t& state, float frame_time ) {
		Replay& replay  = drive.m_replay;
		void*   context = m_sources.m_replay.m_context;

		if( replay.done( ) )
			take( drive );

		if( !replay.started( ) || !replay.ready( ) )
			return;

		if( drive.m_full_run && !follows_level( drive, state.m_tick ) )
			return;

		// the run's clock.
		share_clock( drive, state.m_map );

		if( m_sources.m_timer_ticks )
			replay.timer_ticks( state.m_tick, m_sources.m_timer_ticks( context ) );

		// once a server tick, the player against the run.
		const player_state_t player = m_sources.m_player( context, replay.slot( ) );
		drive.m_time += frame_time;

		if( !lives( drive, player ) )
			return;

		fall( drive, state.m_tick, player );
		make_room( drive, state.m_tick );

		if( state.m_tick != drive.m_last_compared && replay.fell( ) == body_reason_t::none ) {
			check( drive, state.m_tick, player );
			compare( drive, state.m_tick, player );
			drive.m_last_compared = state.m_tick;
		}

		// its shots wait for the other player going into their pair, as
		// the partner's do.
		replay.set_watched( m_sources.m_player( context, 1 - replay.slot( ) ) );

		const follow_t followed = replay.follow( state.m_tick, player );

		if( followed == follow_t::failed ) {
			console_print( "[p2sr] test_drive: player %d can't be placed on its run in this game, so its drive "
			               "stopped\n",
			               replay.slot( ) );
			return;
		}

		// the frame drawn last, and the view for the next.
		sample( drive, state.m_tick, player );
		drive.m_drawn = replay.view( state.m_tick, frame_time );

		if( followed == follow_t::ended ) {
			console_print( "[p2sr] test_drive: player %d's run has ended at %.1f %.1f %.1f (%u teleports, %u drops "
			               "placed)\n",
			               replay.slot( ), static_cast< double >( player.m_position.m_x ),
			               static_cast< double >( player.m_position.m_y ),
			               static_cast< double >( player.m_position.m_z ), replay.jumps( ), replay.placed_drops( ) );
			print_comparison( drive );
		}
	}

	// the run's time is ours: it starts where our timer starts.
	void TestDrive::on_timer_start( const cm_timer_start_event_t& event ) {
		for( drive_t& drive : m_drives ) {
			if( drive.m_replay.started( ) && drive.m_replay.ready( ) )
				drive.m_replay.timer_started( event.m_tick );
		}
	}

	void TestDrive::on_portal( const portal_placed_event_t& event ) {
		for( drive_t& drive : m_drives )
			drive.m_replay.portal( event );
	}

	// what a driven player's run did, heard in our game.
	void TestDrive::on_input( const entity_input_event_t& event ) {
		for( drive_t& drive : m_drives )
			drive.m_replay.heard( event.m_target_name, event.m_input_name, event.m_parameter, event.m_tick );
	}
}
