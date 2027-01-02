#include "boot_screen.h"

#include "callback.h"
#include "client.h"
#include "client_callbacks.h"
#include "core_start.h"
#include "game_display.h"
#include "game_restart.h"
#include "load_log.h"
#include "loading_screen.h"
#include "menus/menu_screen.h"
#include "render/present_trace.h"
#include "restart_cover.h"
#include "startup_files.h"
#include "startup_film_client.h"
#include "startup_picture.h"
#include "ui_backend.h"
#include "ui_bind.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::loading {
	namespace {
		// a second or two before the menu is there: what the start has reached by then.
		constexpr std::int32_t nearly_started_percent{ 92 };

		// one start-up stage and the bar's percentage from it: about the share of a start's time from launcher.dll to
		// the first frame that has passed when the engine logs it (docs/re/boot.md, measured on Windows). only stages
		// each start logs once, in this order.
		struct boot_step_t {
			const char*  m_stage;
			std::int32_t m_percent;
		};

		constexpr boot_step_t boot_steps[]{
		    { "CSourceAppSystemGroup::Create()", 2 },
		    { "game->Init", 40 },
		    { "SetMode - Finish", 47 },
		    { startup_picture_end, 50 },
		    { "CModAppSystemGroup::Create() - Finish", 56 },
		    { "serverGameDLL->DLLInit - Finish", 60 },
		    { "AttachToWindow", 61 },
		    { "materials->CacheUsedMaterials()", 63 },
		    { "g_pVGuiLocalize->AddFile", 67 },
		    { "staticGameUIFuncs->Start", 69 },
		    { "g_ClientDLL->Init", 70 },
		    { "InitGameSystems - End", 83 },
		    { "ClientDLL Init - Finish", 84 },
		    { "IGameSystem::PostInitAllSystems - Start", 90 },
		    { "IGameSystem::PostInitAllSystems - Finish", 92 },
		};
	}

	std::int32_t boot_stage_percent( const char* stage, std::int32_t previous ) noexcept {
		if( !stage )
			return previous;

		for( const boot_step_t& step : boot_steps ) {
			if( std::strcmp( step.m_stage, stage ) == 0 )
				return step.m_percent > previous ? step.m_percent : previous;
		}

		return previous;
	}

	std::int32_t next_boot_percent( std::int32_t percent ) noexcept {
		for( const boot_step_t& step : boot_steps ) {
			if( step.m_percent > percent )
				return step.m_percent;
		}

		return percent < first_frame_percent ? first_frame_percent : ready_percent;
	}

	BootScreen::BootScreen( ) : SelfAdding{ "boot_screen", stage_t::loading } {
		after< LoadingScreen >( );
	}

	void BootScreen::install( ) {
		// only the real game boots.
		if( &client( ) != &g_client || !get< LoadingScreen >( ).value( ) )
			return;

		if( const std::string problem = get< GameDisplay >( ).ui_problem( document ); !problem.empty( ) ) {
			fail( problem );
			return;
		}

		// every present the boot screen is on, for the frame-by-frame log.
		UiBackend::instance( ).trace_presents( screen_id );

		if( !open( get< game_restart::GameRestart >( ).start_caption( ) ) ) {
			fail( "the UI refused its document or data" );
			return;
		}

		follow_start( );
	}

	bool BootScreen::open( const char* caption ) {
		// the values the document shows.
		m_model = ui( ).create_model( model_name );
		if( m_model == invalid_model )
			return false;

		std::snprintf( m_caption, sizeof( m_caption ), "%s", caption ? caption : "" );

		model_binder_t bind{ ui( ), m_model, this };
		bind.value( "bar", m_bar );
		bind.value( "caption", m_caption );

		const bool added = bind.m_bound && ui( ).add_screen( screen_id, document ) &&
		                   events( ).add_listener< frame_event_t >( member_callback< &BootScreen::on_frame >, this );
		if( !added )
			return false;

		// open it, with the bar heading for the first stage.
		m_open     = ui( ).open( screen_id );
		m_start_us = steady_us( );
		m_motion.start( 0.0f, m_start_us );
		m_motion.reach( 0.0f, static_cast< float >( next_boot_percent( 0 ) ), m_start_us );

		// until the engine runs frames, the screen presents itself.
		if( m_open )
			get< GameDisplay >( ).render( ).set_load_presents( true );

		return true;
	}

	void BootScreen::remove( ) {
		m_stages.remove( );
		m_picture.remove( );
		close_cover( );

		events( ).remove_listeners( this );

		if( m_model != invalid_model ) {
			ui( ).close( screen_id );
			ui( ).destroy_model( m_model );
		}

		m_model         = invalid_model;
		m_open          = false;
		m_cover_checked = false;
	}

	// -- the start --

	// without the stages the startup picture's redirect has nothing to run from.
	void BootScreen::follow_start( ) {
		if( !m_stages.install( ) ) {
			const std::string problem = m_stages.problem( ) ? m_stages.problem( ) : "couldn't be watched";

			client( ).require(
			    false,
			    ( "the boot screen's bar moves only from the first frame: the engine's start-up stages " + problem )
			        .c_str( ) );

			return;
		}

		m_stages.set_listener( component_callback< &BootScreen::start_reached >, &client( ) );

		show_startup_picture( );
	}

	// the game's startup picture, drawn before the UI's first frame, shows the boot screen's background and mark.
	void BootScreen::show_startup_picture( ) {
		const std::string title  = client( ).ui_folder( ) + "/screens/boot/startup_title.png";
		const std::string folder = client( ).user_data( ) + "/cache/startup";
		startup_files_t   files;

		if( !prepare_startup_files( title, folder, files ) ) {
			client( ).require( false, "the game's startup picture stays: the client's couldn't be written to its "
			                          "cache folder, or its path isn't plain ASCII" );
			return;
		}

		if( m_picture.install( files.m_background.c_str( ), files.m_title.c_str( ) ) )
			return;

		client( ).require(
		    false, ( std::string{ "the game's startup picture stays: " } + m_picture.problem( ) ).c_str( ) );
	}

	// an engine start-up stage on the main thread: the startup picture's redirect, the boot screen's bar and the startup
	// film.
	void BootScreen::start_reached( const char* stage ) {
		m_picture.stage( stage );
		this->stage( stage );

		// the menu is next, unless a restart goes back to a map.
		if( boot_stage_percent( stage, 0 ) >= nearly_started_percent && !get< game_restart::GameRestart >( ).goes_to_map( ) )
			get< startup_film::StartupFilm >( ).nearly_ready( );

		// the picture is drawn: say how it went.
		if( std::strcmp( stage, startup_picture_end ) != 0 )
			return;

		const char* problem = m_picture.problem( );

		early_log( "[p2sr] boot: startup picture: %u files the client's%s%s",
		           static_cast< unsigned >( m_picture.redirected( ) ), problem ? "; " : "",
		           problem ? problem : "" );
	}

	// -- a restart's cover --

	// before the first present: this screen's first frame shows the bar where a
	// restart's cover left it.
	void BootScreen::take_cover( ) {
		if( m_cover_checked )
			return;

		m_cover_checked = true;

		// below 0 there is no cover. when it never showed, p2sr's log has the reason.
		const float percent = os::restart_cover_percent( );

		if( percent >= 0.0f )
			carry_on_from( percent );
		else if( get< game_restart::GameRestart >( ).waiting( ) )
			early_log( "[p2sr] restart: no cover window answers" );
	}

	void BootScreen::carry_on_from( float percent ) {
		const std::int64_t now = steady_us( );
		m_cover_open           = true;
		m_base                 = percent > 100.0f ? 100.0f : percent;
		m_bar                  = m_base;
		m_motion.start( m_base, now );
		reach_progress( now );
		ui( ).dirty( m_model, "bar" );
	}

	void BootScreen::close_cover( ) {
		if( !m_cover_open )
			return;

		m_cover_open = false;
		os::close_restart_cover( );
		early_log( "[p2sr] restart: the boot screen is on screen; the cover window closed" );
	}

	// -- the bar --

	// on the engine's main thread, before its first frame: nothing else presents
	// then, so the screen moves and presents itself.
	void BootScreen::stage( const char* stage ) {
		if( !m_open || m_framed )
			return;

		take_cover( );

		// move the bar on. presents are only counted when a step is due.
		const std::int64_t now = steady_us( );
		set_progress( boot_stage_percent( stage, m_progress ), now );

		advance( now, m_motion.due( now ) ? presents_seen( ) : uncounted_presents );

		// the cover goes after the second present: by then the first is
		// on screen, whatever the swap chain still had queued.
		if( present_screen( client( ) ) && ++m_presents >= 2 )
			close_cover( );
	}

	// the stages' percentage, which only goes up; the bar heads on from it.
	void BootScreen::set_progress( std::int32_t percent, std::int64_t now_us ) {
		if( percent <= m_progress )
			return;

		m_progress = percent;
		reach_progress( now_us );
	}

	// the bar goes to the stage reached, then creeps towards the next one.
	void BootScreen::reach_progress( std::int64_t now_us ) {
		const std::int32_t reached = continued_percent( m_base, m_progress );
		const std::int32_t next    = continued_percent( m_base, next_boot_percent( m_progress ) );
		m_motion.reach( static_cast< float >( reached ), static_cast< float >( next ), now_us );
	}

	// the bar's next step, if one is due; the UI hears of it only when it moved.
	void BootScreen::advance( std::int64_t now_us, std::uint32_t presents ) {
		if( !m_motion.advance( now_us, presents ) )
			return;

		m_motion.sample( now_us, -1 );
		m_bar = m_motion.value( );
		ui( ).dirty( m_model, "bar" );
	}

	// -- the end --

	void BootScreen::hand_over( ) {
		if( m_open )
			close( );
	}

	void BootScreen::close( ) {
		// take everything off the screen.
		close_cover( );
		ui( ).close( screen_id );
		m_open = false;
		events( ).remove_listener< frame_event_t >( member_callback< &BootScreen::on_frame >, this );

		UiBackend::instance( ).trace_presents( nullptr );
		log_boot( );
	}

	void BootScreen::log_boot( ) const {
		const std::int64_t shown_us = steady_us( ) - m_start_us;

		log_frames( client( ), "boot" );
		log_bar( client( ), "boot", m_motion, -1 );

		early_log( "[p2sr] boot: the boot screen showed %.3f s, %u start-up stages, %u presented, the bar at %d%%",
		           static_cast< double >( shown_us ) / 1000000.0, static_cast< unsigned >( m_stages.stages( ) ),
		           static_cast< unsigned >( m_presents ), m_progress );
	}

	// the menu, or the screen a restart went back to; a map a restart goes back to takes over with its load.
	bool BootScreen::menu_ready( ) const {
		if( get< game_restart::GameRestart >( ).waiting( ) )
			return false;

		const menu::MenuScreen& menu = get< menu::MenuScreen >( );
		return menu.showing( ) || !menu.on( );
	}

	// only while open: the screen fades once what the start leads to is ready and
	// the bar is full.
	void BootScreen::on_frame( const frame_event_t& event ) {
		if( !m_open )
			return;

		const std::int64_t now = steady_us( );
		if( !m_framed ) {
			engine_runs( now );
			return;
		}

		// the first frame is on screen by now, so a cover can go.
		close_cover( );

		// is what the start leads to ready, and for how many frames?
		m_frame_seconds += event.m_frame_time;
		const bool ready = menu_ready( );
		m_ready_frames   = ready ? m_ready_frames + 1 : 0;

		if( ready ) {
			set_progress( ready_percent, now );
			m_motion.finish( now );
		}

		advance( now, uncounted_presents );

		// close once it has settled under a full bar, or took far too long.
		const bool settled = m_ready_frames >= ready_frames && m_motion.full( );
		if( settled || m_frame_seconds >= give_up_seconds )
			close( );
	}

	// the engine's first frame: from here on its own frames present the screen.
	void BootScreen::engine_runs( std::int64_t now_us ) {
		take_cover( );
		m_framed = true;
		get< GameDisplay >( ).render( ).set_load_presents( false );

		set_progress( first_frame_percent, now_us );
		advance( now_us, uncounted_presents );
	}

	// -- the switching screen --

	SwitchingScreen::SwitchingScreen( ) : SelfAdding{ "switching_screen", stage_t::loading } {
	}

	void SwitchingScreen::install( ) {
		if( const std::string problem = get< GameDisplay >( ).ui_problem( document ); !problem.empty( ) )
			fail( problem );
		else if( !add_to_ui( ) )
			fail( "the UI refused its document or data" );
	}

	bool SwitchingScreen::add_to_ui( ) {
		m_model = ui( ).create_model( model_name );
		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui( ), m_model, this };
		bind.value( "bar", m_bar );
		bind.value( "caption", m_caption );

		return bind.m_bound && ui( ).add_screen( screen_id, document );
	}

	void SwitchingScreen::remove( ) {
		close( );

		if( m_model != invalid_model )
			ui( ).destroy_model( m_model );

		m_model = invalid_model;
	}

	bool SwitchingScreen::open( const char* caption ) {
		if( m_model == invalid_model || m_open )
			return m_open;

		// start over with this caption.
		std::snprintf( m_caption, sizeof( m_caption ), "%s", caption ? caption : "" );
		m_seconds = 0.0f;
		ui( ).dirty_all( m_model );

		// only an open screen listens.
		m_open = ui( ).open( screen_id ) &&
		         events( ).add_listener< frame_event_t >( member_callback< &SwitchingScreen::on_frame >, this );
		if( !m_open )
			ui( ).close( screen_id );

		return m_open;
	}

	void SwitchingScreen::close( ) {
		if( !m_open )
			return;

		m_open = false;
		events( ).remove_listener< frame_event_t >( member_callback< &SwitchingScreen::on_frame >, this );
		ui( ).close( screen_id );
	}

	void SwitchingScreen::on_frame( const frame_event_t& event ) {
		m_seconds += event.m_frame_time;
	}
}
