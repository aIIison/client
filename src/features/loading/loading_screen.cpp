#include "loading_screen.h"

#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "display_format.h"
#include "fullgame/fullgame.h"
#include "game_display.h"
#include "game_maps.h"
#include "game_state.h"
#include "load_hooks.h"
#include "load_log.h"
#include "match_lobby.h"
#include "menus/game_menu.h"
#include "os.h"
#include "render/present_trace.h"
#include "render/ui_fonts.h"
#include "screen_input.h"
#include "text.h"
#include "ui_bind.h"
#include "workshop/local_maps.h"
#include "workshop/map_files.h"
#include "workshop/map_picture.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace p2sr::loading {
	namespace {
		// one row of an engine progress table: a stage and the percentage the
		// bar shows from it.
		struct stage_step_t {
			std::int8_t m_stage;
			std::int8_t m_percent;
		};

		// engine.dll 0x10443c30: the server in this process (single player,
		// a coop host).
		// clang-format off
		constexpr stage_step_t local_steps[]{
		    { 0, 0 },   { 2, 5 },   { 3, 8 },   { 6, 12 },  { 7, 15 },  { 8, 16 },   { 9, 20 },  { 11, 50 },
		    { 13, 51 }, { 14, 55 }, { 15, 56 }, { 16, 58 }, { 17, 60 }, { 18, 63 },  { 19, 80 }, { 20, 81 },
		    { 21, 83 }, { 22, 85 }, { 23, 86 }, { 24, 87 }, { 25, 95 }, { 26, 100 },
		};
		// clang-format on

		// engine.dll 0x10443d90: a client joining another server (a coop
		// guest). connecting (stage 3) comes after the stages before it.
		// clang-format off
		constexpr stage_step_t remote_steps[]{
		    { 0, 0 },   { 1, 1 },   { 12, 5 },  { 13, 10 }, { 15, 11 }, { 16, 12 }, { 17, 15 }, { 3, 20 },   { 18, 30 },
		    { 19, 60 }, { 20, 64 }, { 21, 65 }, { 22, 85 }, { 23, 86 }, { 24, 87 }, { 25, 95 }, { 26, 100 },
		};
		// clang-format on

		template < std::size_t count >
		std::int32_t find_next( const stage_step_t ( &steps )[ count ], std::int32_t percent ) noexcept {
			std::int32_t next = 100;

			for( const stage_step_t& step : steps ) {
				if( step.m_percent > percent && step.m_percent < next )
					next = step.m_percent;
			}

			return next;
		}

		template < std::size_t count >
		bool find_percent( const stage_step_t ( &steps )[ count ], std::int32_t stage,
		                   std::int32_t& percent ) noexcept {
			for( const stage_step_t& step : steps ) {
				if( step.m_stage == stage ) {
					percent = step.m_percent;
					return true;
				}
			}

			return false;
		}

		const cm_chapter_t* find_chapter( cm_mode_t mode, std::uint8_t number ) noexcept {
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode == mode && chapter.m_number == number )
					return &chapter;
			}

			return nullptr;
		}
	}

	bool level_map( const char* level, char* file, std::size_t size ) noexcept {
		if( !file || size == 0 )
			return false;

		file[ 0 ] = '\0';

		if( !level || !level[ 0 ] )
			return false;

		// leave the folders out.
		const char* start = level;

		for( const char* at = level; *at; ++at ) {
			if( *at == '/' || *at == '\\' )
				start = at + 1;
		}

		// and the ending.
		std::size_t length = std::strlen( start );
		if( length > 4 && std::strcmp( start + length - 4, ".bsp" ) == 0 )
			length -= 4;

		copy_text( file, size, start, length );

		return file[ 0 ] != '\0';
	}

	void describe_map( const char* file, map_text_t& text ) noexcept {
		text = { };

		// no map to name.
		if( !file || !file[ 0 ] ) {
			copy_text( text.m_name, "Loading" );
			return;
		}

		const cm_map_t* maps = game_maps( );

		for( std::size_t index = 0; index < game_map_count; ++index ) {
			const cm_map_t& map = maps[ index ];
			if( std::strcmp( map.m_file, file ) != 0 )
				continue;

			copy_text( text.m_name, map.m_name );
			copy_text( text.m_file, file );

			// the coop hubs and the calibration course belong to no course.
			const transition_map_t* transition = find_transition_map( file );
			if( transition && transition->m_chapter == 0 )
				return;

			const cm_chapter_t* chapter = find_chapter( map.m_mode, map.m_chapter );
			if( !chapter )
				return;

			const char* kind = map.m_mode == cm_mode_t::coop ? "Course" : "Chapter";
			std::snprintf( text.m_where, sizeof( text.m_where ), "%s %u \xC2\xB7 %s", kind,
			               static_cast< unsigned >( chapter->m_number ), chapter->m_name );

			return;
		}

		// not an official map: its file is its name.
		copy_text( text.m_name, file );
	}

	std::int32_t stage_percent( std::int32_t stage, bool local_server, std::int32_t previous ) noexcept {
		std::int32_t percent = previous;
		const bool   listed  = local_server ? find_percent( local_steps, stage, percent )
		                                    : find_percent( remote_steps, stage, percent );

		return listed && percent > previous ? percent : previous;
	}

	std::int32_t next_stage_percent( std::int32_t percent, bool local_server ) noexcept {
		return local_server ? find_next( local_steps, percent ) : find_next( remote_steps, percent );
	}

	bool load_over( bool finished, bool loading, bool menu, float frame_time, idle_t& idle ) noexcept {
		if( loading ) {
			idle = { };
			return false;
		}

		idle.m_seconds += frame_time;
		idle.m_menu_frames = menu ? idle.m_menu_frames + 1 : 0;

		if( !finished )
			return idle.m_seconds >= abandon_seconds;

		return idle.m_menu_frames >= menu_frames || idle.m_seconds >= spawn_seconds;
	}

	bool load_hangs( float frame_time, float& waiting_seconds ) noexcept {
		if( frame_time >= busy_frame_seconds )
			waiting_seconds = 0.0f;
		else
			waiting_seconds += frame_time;

		return waiting_seconds >= leave_seconds;
	}

	std::int32_t continued_percent( float base, std::int32_t percent ) noexcept {
		const float bar = base + ( 100.0f - base ) * static_cast< float >( percent ) / 100.0f;
		return bar >= 100.0f ? 100 : static_cast< std::int32_t >( bar );
	}

	LoadingScreen::LoadingScreen( )
	    : Feature{ "loading_screen",
	               "cover every load with the client's loading screen: the map, its chapter and the load's progress" } {
		frontend( );
		goes_in( stage_t::loading );
		needs< LoadHooks >( );
	}

	void LoadingScreen::install( ) {
		// a load tells the game its map and the stock front end what shows, without this screen too.
		load_listener_t listener{ };
		listener.m_started  = component_callback< &LoadingScreen::load_started >;
		listener.m_progress = component_callback< &LoadingScreen::load_progress >;
		listener.m_finished = component_callback< &LoadingScreen::load_finished >;
		listener.m_context  = &client( );

		if( !get< LoadHooks >( ).add_listener( listener ) ) {
			fail( "there is no room for its load listener" );
			return;
		}

		if( const std::string problem = get< GameDisplay >( ).ui_problem( document ); !problem.empty( ) )
			fail( problem );
		else if( !add_to_ui( ) )
			fail( "the UI refused its document or data" );
	}

	bool LoadingScreen::add_to_ui( ) {
		m_model = ui( ).create_model( model_name );
		if( m_model == invalid_model )
			return false;

		// everything the document shows.
		model_binder_t bind{ ui( ), m_model, this };
		bind.value( "name", m_text.m_name );
		bind.value( "where", m_text.m_where );
		bind.value( "author", m_text.m_author );
		bind.value( "file", m_text.m_file );
		bind.value( "run_time", m_run_time );
		bind.value( "progress", m_shown );
		bind.value( "bar", m_bar );
		bind.value( "can_leave", m_can_leave );
		bind.also( m_badge.bind( ui( ), m_model ) );
		bind.also( m_backdrop.bind( ui( ), m_model ) );
		bind.event< &LoadingScreen::leave >( "leave" );
		bind.event< &LoadingScreen::key >( "key" );

		return bind.m_bound && ui( ).add_screen( screen_id, document );
	}

	void LoadingScreen::remove( ) {
		events( ).remove_listeners( this );
		m_listening = false;

		if( m_model != invalid_model ) {
			ui( ).close( screen_id );
			ui( ).destroy_model( m_model );
		}

		m_backdrop.clear( );
		workshop::remove_picture( m_picture );
		m_picture[ 0 ]    = '\0';
		m_pictured_number = 0;

		m_model     = invalid_model;
		m_open      = false;
		m_held      = false;
		m_can_leave = false;
		m_closing   = false;
	}

	bool LoadingScreen::begin( const char* level, bool local_server ) {
		if( !on( ) )
			return false;

		// what this load shows. a coop guest's load has no name, but a held screen says the map already.
		const bool named = level && level[ 0 ];
		if( named || !m_held )
			describe_load( level );

		m_held = false;
		start_bar( local_server );

		// nobody can keep a single player load waiting.
		m_coop = !local_server || cm::coop_map( m_file );

		return show( );
	}

	bool LoadingScreen::hold( const char* level, std::int32_t percent, std::int32_t next ) {
		if( !on( ) )
			return false;

		// a load that runs has the screen.
		if( m_open && !m_held )
			return true;

		if( !m_held ) {
			describe_load( level );
			start_bar( true );
			m_held = show( );
		}

		m_motion.reach( static_cast< float >( percent ), static_cast< float >( next ), steady_us( ) );
		return m_held;
	}

	void LoadingScreen::release( ) {
		if( !m_held )
			return;

		m_held = false;
		close( );
	}

	// one load chained to another keeps the screen it has.
	bool LoadingScreen::show( ) {
		ui( ).dirty_all( m_model );

		if( m_open )
			return true;

		m_open = ui( ).open( screen_id ) || ui( ).showing( screen_id );
		if( !m_open )
			return false;

		m_closing = false;
		start_listening( );

		return true;
	}

	// the map, its picture and the run's time.
	void LoadingScreen::describe_load( const char* level ) {
		level_map( level, m_file, sizeof( m_file ) );
		describe_map( m_file, m_text );

		// a workshop map by the name Steam gave it, with its author. both are in any alphabet.
		const workshop::LocalMaps& maps = get< workshop::LocalMaps >( );
		const std::string          name = maps.name_of( level );
		if( !name.empty( ) ) {
			copy_text( m_text.m_name, name );
			copy_text( m_text.m_author, maps.author_of( level ) );
			load_fallback_fonts( missing_font_scripts( m_text.m_name ) | missing_font_scripts( m_text.m_author ) );
		}

		show_picture( level );

		// no time unless a fullgame run is going. under load removal it stands still until the load is over.
		const fullgame::Timer& run = get< fullgame::Timer >( );
		m_run_time[ 0 ]            = '\0';

		if( run.state( ) == timer::timer_state_t::running )
			display::format_time( run.ticks( ), m_run_time, sizeof( m_run_time ), run.interval_per_tick( ) );
	}

	// a chamber's picture comes with the client. a workshop map's is read from the disk and stays until another map loads,
	// so a restart reads nothing. the game's own stands in for a map without one.
	void LoadingScreen::show_picture( const char* level ) {
		const std::uint64_t number = workshop::map_number( level );

		if( number != m_pictured_number ) {
			// the document lets go of the last one first.
			m_backdrop.clear( );
			ui( ).dirty_all( m_model );
			workshop::remove_picture( m_picture );
			m_picture[ 0 ]    = '\0';
			m_pictured_number = number;

			image_t behind;
			if( number != 0 && get< workshop::LocalMaps >( ).picture( level, behind ) )
				workshop::add_picture( std::move( behind ), m_picture );
		}

		if( number == 0 )
			m_backdrop.show( m_file );
		else
			m_backdrop.show( m_picture );
	}

	void LoadingScreen::start_bar( bool local_server ) {
		// a load that starts while the screen is up (one load chained to
		// another) carries on the bar from where it is.
		m_base = m_open && !m_finished ? m_bar : 0.0f;

		// a new load.
		m_local_server   = local_server;
		m_finished       = false;
		m_idle           = { };
		m_engine         = 0;
		m_stage          = -1;
		m_progress       = continued_percent( m_base, 0 );
		m_start_us       = steady_us( );
		m_last_update_us = m_start_us;
		m_thread         = os::current_thread_id( );
		m_timing         = { 0, 0, -1, -1 };
		m_left           = false;
		end_wait( );

		if( m_base == 0.0f ) {
			m_motion.start( 0.0f, m_start_us );
			m_bar   = 0.0f;
			m_shown = 0;
		}
		else
			m_motion.carry_on( m_start_us );

		// head for the first stage.
		const std::int32_t next = continued_percent( m_base, next_stage_percent( 0, local_server ) );
		m_motion.reach( m_base, static_cast< float >( next ), m_start_us );
	}

	// frames don't run while the engine loads; the first ones after it close the
	// screen, so it listens only while open, settling or filling the bar.
	void LoadingScreen::start_listening( ) {
		if( m_listening )
			return;

		m_listening = true;
		events( ).add_listener< frame_event_t >( member_callback< &LoadingScreen::on_frame >, this );
		events( ).add_listener< level_start_event_t >( member_callback< &LoadingScreen::on_level_start >, this );
	}

	// the engine calls this thousands of times a load; on any thread but the
	// load's it returns at once (and so does the engine's own update).
	void LoadingScreen::progress( std::int32_t stage ) {
		if( !m_open || os::current_thread_id( ) != m_thread )
			return;

		// how long the game thread went without calling back.
		const std::int64_t now = steady_us( );
		if( now - m_last_update_us > m_timing.m_max_update_gap_us )
			m_timing.m_max_update_gap_us = now - m_last_update_us;

		m_last_update_us = now;
		++m_timing.m_updates;

		// a new stage: the bar goes there, then creeps towards the next one.
		const std::int32_t engine = stage_percent( stage, m_local_server, m_engine );
		if( engine != m_engine ) {
			end_wait( );
			m_engine   = engine;
			m_progress = continued_percent( m_base, m_engine );

			const std::int32_t next = continued_percent( m_base, next_stage_percent( m_engine, m_local_server ) );
			m_motion.reach( static_cast< float >( m_progress ), static_cast< float >( next ), now );
		}

		m_stage = stage;

		// presents are only counted when a step is due.
		advance( now, m_motion.due( now ) ? presents_seen( ) : uncounted_presents );

		// frames don't run, so the screen draws itself.
		present_screen( client( ) );
	}

	// the bar's next step, if one is due; the UI hears of it only when it
	// moved.
	void LoadingScreen::advance( std::int64_t now_us, std::uint32_t presents ) {
		if( !m_motion.advance( now_us, presents ) )
			return;

		m_motion.sample( now_us, m_stage );
		m_bar = m_motion.value( );
		ui( ).dirty( m_model, "bar" );

		// the label shows whole percents.
		const auto shown = static_cast< std::int32_t >( m_bar );
		if( shown != m_shown ) {
			m_shown = shown;
			ui( ).dirty( m_model, "progress" );
		}
	}

	void LoadingScreen::stop_listening( ) {
		events( ).remove_listeners( this );
		m_listening = false;

		// the bar is full, and its steps are all in.
		log_bar( client( ), load_name( ), m_motion, m_timing.m_max_update_gap_us );
	}

	void LoadingScreen::finish( ) {
		if( !m_open )
			return;

		// the rest of the bar glides in while the screen fades out.
		const std::int64_t now = steady_us( );
		m_finished             = true;
		m_timing.m_finished_us = now - m_start_us;
		m_progress             = 100;
		m_motion.finish( now );
		end_wait( );
	}

	// the way out of a load that hangs.
	void LoadingScreen::offer_leave( bool offered ) {
		if( offered == m_can_leave )
			return;

		m_can_leave = offered;
		ui( ).dirty( m_model, "can_leave" );
	}

	// the load moves on, or is over: another wait starts from nothing.
	void LoadingScreen::end_wait( ) {
		m_waiting_seconds = 0.0f;
		offer_leave( false );
	}

	// off the server, and out of the session too: the game may still be in it, and a new invite needs it gone.
	void LoadingScreen::leave( ) {
		if( !m_can_leave )
			return;

		end_wait( );
		m_left = true;

		console_detail( "[p2sr] loading: the player left a load that hangs\n" );
		get< menu::GameMenu >( ).leave_map( );
		get< MatchLobby >( ).leave( );
	}

	void LoadingScreen::key( std::int32_t key ) {
		if( key == ui_key::escape )
			leave( );
	}

	void LoadingScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) && works( ) ) {
			ui( ).dirty( m_model, "badge" );
			ui( ).dirty( m_model, "badge_level" );
		}
	}

	// a load that ends without a finish (it failed) fills the bar too.
	void LoadingScreen::close( ) {
		end_wait( );
		m_motion.finish( steady_us( ) );
		ui( ).close( screen_id );
		m_open               = false;
		m_closing            = true;
		m_closing_picture    = get< GameDisplay >( ).render( ).pictures( );
		m_timing.m_closed_us = steady_us( ) - m_start_us;

		load_closed( );
	}

	// while open, closing or filling the bar; a frame presents the bar.
	void LoadingScreen::on_frame( const frame_event_t& event ) {
		advance( steady_us( ), uncounted_presents );

		// closed: stop listening once the screen is gone and the bar is full.
		if( !m_open ) {
			if( m_closing && get< GameDisplay >( ).render( ).shown_since( m_closing_picture ) )
				m_closing = false;

			if( !m_closing && m_motion.full( ) )
				stop_listening( );

			return;
		}

		if( m_held )
			return;

		// is the load over without a level having started? one that the player left is, once the game says so.
		const bool loading = event.m_state && event.m_state->m_loading;
		const bool menu    = event.m_state && at_menu( *event.m_state );
		if( load_over( m_finished || m_left, loading, menu, event.m_frame_time, m_idle ) ) {
			close( );
			return;
		}

		// does it still go on?
		if( m_coop )
			offer_leave( load_hangs( event.m_frame_time, m_waiting_seconds ) );
	}

	// the first playable frame after the load: the screen fades into it.
	void LoadingScreen::on_level_start( const level_start_event_t& ) {
		if( m_open && m_finished )
			close( );
	}
}
