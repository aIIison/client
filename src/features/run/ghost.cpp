#include "run/ghost.h"

#include "cm_maps.h"
#include "demo_files/demo_runner.h"
#include "files.h"
#include "text.h"
#include "run/timer.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <new>
#include <system_error>

namespace p2sr::ghost {
	namespace {
		// the player's eyes over its feet standing and ducked, and the
		// ghost's middle, where its distance is measured to.
		constexpr float standing_eye_height{ 64.0f };
		constexpr float ducked_eye_height{ 28.0f };
		constexpr float ghost_middle{ 36.0f };

		// the WR's colour: the theme's gold (#F2C14E, src/ui/theme/README.md),
		// the colour of a gold split.
		constexpr std::uint32_t gold_colour{ 0xFFF2C14Eu };
	}

	Ghost::~Ghost( ) {
		remove( );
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

		m_sources             = sources;
		m_user_data           = sources.m_user_data;
		m_sources.m_user_data = m_user_data.c_str( );
		m_stop                = false;
		try {
			m_worker = std::thread( [ this ] { work( ); } );
		} catch( const std::system_error& ) {
			return false;
		}

		Events& events = *sources.m_events;
		m_installed    = true;

		const bool ok = events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) &&
		                events.add_listener< cm_timer_start_event_t >( &on_start, this ) &&
		                events.add_listener< cm_timer_stop_event_t >( &on_stop, this ) &&
		                events.add_listener< restart_event_t >( &on_restart, this ) &&
		                events.add_listener< level_end_event_t >( &on_level_end, this ) &&
		                events.add_listener< mode_changed_event_t >( &on_mode_changed, this ) &&
		                events.add_listener< frame_event_t >( &on_frame, this );
		if( !ok ) {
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
			std::lock_guard lock{ m_mutex };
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

	void Ghost::post( job_t&& job ) {
		{
			std::lock_guard lock{ m_mutex };
			m_jobs.push_back( std::move( job ) );
		}

		m_wake.notify_one( );
	}

	// the file worker: one job at a time, in the order they were posted.
	void Ghost::work( ) {
		for( ;; ) {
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

			if( job.m_write ) {
				std::error_code error;
				std::filesystem::create_directories( std::filesystem::u8path( job.m_path ).parent_path( ), error );

				if( !write_file( job.m_path,
				                 write_ghost( job.m_header, job.m_samples.data( ), job.m_samples.size( ) ) ) )
					job.m_error = "the ghost couldn't be written to " + job.m_path;

				std::lock_guard lock{ m_mutex };

				if( !job.m_error.empty( ) )
					copy_text( m_problem, job.m_error.c_str( ) );
			}
			else if( job.m_demo ) {
				read_demo( job );
				std::lock_guard lock{ m_mutex };
				m_loaded = std::move( job );
				m_load_done.store( true, std::memory_order_release );
			}
			else {
				// no file is no ghost yet, not a problem.
				std::string     bytes;
				std::error_code missing;

				const bool exists = std::filesystem::exists( std::filesystem::u8path( job.m_path ), missing );
				if( exists && read_file( job.m_path, bytes ) ) {
					const std::string map = job.m_header.m_map;

					if( !read_ghost( bytes, job.m_header, job.m_samples, job.m_error ) )
						job.m_error = job.m_path + ": " + job.m_error + "; it is ignored";
					else if( map != job.m_header.m_map )
						job.m_error = job.m_path + ": the ghost is for " + job.m_header.m_map + "; it is ignored";
				}
				else if( exists ) {
					job.m_error = job.m_path + " can't be read; it is ignored";
				}

				std::lock_guard lock{ m_mutex };
				m_loaded = std::move( job );
				m_load_done.store( true, std::memory_order_release );
			}

			{
				std::lock_guard lock{ m_mutex };
				m_busy = false;
			}

			m_idle.notify_all( );
		}
	}

	// a board run's demo on the run's own clock, as the board run's splits
	// (demos::read_run_positions): a single player run from where its timer
	// started, a coop run on its commands' ticks. the other
	// robot's demo of a coop run never races: it isn't the player's track.
	void Ghost::read_demo( job_t& job ) {
		const std::string unreadable = std::string{ "the " } + race_label( job.m_race ) +
		                               "'s demo couldn't be read for the ghost";
		std::string bytes;

		if( !read_file( job.m_path, bytes ) ) {
			job.m_error = unreadable;
			return;
		}

		const auto*   data     = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		const robot_t recorded = demos::recorded_robot( data, bytes.size( ) );
		if( job.m_robot != robot_t::none && recorded != robot_t::none && recorded != job.m_robot ) {
			job.m_error = std::string{ "the " } + race_label( job.m_race ) + "'s demo is the " +
			              robot_name( recorded ) + " player's, not " + robot_name( job.m_robot ) + "'s";

			return;
		}

		std::vector< demos::demo_position_t > positions;

		if( !demos::read_run_positions( data, bytes.size( ), find_cm_map( job.m_header.m_map ) != nullptr,
		                                job.m_header.m_ticks, positions ) ||
		    demo_samples( positions.data( ), positions.size( ), job.m_samples ) == 0 )
			job.m_error = unreadable;
	}

	// a finished load becomes the ghost on the game thread, unless a newer
	// load or a new PB made it stale. copying into the reserved buffer never
	// allocates.
	void Ghost::take_loaded( ) {
		std::lock_guard lock{ m_mutex };
		m_load_done.store( false, std::memory_order_relaxed );

		if( m_loaded.m_path.empty( ) || m_loaded.m_serial != m_load_serial.load( std::memory_order_relaxed ) )
			return;

		if( !m_loaded.m_error.empty( ) )
			copy_text( m_problem, m_loaded.m_error.c_str( ) );
		else if( !m_loaded.m_samples.empty( ) && m_loaded.m_samples.size( ) <= m_ghost.capacity( ) ) {
			m_ghost.assign( m_loaded.m_samples.begin( ), m_loaded.m_samples.end( ) );
			m_ghost_header = m_loaded.m_header;
			m_ghost_ready  = true;
			m_cursor       = 0;
		}

		m_loaded = { };
	}

	void Ghost::flush( ) {
		{
			std::unique_lock lock{ m_mutex };
			m_idle.wait( lock, [ this ] { return m_jobs.empty( ) && !m_busy; } );
		}

		if( m_load_done.load( std::memory_order_acquire ) )
			take_loaded( );
	}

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

	void Ghost::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto* ghost          = static_cast< Ghost* >( context );
		ghost->m_recording   = false;
		const bool restarted = event.m_map && std::strncmp( ghost->m_map, event.m_map, sizeof( ghost->m_map ) ) == 0;

		// a restart loads the same map again: the run racing there stays.
		if( restarted && ghost->m_ghost_ready )
			return;

		copy_text( ghost->m_map, event.m_map );
		ghost->m_ghost_ready = false;
		ghost->m_ghost.clear( );
		ghost->load_file( );

		// the compared run at once, not the PB until a frame picks it: an
		// attempt may start before that, and keeps the ghost it starts with.
		if( ghost->m_enabled.load( std::memory_order_relaxed ) )
			ghost->pick_ghost( );
	}

	void Ghost::on_start( void* context, const cm_timer_start_event_t& event ) {
		auto* ghost = static_cast< Ghost* >( context );
		if( !ghost->m_enabled.load( std::memory_order_relaxed ) )
			return;

		ghost->m_record.clear( );
		ghost->m_recording  = true;
		ghost->m_start_tick = event.m_tick;
		ghost->m_practice   = ghost->m_practice_mode;
		ghost->m_cursor     = 0;

		ghost->m_robots_mixed = false;
	}

	// the attempt ended: a finished PB becomes the ghost at once and is
	// written on the worker; anything else is dropped.
	void Ghost::on_stop( void* context, const cm_timer_stop_event_t& event ) {
		auto* ghost = static_cast< Ghost* >( context );
		if( !ghost->m_recording )
			return;

		ghost->m_recording = false;

		// the timer's listener ran first: it holds this attempt's time and
		// still the PB from before it. an attempt that doesn't count (practice
		// mode, or not legal at some point) is never a PB. one that
		// beats the client's own PB keeps the file in step; it races as the
		// ghost while the ghost races the PB, unless the player's board run,
		// still faster, is the ghost. the WR or a chosen run stays.
		const timer::Timer* timer = ghost->m_sources.m_timer;
		const bool          local = event.m_finished && !ghost->m_practice && timer &&
		                   timer->state( ) == timer::timer_state_t::finished && timer->counts( ) &&
		                   timer->ticks( ) == event.m_ticks &&
		                   ( timer->local_pb_ticks( ) == no_time || event.m_ticks < timer->local_pb_ticks( ) );
		const bool pb = local && ( ghost->m_race == race_t::local_pb ||
		                           ( ghost->m_race == race_t::board_pb &&
		                             ( timer->pb_ticks( ) == no_time || event.m_ticks < timer->pb_ticks( ) ) ) );

		// the recording of an attempt that controlled both robots is nobody's.
		if( !local || ghost->m_record.empty( ) || ghost->m_robots_mixed ) {
			ghost->m_record.clear( );
			return;
		}

		ghost_header_t header{ };
		header.m_source = ghost_source_t::attempt;
		copy_text( header.m_map, ghost->m_map );
		copy_text( header.m_category, timer::cm_category );
		header.m_interval_per_tick = ghost->m_interval;
		header.m_ticks             = event.m_ticks;

		// once per PB, not per frame: the write gets its own copy.
		job_t job;
		job.m_write  = true;
		job.m_path   = ghost_path( ghost->m_user_data.c_str( ), ghost->m_map, timer::cm_category, ghost->m_robot );
		job.m_header = header;
		try {
			job.m_samples = ghost->m_record;
		} catch( const std::bad_alloc& ) {
			copy_text( ghost->m_problem, "the new PB's ghost couldn't be saved: out of memory" );
		}

		if( !job.m_samples.empty( ) )
			ghost->post( std::move( job ) );

		if( !pb ) {
			ghost->m_record.clear( );
			return;
		}

		// both buffers are reserved to max_samples, so swapping keeps that.
		ghost->m_record.swap( ghost->m_ghost );
		ghost->m_record.clear( );
		ghost->m_ghost_header = header;
		ghost->m_ghost_ready  = true;
		ghost->m_cursor       = 0;
		ghost->m_race         = race_t::local_pb;
		ghost->m_demo_path.clear( );

		// a load still on its way is older than this PB.
		ghost->m_load_serial.fetch_add( 1, std::memory_order_relaxed );
	}

	void Ghost::on_restart( void* context, const restart_event_t& ) {
		static_cast< Ghost* >( context )->m_recording = false;
	}

	void Ghost::on_level_end( void* context, const level_end_event_t& ) {
		static_cast< Ghost* >( context )->m_recording = false;
	}

	void Ghost::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* ghost            = static_cast< Ghost* >( context );
		ghost->m_practice_mode = event.m_mode == run_mode_t::practice;

		if( ghost->m_recording )
			ghost->m_practice = ghost->m_practice || ghost->m_practice_mode;
	}

	void Ghost::on_frame( void* context, const frame_event_t& event ) {
		auto* ghost = static_cast< Ghost* >( context );

		// switched off: this branch is the whole cost, after one frame that
		// takes a showing ghost away.
		if( !ghost->m_enabled.load( std::memory_order_relaxed ) ) {
			if( ghost->m_shown )
				ghost->hide( );

			return;
		}

		if( ghost->m_load_done.load( std::memory_order_acquire ) )
			ghost->take_loaded( );

		const robot_t robot = ghost->m_sources.m_robot ? ghost->m_sources.m_robot( ghost->m_sources.m_context )
		                                               : robot_t::none;
		if( robot != ghost->m_robot )
			ghost->set_robot( robot );

		// which run races: worked out again only when the timer's comparison
		// or PB or a board demo moved. a ghost racing now keeps racing to the
		// end of the attempt; one still missing (its demo was downloading)
		// joins the attempt as soon as it is there.
		const std::uint32_t board_revision =
		    ghost->m_sources.m_board_revision ? ghost->m_sources.m_board_revision( ghost->m_sources.m_context ) : 0;
		const std::uint32_t timer_revision = ghost->m_sources.m_timer ? ghost->m_sources.m_timer->revision( ) : 0;

		if( ( !ghost->m_recording || !ghost->m_ghost_ready ) &&
		    ( board_revision != ghost->m_board_revision || timer_revision != ghost->m_timer_revision ) ) {
			ghost->m_board_revision = board_revision;
			ghost->m_timer_revision = timer_revision;
			ghost->pick_ghost( );
		}

		ghost->frame( *event.m_state, event.m_frame_time );
	}

	void Ghost::frame( const game_state_t& state, float frame_time ) {
		// the timer's time, which the splits use too: a coop guest's starts at
		// the host's tick, a savestate takes it back, and a watched demo's run
		// seeks.
		const timer::Timer* timer    = m_sources.m_timer;
		const bool          counting = timer && timer->state( ) == timer::timer_state_t::running;
		if( !m_recording && !( counting && timer->watching( ) ) ) {
			hide( );
			return;
		}

		const std::int32_t tick = counting ? timer->ticks( ) : state.m_tick - m_start_tick;

		// one sample per tick of the local player; frames that repeat a tick
		// add nothing, frames that skip ticks just leave a gap.
		if( m_recording && state.m_player.m_known && m_record.size( ) < max_samples &&
		    ( m_record.empty( ) || tick > m_record.back( ).m_tick ) ) {
			m_record.push_back( { tick, state.m_player.m_position, state.m_player.m_angles, state.m_player.m_ducked,
			                      !state.m_player.m_grounded } );

			if( state.m_interval_per_tick > 0.0f )
				m_interval = state.m_interval_per_tick;
		}

		// the ghost runs in step with the attempt's tick, drawn only here.
		if( !m_ghost_ready || !m_sources.m_draw || std::strcmp( m_ghost_header.m_map, m_map ) != 0 ) {
			hide( );
			return;
		}

		m_clock = ghost_clock( m_clock, tick, frame_time, m_interval );
		vector_t position{ }, angles{ };
		if( !sample_at( m_ghost.data( ), m_ghost.size( ), m_clock, m_cursor, position, angles ) ) {
			hide( );
			return;
		}

		// the trail: where it was the last few steps back, from a copy of the
		// cursor so playing forward stays constant time.
		vector_t    trail[ trail_points ];
		std::size_t trail_count = 0;
		std::size_t cursor      = m_cursor;

		for( std::size_t point = 1; point <= trail_points; ++point ) {
			const double at = m_clock - static_cast< double >( point * trail_step );
			vector_t     ignored{ };

			if( at < m_ghost.front( ).m_tick ||
			    !sample_at( m_ghost.data( ), m_ghost.size( ), at, cursor, trail[ trail_count ], ignored ) )
				break;

			++trail_count;
		}

		// faded by how far it is from the player's eyes.
		float opacity = 1.0f;
		m_apart       = -1.0f;

		if( state.m_player.m_known ) {
			const vector_t& player = state.m_player.m_position;
			const float     dx = position.m_x - player.m_x, dy = position.m_y - player.m_y,
			            feet = position.m_z - player.m_z;
			const float dz   = feet + ghost_middle -
			                 ( state.m_player.m_ducked ? ducked_eye_height : standing_eye_height );
			opacity = ghost_opacity( std::sqrt( dx * dx + dy * dy + dz * dz ) );
			m_apart = std::sqrt( dx * dx + dy * dy + feet * feet );
		}

		m_sources.m_draw->clear( draw_layer_t::ghost );

		if( opacity > 0.0f )
			draw_trail( *m_sources.m_draw, position, trail, trail_count, opacity, m_race );

		// the player model where the game can draw it, else the figure. it
		// stands as the sample does, moving as it did over the last step.
		vector_t velocity{ };

		if( trail_count > 0 && m_interval > 0.0f ) {
			const float rate = 1.0f / ( static_cast< float >( trail_step ) * m_interval );
			velocity         = { ( position.m_x - trail[ 0 ].m_x ) * rate, ( position.m_y - trail[ 0 ].m_y ) * rate,
			                     ( position.m_z - trail[ 0 ].m_z ) * rate };
		}

		sample_t sample          = m_ghost[ m_cursor ];
		sample.m_position        = position;
		sample.m_angles          = angles;
		const player_pose_t pose = ghost_pose( sample, velocity, m_clock * m_interval, opacity, m_race );

		m_modelled = m_sources.m_model && m_sources.m_model( m_sources.m_context, &pose );
		if( !m_modelled && opacity > 0.0f )
			draw_figure( *m_sources.m_draw, position, angles, m_ghost[ m_cursor ].m_ducked, opacity, m_race );

		m_labelled = label_shown( m_labelled, opacity );
		if( m_labelled )
			draw_label( *m_sources.m_draw, position, m_ghost[ m_cursor ].m_ducked, m_race );

		m_at    = { tick, position, angles };
		m_shown = true;
		++m_drawn;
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

	race_t race_for( timer::comparison_t comparison, bool pb_from_board ) noexcept {
		switch( comparison ) {
		case timer::comparison_t::world_record:
			return race_t::world_record;
		case timer::comparison_t::board_run:
			return race_t::board_run;
		default:
			return pb_from_board ? race_t::board_pb : race_t::local_pb;
		}
	}

	timer::comparison_t race_comparison( race_t race ) noexcept {
		switch( race ) {
		case race_t::world_record:
			return timer::comparison_t::world_record;
		case race_t::board_run:
			return timer::comparison_t::board_run;
		default:
			return timer::comparison_t::personal_best;
		}
	}

	const char* race_tag( race_t race ) noexcept {
		switch( race ) {
		case race_t::world_record:
			return "WR";
		case race_t::board_run:
			return "Board run";
		default:
			return "PB";
		}
	}

	std::uint32_t race_colour( race_t race ) noexcept {
		switch( race ) {
		case race_t::world_record:
			return gold_colour;
		case race_t::board_run:
			return overlay::mint;
		default:
			return overlay::accent;
		}
	}

	bool label_shown( bool shown, float opacity ) noexcept {
		return shown ? opacity >= label_off : opacity >= label_on;
	}

	const char* race_label( race_t race ) noexcept {
		switch( race ) {
		case race_t::world_record:
			return "WR";
		case race_t::board_run:
			return "board run";
		default:
			return "PB";
		}
	}

	namespace {
		// the figure, in units over the feet: a body as tall as the standing
		// player's shoulders and as wide as its hull, a head at eye height,
		// and the trail through its middle. ducked, it is as tall as the
		// ducked hull (36 units).
		constexpr float body_radius{ 14.0f };
		constexpr float body_bottom{ 14.0f };
		constexpr float body_top{ 40.0f };
		constexpr float ducked_body_top{ 16.0f };
		constexpr float head_radius{ 8.5f };
		constexpr float head_height{ 63.0f };
		constexpr float ducked_head_height{ 28.0f };
		constexpr float beam_length{ 16.0f };
		constexpr float beam_width{ 5.0f };
		constexpr float trail_height{ 30.0f };
		constexpr float trail_width{ 20.0f };

		// the label: over the head, standing or ducked.
		constexpr float label_height{ 84.0f };
		constexpr float ducked_label_height{ 48.0f };

		// in the race's colour (race_colour): a flat fill at half opacity,
		// an outline halfway to white, and the trail.
		constexpr std::uint32_t fill_alpha{ 0x80u };
		constexpr std::uint32_t rim_alpha{ 0xE6u };
		constexpr std::uint32_t trail_alpha{ 0x80u };

		// one channel of a colour (shift 16 red, 8 green, 0 blue) times scale, and halfway to white.
		std::uint32_t channel( std::uint32_t colour, std::uint32_t shift, float scale ) noexcept {
			return static_cast< std::uint32_t >( static_cast< float >( ( colour >> shift ) & 0xFFu ) * scale + 0.5f )
			       << shift;
		}

		std::uint32_t with_alpha( std::uint32_t colour, std::uint32_t alpha ) noexcept {
			return ( colour & 0x00FFFFFFu ) | ( alpha << 24 );
		}

		std::uint32_t lighter( std::uint32_t colour ) noexcept {
			std::uint32_t light{ };

			for( const std::uint32_t shift : { 16u, 8u, 0u } )
				light |= ( ( ( ( colour >> shift ) & 0xFFu ) + 0xFFu ) / 2u ) << shift;

			return light;
		}

		// the player model's tint. the game brightens the model's colour on
		// its way to the screen (about 1.5 times, so the accent's blue clips
		// and it turns cyan, measured in game), so it is tinted with the
		// race's colour at about half its brightness to look like the trail.
		std::uint32_t model_colour( race_t race ) noexcept {
			const std::uint32_t colour = race_colour( race );
			return ( fill_alpha << 24 ) | channel( colour, 16, 0.5f ) | channel( colour, 8, 0.5f ) |
			       channel( colour, 0, 0.5f );
		}

		vector_t above( const vector_t& feet, float height ) noexcept {
			return { feet.m_x, feet.m_y, feet.m_z + height };
		}

		// 0 at from, 1 at to, eased in between.
		float smooth( float from, float to, float value ) noexcept {
			float fraction = ( value - from ) / ( to - from );
			fraction       = fraction < 0.0f ? 0.0f : ( fraction > 1.0f ? 1.0f : fraction );

			return fraction * fraction * ( 3.0f - 2.0f * fraction );
		}
	}

	player_pose_t ghost_pose( const sample_t& sample, const vector_t& velocity, double seconds, float opacity,
	                          race_t race ) noexcept {
		player_pose_t pose{ };
		pose.m_position = sample.m_position;
		pose.m_yaw      = sample.m_angles.m_y;

		// which way it moves, seen from where it faces.
		const float speed  = std::sqrt( velocity.m_x * velocity.m_x + velocity.m_y * velocity.m_y );
		const bool  moving = speed > 15.0f;
		if( moving ) {
			const float yaw = pose.m_yaw * 3.14159265f / 180.0f;
			const float x   = velocity.m_x / speed;
			const float y   = velocity.m_y / speed;
			pose.m_move_x   = x * std::cos( yaw ) + y * std::sin( yaw );
			pose.m_move_y   = x * std::sin( yaw ) - y * std::cos( yaw );
		}

		if( sample.m_ducked )
			pose.m_animation = moving ? player_animation_t::crouch_walk : player_animation_t::crouch;
		else if( sample.m_airborne )
			pose.m_animation = player_animation_t::air;
		else
			pose.m_animation = moving ? player_animation_t::run : player_animation_t::stand;

		const double turns = seconds / ( moving ? 1.2 : 3.0 );
		pose.m_cycle       = static_cast< float >( turns - std::floor( turns ) );
		pose.m_colour      = scale_alpha( model_colour( race ), opacity );

		return pose;
	}

	double ghost_clock( double clock, std::int32_t tick, float frame_time, float interval ) noexcept {
		const double latest = static_cast< double >( tick );
		if( !( clock >= latest - 2.0 && clock <= latest ) )
			return latest;

		if( interval > 0.0f && frame_time > 0.0f )
			clock += static_cast< double >( frame_time ) / static_cast< double >( interval );

		return clock < latest - 1.0 ? latest - 1.0 : ( clock > latest ? latest : clock );
	}

	float ghost_opacity( float distance ) noexcept {
		// gone within 32 units (the camera is inside it), whole from 112;
		// from 768 out it fades to half by 2560.
		return smooth( 32.0f, 112.0f, distance ) * ( 1.0f - 0.5f * smooth( 768.0f, 2560.0f, distance ) );
	}

	void draw_trail( WorldDraw& draw, const vector_t& position, const vector_t* trail, std::size_t trail_count,
	                 float opacity, race_t race ) noexcept {
		const std::uint32_t trail_colour = with_alpha( race_colour( race ), trail_alpha );

		// a ribbon through the points it passed, narrowing and fading out.
		vector_t from = above( position, trail_height );

		for( std::size_t point = 0; trail && point < trail_count; ++point ) {
			const vector_t to       = above( trail[ point ], trail_height );
			const float    near_end = 1.0f - static_cast< float >( point ) / static_cast< float >( trail_count );
			const float    far_end  = 1.0f - static_cast< float >( point + 1 ) / static_cast< float >( trail_count );
			draw.add_ribbon( draw_layer_t::ghost, from, to, trail_width * near_end, trail_width * far_end,
			                 scale_alpha( trail_colour, opacity * near_end ),
			                 scale_alpha( trail_colour, opacity * far_end ) );
			from = to;
		}
	}

	void draw_figure( WorldDraw& draw, const vector_t& position, const vector_t& angles, bool ducked, float opacity,
	                  race_t race ) noexcept {
		const std::uint32_t colour = race_colour( race );
		const std::uint32_t fill   = scale_alpha( with_alpha( colour, fill_alpha ), opacity );
		const std::uint32_t rim    = scale_alpha( with_alpha( lighter( colour ), rim_alpha ), opacity );
		const vector_t      head   = above( position, ducked ? ducked_head_height : head_height );
		draw.add_capsule( draw_layer_t::ghost, above( position, body_bottom ),
		                  above( position, ducked ? ducked_body_top : body_top ), body_radius, fill, rim );
		draw.add_capsule( draw_layer_t::ghost, head, head, head_radius, fill, rim );

		// a short beam from the head along its view.
		constexpr float radians = 3.14159265f / 180.0f;
		const float     pitch = angles.m_x * radians, yaw = angles.m_y * radians;
		const vector_t  view{ std::cos( pitch ) * std::cos( yaw ), std::cos( pitch ) * std::sin( yaw ),
                             -std::sin( pitch ) };
		const vector_t  start{ head.m_x + view.m_x * head_radius, head.m_y + view.m_y * head_radius,
                              head.m_z + view.m_z * head_radius };
		const vector_t  end{ start.m_x + view.m_x * beam_length, start.m_y + view.m_y * beam_length,
                            start.m_z + view.m_z * beam_length };
		draw.add_ribbon( draw_layer_t::ghost, start, end, beam_width, 0.0f, rim, rim & 0x00FFFFFFu );
	}

	void draw_label( WorldDraw& draw, const vector_t& position, bool ducked, race_t race ) noexcept {
		const char* tag = race_tag( race );
		draw.add_label( draw_layer_t::ghost, above( position, ducked ? ducked_label_height : label_height ), tag,
		                race_colour( race ), text_key( tag ) );
	}

	void Ghost::status( char* buffer, std::size_t size ) const noexcept {
		if( !buffer || size == 0 )
			return;

		char problem[ sizeof( m_problem ) ]{ };
		{
			std::lock_guard lock{ m_mutex };
			copy_text( problem, m_problem );
		}

		// "blue PB ghost", "no orange ghost": coop has one of each.
		const char* robot = robot_name( m_robot );
		const char* space = robot[ 0 ] ? " " : "";
		char        drawing[ 160 ]{ };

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

		if( !m_enabled.load( std::memory_order_relaxed ) )
			std::snprintf( buffer, size, "off" );
		else if( problem[ 0 ] )
			std::snprintf( buffer, size, "%s%s", problem, drawing );
		else if( m_ghost_ready ) {
			static constexpr const char* sources[]{ "", ", from your board run's demo", ", from the WR's demo",
			                                        ", from the board run's demo" };
			std::snprintf( buffer, size, "%s%s%s ghost for %s, %u samples, %d ticks%s%s", robot, space,
			               race_label( m_race ), m_ghost_header.m_map, static_cast< unsigned >( m_ghost.size( ) ),
			               static_cast< int >( m_ghost_header.m_ticks ),
			               sources[ static_cast< std::size_t >( m_race ) ], drawing );
		}
		else if( m_race == race_t::world_record || m_race == race_t::board_run ) {
			// the compared run's demo isn't there (yet).
			static constexpr const char* reasons[]{ "the boards don't know the run yet", "its demo is downloading",
			                                        "its demo is loading", "it has no demo on the board",
			                                        "its demo couldn't be downloaded" };
			std::snprintf( buffer, size, "no %s%s%s ghost for %s: %s", robot, space, race_label( m_race ),
			               m_map[ 0 ] ? m_map : "this map", reasons[ static_cast< std::size_t >( m_demo_state ) ] );
		}
		else
			std::snprintf( buffer, size, "no %s%sghost for %s yet%s", robot, space, m_map[ 0 ] ? m_map : "this map",
			               drawing );
	}
}
