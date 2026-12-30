#include "run/ghost.h"

#include "boards/boards.h"
#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "client_callbacks.h"
#include "cm_maps.h"
#include "demo_files/demo_runner.h"
#include "demos/demos.h"
#include "files.h"
#include "game_display.h"
#include "player_size.h"
#include "report.h"
#include "run/timer.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <new>
#include <system_error>

// the ghost: records each attempt, keeps the PB's on disk, and replays the run you race. its look is in
// ghost_look.cpp, the file and the replay maths in ghost_format.cpp.
namespace p2sr::ghost {
	namespace {
		// a time beats the best one when there is none yet, or it is faster.
		bool beats( std::int32_t ticks, std::int32_t best ) noexcept {
			return best == no_time || ticks < best;
		}

		// the demo of the board run it races.
		demo_state_t board_demo( void* client, const char* map, timer::comparison_t comparison, robot_t robot, char* path,
		                         std::size_t size ) {
			boards::Boards& boards = static_cast< Client* >( client )->get< boards::Boards >( );

			return demo_state( boards.run_demo( map, comparison, robot, path, size ) );
		}
	}

	demo_state_t demo_state( boards::run_status_t status ) noexcept {
		switch( status ) {
		case boards::run_status_t::ready:
			return demo_state_t::ready;

		case boards::run_status_t::downloading:
			return demo_state_t::downloading;

		case boards::run_status_t::no_demo:
			return demo_state_t::no_demo;

		case boards::run_status_t::unknown:
			return demo_state_t::unknown;

		default:
			return demo_state_t::failed;
		}
	}

	Ghost::Ghost( ) : Feature{ "pb_ghost", "race the run your splits compare against" } {
		row( "Challenge mode", "Ghost", "Races the run you compare against. A PB set while Ghost was off may have none." );
		off_by_default( );

		// it listens after the timer, which has judged an attempt when the ghost sees it end.
		needs< timer::Timer >( );
	}

	Ghost::~Ghost( ) {
		remove( );
	}

	void Ghost::install( ) {
		ghost_sources_t sources{ };
		sources.m_context = &client( );

		// what it follows, and where it draws.
		sources.m_events    = &events( );
		sources.m_timer     = &get< timer::Timer >( );
		sources.m_user_data = client( ).user_data( ).c_str( );
		sources.m_draw      = get< GameDisplay >( ).draws_world( ) ? &game( ).world_draw( ) : nullptr;

		// the player it stands beside, and the model it wears.
		sources.m_robot = engine_callback< &EngineBridge::robot >;
		sources.m_model = engine_callback< &EngineBridge::show_ghost_model >;

		// the run the splits compare against, unless it is the local PB; and whether that is the WR, in place of a
		// chosen run its board doesn't have.
		sources.m_run_demo         = &board_demo;
		sources.m_board_revision   = component_callback< &boards::Boards::runs_revision >;
		sources.m_record_stands_in = component_callback< &boards::Boards::record_stands_in >;

		if( !install( sources ) )
			fail( "there is no memory for its buffers or no room for its listeners" );
	}

	std::string Ghost::status( ) const {
		char text[ 200 ];
		status( text, sizeof( text ) );

		return std::string{ "ghost: " } + text + game( ).ghost_model_note( );
	}

	bool Ghost::install( const ghost_sources_t& sources ) {
		if( m_installed || !sources.m_events || !sources.m_user_data )
			return false;

		// both buffers up front: recording and replay never allocate.
		try {
			m_record.reserve( max_samples );
			m_ghost.reserve( max_samples );
		} catch( const std::bad_alloc& ) {
			m_record = { };
			m_ghost  = { };

			return false;
		}

		// our own copy of the folder's name, then the file worker.
		m_sources             = sources;
		m_user_data           = sources.m_user_data;
		m_sources.m_user_data = m_user_data.c_str( );
		m_stop                = false;

		try {
			m_worker = std::thread( &Ghost::work, this );
		} catch( const std::system_error& ) {
			return false;
		}

		// listen to the attempt's events, all of them or none.
		Events& events = *sources.m_events;
		m_installed    = true;

		const bool added =
		    events.add_listener< map_loaded_event_t >( member_callback< &Ghost::on_map_loaded >, this ) &&
		    events.add_listener< cm_timer_start_event_t >( member_callback< &Ghost::on_start >, this ) &&
		    events.add_listener< cm_timer_stop_event_t >( member_callback< &Ghost::on_stop >, this ) &&
		    events.add_listener< restart_event_t >( member_callback< &Ghost::on_restart >, this ) &&
		    events.add_listener< level_end_event_t >( member_callback< &Ghost::on_level_end >, this ) &&
		    events.add_listener< mode_changed_event_t >( member_callback< &Ghost::on_mode_changed >, this ) &&
		    events.add_listener< frame_event_t >( member_callback< &Ghost::on_frame >, this );
		if( !added ) {
			remove( );
			return false;
		}

		return true;
	}

	void Ghost::remove( ) {
		if( !m_installed )
			return;

		m_sources.m_events->remove_listeners( this );
		hide( );

		// queued writes still land: a PB set just before quitting keeps its ghost.
		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
		}

		m_wake.notify_all( );

		if( m_worker.joinable( ) )
			m_worker.join( );

		m_installed   = false;
		m_recording   = false;
		m_ghost_ready = false;
		m_record.clear( );
		m_ghost.clear( );
		m_jobs.clear( );
	}

	void Ghost::report( Report& report ) const {
		static constexpr const char* sources[]{ "local_pb", "board_pb", "world_record", "board_run" };

		const char* word = state_word( );

		if( on( ) && m_shown )
			word = "drawn";
		else if( on( ) )
			word = m_ghost_ready ? "ready" : "no_run";

		report.state( "pb_ghost", word );
		report.value( "source", sources[ static_cast< std::size_t >( m_race ) ] );

		if( !m_ghost_ready )
			return;

		report.value( "robot", robot_name( m_robot ) );
		report.value( "run_ticks", m_ghost_header.m_ticks );

		if( m_shown )
			report.value( "as", m_modelled ? "player_model" : "figure" );
	}

	void Ghost::post( job_t&& job ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_jobs.push_back( std::move( job ) );
		}

		m_wake.notify_one( );
	}

	// -- the file worker --

	// one job at a time, in the order they were posted.
	void Ghost::work( ) {
		for( ;; ) {
			// wait for the next job; stopping still does those left.
			job_t job;
			{
				std::unique_lock lock{ m_mutex };
				m_wake.wait( lock, [ this ] { return m_stop || !m_jobs.empty( ); } );

				if( m_jobs.empty( ) )
					return;

				job = std::move( m_jobs.front( ) );
				m_jobs.pop_front( );
				m_busy = true;
			}

			if( job.m_write )
				save_ghost( job );
			else if( job.m_demo )
				read_demo( job );
			else
				load_ghost( job );

			// a run that races has its way made here, never on the game thread.
			const bool races = !job.m_write || job.m_races;
			if( races )
				build_route( job.m_samples.data( ), job.m_samples.size( ), job.m_route );

			if( job.m_write && !job.m_error.empty( ) ) {
				const std::lock_guard lock{ m_mutex };
				copy_text( m_problem, job.m_error.c_str( ) );
			}

			// the game thread takes it from here (take_loaded).
			if( races ) {
				const std::lock_guard lock{ m_mutex };
				m_loaded = std::move( job );
				m_load_done.store( true, std::memory_order_release );
			}

			// done: flush( ) may be waiting for this.
			{
				const std::lock_guard lock{ m_mutex };
				m_busy = false;
			}

			m_idle.notify_all( );
		}
	}

	void Ghost::save_ghost( job_t& job ) {
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( job.m_path ).parent_path( ), error );

		const std::string bytes = write_ghost( job.m_header, job.m_samples.data( ), job.m_samples.size( ) );
		if( !write_file( job.m_path, bytes ) )
			job.m_error = "the ghost couldn't be written to " + job.m_path;
	}

	void Ghost::load_ghost( job_t& job ) {
		// no file is no ghost yet, not a problem.
		std::error_code missing;
		if( !std::filesystem::exists( std::filesystem::u8path( job.m_path ), missing ) )
			return;

		std::string bytes;
		if( !read_file( job.m_path, bytes ) ) {
			job.m_error = "ignored unreadable ghost: " + job.m_path;
			return;
		}

		// it has to read well, and be of the map it is named after.
		const std::string map = job.m_header.m_map;

		if( !read_ghost( bytes, job.m_header, job.m_samples, job.m_error ) )
			job.m_error = "ignored ghost (" + job.m_error + "): " + job.m_path;
		else if( map != job.m_header.m_map )
			job.m_error = std::string{ "ignored ghost for another map (" } + job.m_header.m_map + "): " + job.m_path;
	}

	// a board run's demo on the run's own clock, as the board run's splits (demos::read_run_positions): a single
	// player run from where its timer started, a coop run on the server's ticks. the other robot's demo of a coop run
	// never races: it isn't the player's track.
	void Ghost::read_demo( job_t& job ) {
		const std::string unreadable = std::string{ "the " } + race_label( job.m_race ) +
		                               "'s demo couldn't be read for the ghost";
		std::string bytes;

		if( !demos::read_demo( job.m_path, bytes ) ) {
			job.m_error = unreadable;
			return;
		}

		// whose track is it?
		const auto*   data     = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		const robot_t recorded = demos::recorded_robot( data, bytes.size( ) );
		if( job.m_robot != robot_t::none && recorded != robot_t::none && recorded != job.m_robot ) {
			job.m_error = std::string{ "the " } + race_label( job.m_race ) + "'s demo is the " +
			              robot_name( recorded ) + " player's, not " + robot_name( job.m_robot ) + "'s";

			return;
		}

		// where the player went, as samples.
		std::vector< demos::demo_position_t > positions;
		const bool                            chamber = find_cm_map( job.m_header.m_map ) != nullptr;

		if( !demos::read_run_positions( data, bytes.size( ), chamber, job.m_header.m_ticks, positions ) ||
		    demo_samples( positions.data( ), positions.size( ), job.m_samples ) == 0 )
			job.m_error = unreadable;
	}

	// a finished load becomes the ghost on the game thread, unless a newer
	// load or a new PB made it stale. copying into the reserved buffer never
	// allocates.
	void Ghost::take_loaded( ) {
		const std::lock_guard lock{ m_mutex };
		m_load_done.store( false, std::memory_order_relaxed );

		if( m_loaded.m_path.empty( ) || m_loaded.m_serial != m_load_serial.load( std::memory_order_relaxed ) )
			return;

		// a new PB races already: only its way was missing.
		if( m_loaded.m_write )
			take_route( );
		else if( !m_loaded.m_error.empty( ) )
			copy_text( m_problem, m_loaded.m_error.c_str( ) );
		else if( !m_loaded.m_samples.empty( ) && m_loaded.m_samples.size( ) <= m_ghost.capacity( ) ) {
			m_ghost.assign( m_loaded.m_samples.begin( ), m_loaded.m_samples.end( ) );
			m_ghost_header = m_loaded.m_header;
			m_ghost_ready  = true;
			m_cursor       = 0;
			take_route( );
		}

		m_loaded = { };
	}

	void Ghost::take_route( ) noexcept {
		std::swap( m_route, m_loaded.m_route );
		++m_run_revision;
	}

	void Ghost::flush( ) {
		{
			std::unique_lock lock{ m_mutex };
			m_idle.wait( lock, [ this ] { return m_jobs.empty( ) && !m_busy; } );
		}

		if( m_load_done.load( std::memory_order_acquire ) )
			take_loaded( );
	}

	// -- which run races --

	// the chamber's ghost file loads on the worker; the newest request wins.
	void Ghost::load_file( ) {
		drop( );
		m_race = race_t::local_pb;

		job_t job;
		job.m_path = ghost_path( m_user_data.c_str( ), m_map, timer::cm_category, m_robot );
		copy_text( job.m_header.m_map, m_map );
		job.m_serial = m_load_serial.fetch_add( 1, std::memory_order_relaxed ) + 1;
		post( std::move( job ) );
	}

	// a ghost still showing and a load on its way are of the run raced
	// before; the problem was too.
	void Ghost::drop( ) noexcept {
		m_ghost_ready = false;
		m_route.m_corners.clear( );
		m_demo_path.clear( );
		m_load_serial.fetch_add( 1, std::memory_order_relaxed );
		const std::lock_guard lock{ m_mutex };
		m_problem[ 0 ] = '\0';
	}

	// on the timer's comparison or PB or a board demo moving: the run the
	// splits compare against, from its demo, or the local PB's file.
	// each loads once.
	void Ghost::pick_ghost( ) {
		const timer::Timer* timer = m_sources.m_timer;
		if( !timer || std::strcmp( timer->map( ), m_map ) != 0 )
			return;

		race_t       race  = race_for( timer->comparison( ), timer->pb_from_board( ) );
		demo_state_t state = demo_state_t::unknown;
		char         path[ 512 ]{ };

		// the WR that stands in for the chosen run races under its own name.
		if( race == race_t::board_run && m_sources.m_record_stands_in &&
		    m_sources.m_record_stands_in( m_sources.m_context, m_map ) )
			race = race_t::world_record;

		if( race != race_t::local_pb && m_sources.m_run_demo )
			state = m_sources.m_run_demo( m_sources.m_context, m_map, race_comparison( race ), m_robot, path,
			                              sizeof( path ) );

		// the board run is the PB but has no demo to race (yet): the local
		// PB's ghost races meanwhile.
		if( race == race_t::board_pb && state != demo_state_t::ready )
			race = race_t::local_pb;

		m_demo_state = state;

		if( race == race_t::local_pb ) {
			if( m_race != race_t::local_pb || !m_demo_path.empty( ) )
				load_file( );

			return;
		}

		// the WR or a chosen run without its demo (yet): no ghost, and the
		// status says why.
		if( state != demo_state_t::ready ) {
			if( m_race != race || m_ghost_ready || !m_demo_path.empty( ) )
				drop( );

			m_race = race;
			return;
		}

		// already racing, or loading.
		if( m_race == race && m_demo_path == path )
			return;

		drop( );
		m_race      = race;
		m_demo_path = path;

		job_t job;
		job.m_demo            = true;
		job.m_race            = race;
		job.m_robot           = m_robot;
		job.m_path            = path;
		job.m_header.m_source = ghost_source_t::demo;
		job.m_header.m_ticks  = race == race_t::board_pb ? timer->pb_ticks( ) : timer->compare_ticks( );
		copy_text( job.m_header.m_map, m_map );
		copy_text( job.m_header.m_category, timer::cm_category );
		job.m_serial = m_load_serial.fetch_add( 1, std::memory_order_relaxed ) + 1;
		post( std::move( job ) );
	}

	void Ghost::set_robot( robot_t robot ) {
		m_robot        = robot;
		m_robots_mixed = m_recording && !m_record.empty( );
		hide( );
		load_file( );
		pick_ghost( );
	}

	// -- the game's events --

	void Ghost::on_map_loaded( const map_loaded_event_t& event ) {
		m_recording          = false;
		const bool restarted = event.m_map && std::strncmp( m_map, event.m_map, sizeof( m_map ) ) == 0;

		// a restart loads the same map again: the run racing there stays.
		if( restarted && m_ghost_ready )
			return;

		copy_text( m_map, event.m_map );
		m_ghost_ready = false;
		m_ghost.clear( );
		load_file( );

		// the compared run at once, not the PB until a frame picks it: an
		// attempt may start before that, and keeps the ghost it starts with.
		if( active( ) )
			pick_ghost( );
	}

	void Ghost::on_start( const cm_timer_start_event_t& event ) {
		if( !active( ) )
			return;

		m_record.clear( );
		m_recording    = true;
		m_start_tick   = event.m_tick;
		m_practice     = m_practice_mode;
		m_cursor       = 0;
		m_robots_mixed = false;
	}

	// the attempt ended: a finished PB becomes the ghost at once and is
	// written on the worker; anything else is dropped.
	void Ghost::on_stop( const cm_timer_stop_event_t& event ) {
		if( !m_recording )
			return;

		m_recording = false;

		// did it beat the client's own PB? the timer's listener ran first: it holds this attempt's time and
		// still the PB from before it. an attempt that doesn't count is never a PB.
		const timer::Timer* timer   = m_sources.m_timer;
		bool                counted = event.m_finished && !m_practice && timer;

		if( counted )
			counted = timer->state( ) == timer::timer_state_t::finished && timer->counts( ) &&
			          timer->ticks( ) == event.m_ticks;

		const bool local_pb = counted && beats( event.m_ticks, timer->local_pb_ticks( ) );

		// the recording of an attempt that controlled both robots is nobody's.
		if( !local_pb || m_record.empty( ) || m_robots_mixed ) {
			m_record.clear( );
			return;
		}

		// it races from now on while the ghost races the PB, unless the player's board run, still faster, is
		// the ghost. the WR or a chosen run stays.
		const bool beats_board = m_race == race_t::board_pb && beats( event.m_ticks, timer->pb_ticks( ) );
		const bool races       = m_race == race_t::local_pb || beats_board;

		ghost_header_t header{ };
		header.m_source = ghost_source_t::attempt;
		copy_text( header.m_map, m_map );
		copy_text( header.m_category, timer::cm_category );
		header.m_interval_per_tick = m_interval;
		header.m_ticks             = event.m_ticks;

		save_recording( header, races );

		if( races )
			race_recording( header );
		else
			m_record.clear( );
	}

	// a new PB's recording goes to the worker, which writes its file.
	void Ghost::save_recording( const ghost_header_t& header, bool races ) {
		// once per PB, not per frame: the write gets its own copy.
		job_t job;
		job.m_write  = true;
		job.m_races  = races;
		job.m_path   = ghost_path( m_user_data.c_str( ), m_map, timer::cm_category, m_robot );
		job.m_header = header;

		try {
			job.m_samples = m_record;
		} catch( const std::bad_alloc& ) {
			const std::lock_guard lock{ m_mutex };
			copy_text( m_problem, "the new PB's ghost couldn't be saved: out of memory" );
		}

		// a load still on its way is older than a PB that races.
		if( races )
			job.m_serial = m_load_serial.fetch_add( 1, std::memory_order_relaxed ) + 1;

		if( !job.m_samples.empty( ) )
			post( std::move( job ) );
	}

	// the recording is the ghost from now on.
	void Ghost::race_recording( const ghost_header_t& header ) {
		// both buffers are reserved to max_samples, so swapping keeps that.
		m_record.swap( m_ghost );
		m_record.clear( );
		m_ghost_header = header;
		m_ghost_ready  = true;
		m_cursor       = 0;
		m_race         = race_t::local_pb;
		m_demo_path.clear( );
	}

	void Ghost::on_restart( const restart_event_t& ) {
		m_recording = false;
	}

	void Ghost::on_level_end( const level_end_event_t& ) {
		m_recording = false;
	}

	void Ghost::on_mode_changed( const mode_changed_event_t& event ) {
		m_practice_mode = event.m_mode == run_mode_t::practice;

		if( m_recording )
			m_practice = m_practice || m_practice_mode;
	}

	void Ghost::on_frame( const frame_event_t& event ) {
		// switched off: this branch is the whole cost, after one frame that
		// takes a showing ghost away.
		if( !active( ) ) {
			if( m_shown )
				hide( );

			return;
		}

		if( m_load_done.load( std::memory_order_acquire ) )
			take_loaded( );

		// each robot has a ghost of its own.
		const robot_t robot = m_sources.m_robot ? m_sources.m_robot( m_sources.m_context ) : robot_t::none;
		if( robot != m_robot )
			set_robot( robot );

		// which run races: worked out again only when the timer's comparison or PB or a board demo moved. a ghost
		// racing now keeps racing to the end of the attempt; one still missing (its demo was downloading) joins the
		// attempt as soon as it is there. with the route line on, in Practice, both change at once.
		const std::uint32_t board_revision =
		    m_sources.m_board_revision ? m_sources.m_board_revision( m_sources.m_context ) : 0;
		const std::uint32_t timer_revision = m_sources.m_timer ? m_sources.m_timer->revision( ) : 0;

		const bool route_shows = m_needed.load( std::memory_order_relaxed ) && m_practice_mode;
		const bool stays       = m_recording && m_ghost_ready && !route_shows;
		const bool moved       = board_revision != m_board_revision || timer_revision != m_timer_revision;

		if( !stays && moved ) {
			m_board_revision = board_revision;
			m_timer_revision = timer_revision;
			pick_ghost( );
		}

		frame( *event.m_state, event.m_frame_time );
	}

	// -- each frame --

	std::int32_t Ghost::attempt_ticks( const game_state_t& state ) const noexcept {
		// a coop guest's starts at the host's tick, a savestate takes it back, and a watched demo's run seeks.
		const timer::Timer* timer = m_sources.m_timer;
		if( timer && timer->state( ) == timer::timer_state_t::running )
			return timer->ticks( );

		return m_recording ? state.m_tick - m_start_tick : 0;
	}

	void Ghost::frame( const game_state_t& state, float frame_time ) {
		const timer::Timer* timer    = m_sources.m_timer;
		const bool          counting = timer && timer->state( ) == timer::timer_state_t::running;
		if( !m_recording && !( counting && timer->watching( ) ) ) {
			hide( );
			return;
		}

		const std::int32_t tick = attempt_ticks( state );

		if( m_recording )
			record( state, tick );

		// the route line needs the run, not the ghost.
		if( !on( ) ) {
			hide( );
			return;
		}

		// is there a ghost of this map, and somewhere to draw it?
		if( !m_ghost_ready || !m_sources.m_draw || std::strcmp( m_ghost_header.m_map, m_map ) != 0 ) {
			hide( );
			return;
		}

		// where it is now, in step with the attempt's tick.
		m_clock = ghost_clock( m_clock, tick, frame_time, m_interval );
		vector_t position{ };
		vector_t angles{ };

		if( !sample_at( m_ghost.data( ), m_ghost.size( ), m_clock, m_cursor, position, angles ) ) {
			hide( );
			return;
		}

		// the trail behind it, faded by how far it is from the player's eyes.
		vector_t          trail[ trail_points ];
		const std::size_t trail_count = find_trail( trail );
		const float       opacity     = fade( state.m_player, position );
		m_sources.m_draw->clear( draw_layer_t::ghost );

		if( opacity > 0.0f )
			draw_trail( *m_sources.m_draw, position, trail, trail_count, opacity, m_race );

		// it moves as it did over the last step of the trail.
		vector_t velocity{ };

		if( trail_count > 0 && m_interval > 0.0f ) {
			const float rate = 1.0f / ( static_cast< float >( trail_step ) * m_interval );
			velocity         = { ( position.m_x - trail[ 0 ].m_x ) * rate, ( position.m_y - trail[ 0 ].m_y ) * rate,
			                     ( position.m_z - trail[ 0 ].m_z ) * rate };
		}

		// the player model where the game can draw it, else the figure.
		sample_t sample          = m_ghost[ m_cursor ];
		sample.m_position        = position;
		sample.m_angles          = angles;
		sample.m_airborne        = in_air( m_ghost.data( ), m_ghost.size( ), m_cursor );
		const player_pose_t pose = ghost_pose( sample, velocity, m_clock * m_interval, opacity, m_race );

		m_modelled = m_sources.m_model && m_sources.m_model( m_sources.m_context, &pose );
		if( !m_modelled && opacity > 0.0f )
			draw_figure( *m_sources.m_draw, position, angles, sample.m_ducked, opacity, m_race );

		// which run it is, over its head.
		m_labelled = label_shown( m_labelled, opacity );
		if( m_labelled )
			draw_label( *m_sources.m_draw, position, sample.m_ducked, m_race );

		m_at    = { tick, position, angles };
		m_shown = true;
		++m_drawn;
	}

	// one sample per tick of the local player; frames that repeat a tick
	// add nothing, frames that skip ticks just leave a gap.
	void Ghost::record( const game_state_t& state, std::int32_t tick ) {
		const player_state_t& player = state.m_player;
		if( !player.m_known || m_record.size( ) >= max_samples )
			return;

		if( !m_record.empty( ) && tick <= m_record.back( ).m_tick )
			return;

		m_record.push_back( { tick, player.m_position, player.m_angles, player.m_ducked, !player.m_grounded } );

		if( state.m_interval_per_tick > 0.0f )
			m_interval = state.m_interval_per_tick;
	}

	std::size_t Ghost::find_trail( vector_t ( &trail )[ trail_points ] ) const noexcept {
		// a copy of the cursor, so playing forward stays constant time.
		std::size_t cursor = m_cursor;
		std::size_t count  = 0;

		for( std::size_t point = 1; point <= trail_points; ++point ) {
			const double at = m_clock - static_cast< double >( point * trail_step );
			vector_t     ignored{ };

			if( at < m_ghost.front( ).m_tick ||
			    !sample_at( m_ghost.data( ), m_ghost.size( ), at, cursor, trail[ count ], ignored ) )
				break;

			++count;
		}

		return count;
	}

	float Ghost::fade( const player_state_t& player, const vector_t& position ) noexcept {
		m_apart = -1.0f;

		if( !player.m_known )
			return 1.0f;

		// feet to feet for the status, eyes to its middle for the look.
		const float x    = position.m_x - player.m_position.m_x;
		const float y    = position.m_y - player.m_position.m_y;
		const float feet = position.m_z - player.m_position.m_z;
		const float eyes = feet + middle_height - ( player.m_ducked ? ducked_eye_height : eye_height );
		m_apart          = std::sqrt( x * x + y * y + feet * feet );

		return ghost_opacity( std::sqrt( x * x + y * y + eyes * eyes ) );
	}

	// off, between attempts or on another map: the layer is cleared once.
	void Ghost::hide( ) noexcept {
		if( m_shown && m_sources.m_draw )
			m_sources.m_draw->clear( draw_layer_t::ghost );

		if( m_shown && m_modelled )
			m_sources.m_model( m_sources.m_context, nullptr );

		m_shown    = false;
		m_modelled = false;
		m_labelled = false;
		m_clock    = -1.0e9;
	}

	void Ghost::why_missing( char* buffer, std::size_t size ) const noexcept {
		// the last load's problem; the worker writes it.
		{
			const std::lock_guard lock{ m_mutex };
			if( m_problem[ 0 ] ) {
				std::snprintf( buffer, size, "%s", m_problem );
				return;
			}
		}

		// "no orange ghost": coop has one of each.
		const char* robot = robot_name( m_robot );
		const char* space = robot[ 0 ] ? " " : "";
		const char* map   = m_map[ 0 ] ? m_map : "this map";

		if( m_race != race_t::world_record && m_race != race_t::board_run ) {
			std::snprintf( buffer, size, "no %s%sghost for %s yet", robot, space, map );
			return;
		}

		// the compared run's demo isn't there (yet).
		static constexpr const char* reasons[]{ "the boards don't know the run yet", "its demo is downloading",
		                                        "its demo is loading", "it has no demo on the board",
		                                        "its demo couldn't be downloaded" };
		std::snprintf( buffer, size, "no %s%s%s ghost for %s: %s", robot, space, race_label( m_race ), map,
		               reasons[ static_cast< std::size_t >( m_demo_state ) ] );
	}

	void Ghost::status( char* buffer, std::size_t size ) const noexcept {
		if( !buffer || size == 0 )
			return;

		// where it is, while it shows.
		char drawing[ 160 ]{ };

		if( !m_sources.m_draw )
			copy_text( drawing, "; not drawn: no UI" );
		else if( m_shown ) {
			// how far from the player it is, for the game tests.
			char apart[ 32 ]{ };

			if( m_apart >= 0.0f )
				std::snprintf( apart, sizeof( apart ), ", %.0f units from you", static_cast< double >( m_apart ) );

			std::snprintf( drawing, sizeof( drawing ), "; racing it now, %d ticks in at (%.0f, %.0f, %.0f)%s%s",
			               static_cast< int >( m_at.m_tick ), static_cast< double >( m_at.m_position.m_x ),
			               static_cast< double >( m_at.m_position.m_y ), static_cast< double >( m_at.m_position.m_z ),
			               apart, m_modelled ? ", as the player model" : ", as the figure" );
		}

		if( !on( ) ) {
			std::snprintf( buffer, size, "off" );
			return;
		}

		// why nothing races, or what went wrong with the last load or write.
		bool problem{ };
		{
			const std::lock_guard lock{ m_mutex };
			problem = m_problem[ 0 ] != '\0';
		}

		if( problem || !m_ghost_ready ) {
			char missing[ 200 ];
			why_missing( missing, sizeof( missing ) );
			std::snprintf( buffer, size, "%s%s", missing, drawing );
			return;
		}

		// "blue PB ghost": coop has one of each.
		static constexpr const char* sources[]{ "", ", from your board run's demo", ", from the WR's demo",
		                                        ", from the board run's demo" };
		const char*                  robot = robot_name( m_robot );
		std::snprintf( buffer, size, "%s%s%s ghost for %s, %u samples, %d ticks%s%s", robot, robot[ 0 ] ? " " : "",
		               race_label( m_race ), m_ghost_header.m_map, static_cast< unsigned >( m_ghost.size( ) ),
		               static_cast< int >( m_ghost_header.m_ticks ), sources[ static_cast< std::size_t >( m_race ) ],
		               drawing );
	}
}
