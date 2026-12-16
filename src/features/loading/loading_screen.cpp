#include "loading_screen.h"

#include "game_maps.h"
#include "game_state.h"
#include "os.h"
#include "present_trace.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstring>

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
		constexpr stage_step_t local_steps[]{
		    { 0, 0 },
		    { 2, 5 },
		    { 3, 8 },
		    { 6, 12 },
		    { 7, 15 },
		    { 8, 16 },
		    { 9, 20 },
		    { 11, 50 },
		    { 13, 51 },
		    { 14, 55 },
		    { 15, 56 },
		    { 16, 58 },
		    { 17, 60 },
		    { 18, 63 },
		    { 19, 80 },
		    { 20, 81 },
		    { 21, 83 },
		    { 22, 85 },
		    { 23, 86 },
		    { 24, 87 },
		    { 25, 95 },
		    { 26, 100 },
		};

		// engine.dll 0x10443d90: a client joining another server (a coop
		// guest). connecting (stage 3) comes after the stages before it.
		constexpr stage_step_t remote_steps[]{
		    { 0, 0 },
		    { 1, 1 },
		    { 12, 5 },
		    { 13, 10 },
		    { 15, 11 },
		    { 16, 12 },
		    { 17, 15 },
		    { 3, 20 },
		    { 18, 30 },
		    { 19, 60 },
		    { 20, 64 },
		    { 21, 65 },
		    { 22, 85 },
		    { 23, 86 },
		    { 24, 87 },
		    { 25, 95 },
		    { 26, 100 },
		};

		template < std::size_t count >
		bool find_percent( const stage_step_t ( &steps )[ count ], std::int32_t stage, std::int32_t& percent ) noexcept {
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

		const char* start = level;
		for( const char* at = level; *at; ++at ) {
			if( *at == '/' || *at == '\\' )
				start = at + 1;
		}
		std::size_t length = std::strlen( start );
		if( length > 4 && std::strcmp( start + length - 4, ".bsp" ) == 0 )
			length -= 4;
		copy_text( file, size, start, length );

		return file[ 0 ] != '\0';
	}

	void describe_map( const char* file, map_text_t& text ) noexcept {
		text = { };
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
			// the coop hubs and the calibration course belong to no course.
			const transition_map_t* transition = find_transition_map( file );
			const cm_chapter_t*     chapter    = transition && transition->m_chapter == 0 ? nullptr : find_chapter( map.m_mode, map.m_chapter );
			if( chapter )
				std::snprintf( text.m_where, sizeof( text.m_where ), "%s %u \xC2\xB7 %s", map.m_mode == cm_mode_t::coop ? "Course" : "Chapter", static_cast< unsigned >( chapter->m_number ),
				               chapter->m_name );
			return;
		}

		copy_text( text.m_name, file );
	}

	std::int32_t stage_percent( std::int32_t stage, bool local_server, std::int32_t previous ) noexcept {
		std::int32_t percent = previous;
		const bool   listed  = local_server ? find_percent( local_steps, stage, percent ) : find_percent( remote_steps, stage, percent );
		return listed && percent > previous ? percent : previous;
	}

	bool load_over( bool finished, bool loading, float frame_time, float& idle_seconds ) noexcept {
		if( loading ) {
			idle_seconds = 0.0f;
			return false;
		}

		idle_seconds += frame_time;
		return idle_seconds >= ( finished ? spawn_seconds : abandon_seconds );
	}

	std::int32_t continued_percent( float base, std::int32_t percent ) noexcept {
		const float bar = base + ( 100.0f - base ) * static_cast< float >( percent ) / 100.0f;
		return bar >= 100.0f ? 100 : static_cast< std::int32_t >( bar );
	}

	// exponential: the same share of what is left in every equal step of
	// time, so it reads the same whether frames come often or seldom.
	float ease_progress( float shown, float target, float seconds ) noexcept {
		if( target <= shown || seconds <= 0.0f )
			return shown;

		const float next = target - ( target - shown ) * std::exp( -3.0f * seconds / ease_seconds );
		return target - next < 0.1f ? target : next;
	}

	LoadingScreen::~LoadingScreen( ) {
		remove( );
	}

	bool LoadingScreen::install( const sources_t& sources ) {
		if( !sources.m_ui || !sources.m_events )
			return false;

		remove( );
		m_sources = sources;
		Ui& ui    = *m_sources.m_ui;
		m_model   = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		m_installed = text( "name", m_text.m_name, sizeof( m_text.m_name ) ) && text( "where", m_text.m_where, sizeof( m_text.m_where ) ) && text( "file", m_file, sizeof( m_file ) ) &&
		              text( "run_time", m_run_time, sizeof( m_run_time ) ) &&
		              m_badge.bind( ui, m_model ) && ui.bind_integer( m_model, "progress", &m_shown ) && ui.bind_decimal( m_model, "bar", &m_bar ) &&
		              m_backdrop.bind( ui, m_model ) && ui.add_screen( screen_id, document );

		return m_installed;
	}

	void LoadingScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model         = invalid_model;
		m_open          = false;
		m_settle_frames = 0;
		m_installed     = false;
		m_sources       = { };
	}

	bool LoadingScreen::begin( const char* level, bool local_server ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		level_map( level, m_file, sizeof( m_file ) );
		describe_map( m_file, m_text );
		m_backdrop.show( m_file );
		m_run_time[ 0 ] = '\0';
		if( m_sources.m_run_time && !m_sources.m_run_time( m_sources.m_context, m_run_time, sizeof( m_run_time ) ) )
			m_run_time[ 0 ] = '\0';
		// a load that starts while the screen is up (one load chained to
		// another) carries on the bar from where it is.
		m_base         = m_open && !m_finished ? m_bar : 0.0f;
		m_local_server = local_server;
		m_finished     = false;
		m_idle_seconds = 0.0f;
		m_engine       = 0;
		m_progress     = continued_percent( m_base, 0 );
		if( m_base == 0.0f ) {
			m_bar   = 0.0f;
			m_shown = 0;
		}
		m_start_us       = steady_us( );
		m_last_update_us = m_start_us;
		m_eased_us       = m_start_us;
		m_thread         = os::current_thread_id( );
		m_timing         = { 0, 0, -1, -1 };
		m_sources.m_ui->dirty_all( m_model );
		if( m_open )
			return true;

		m_open = m_sources.m_ui->open( screen_id ) || m_sources.m_ui->showing( screen_id );
		// frames don't run while the engine loads; the first ones after it
		// close the screen, so it listens only while open or settling.
		if( m_open && m_settle_frames == 0 ) {
			m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
			m_sources.m_events->add_listener< level_start_event_t >( &on_level_start, this );
		}
		if( m_open )
			m_settle_frames = 0;

		return m_open;
	}

	// the engine calls this thousands of times a load; on any thread but the
	// load's it returns at once (and so does the engine's own update).
	void LoadingScreen::progress( std::int32_t stage ) {
		if( !m_open || os::current_thread_id( ) != m_thread )
			return;

		const std::int64_t now = steady_us( );
		if( now - m_last_update_us > m_timing.m_max_update_gap_us )
			m_timing.m_max_update_gap_us = now - m_last_update_us;
		m_last_update_us = now;
		++m_timing.m_updates;

		m_engine   = stage_percent( stage, m_local_server, m_engine );
		m_progress = continued_percent( m_base, m_engine );
		advance( now );
		if( m_sources.m_present )
			m_sources.m_present( m_sources.m_context );
	}

	// the bar one step closer to the engine's percentage; the UI hears of it
	// only when it moved enough to show.
	void LoadingScreen::advance( std::int64_t now_us ) {
		const float bar = ease_progress( m_bar, static_cast< float >( m_progress ), static_cast< float >( now_us - m_eased_us ) / 1000000.0f );
		if( bar - m_bar < 0.01f && bar != static_cast< float >( m_progress ) )
			return;

		m_eased_us = now_us;
		if( bar != m_bar ) {
			m_bar = bar;
			m_sources.m_ui->dirty( m_model, "bar" );
		}

		const auto shown = static_cast< std::int32_t >( bar );
		if( shown != m_shown ) {
			m_shown = shown;
			m_sources.m_ui->dirty( m_model, "progress" );
		}
	}

	void LoadingScreen::finish( ) {
		if( !m_open )
			return;

		m_finished             = true;
		m_timing.m_finished_us = steady_us( ) - m_start_us;
		if( m_progress != 100 || m_shown != 100 ) {
			m_progress = 100;
			m_bar      = 100.0f;
			m_shown    = 100;
			m_sources.m_ui->dirty( m_model, "bar" );
			m_sources.m_ui->dirty( m_model, "progress" );
		}
	}

	void LoadingScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) && m_installed ) {
			m_sources.m_ui->dirty( m_model, "badge" );
			m_sources.m_ui->dirty( m_model, "badge_level" );
		}
	}

	void LoadingScreen::close( ) {
		m_sources.m_ui->close( screen_id );
		m_open               = false;
		m_settle_frames      = settle_frames;
		m_timing.m_closed_us = steady_us( ) - m_start_us;
		if( m_sources.m_closed )
			m_sources.m_closed( m_sources.m_context );
	}

	// only while open.
	void LoadingScreen::on_frame( void* context, const frame_event_t& event ) {
		auto* screen = static_cast< LoadingScreen* >( context );
		if( !screen->m_open ) {
			if( --screen->m_settle_frames == 0 )
				screen->m_sources.m_events->remove_listeners( screen );
			return;
		}

		const bool loading = event.m_state && event.m_state->m_loading;
		if( load_over( screen->m_finished, loading, event.m_frame_time, screen->m_idle_seconds ) )
			screen->close( );
	}

	// the first playable frame after the load: the screen fades into it.
	void LoadingScreen::on_level_start( void* context, const level_start_event_t& ) {
		auto* screen = static_cast< LoadingScreen* >( context );
		if( screen->m_open && screen->m_finished )
			screen->close( );
	}

}
