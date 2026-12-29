#include "boot_screen.h"

#include "callback.h"
#include "loading_screen.h"
#include "startup_picture.h"
#include "ui_bind.h"
#include "render/present_trace.h"

#include <cstdio>
#include <cstring>

namespace p2sr::loading {
	namespace {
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

	BootScreen::~BootScreen( ) {
		remove( );
	}

	bool BootScreen::install( const sources_t& sources, const char* caption ) {
		// there is nothing to show the screen with.
		if( !sources.m_ui || !sources.m_events )
			return false;

		remove( );
		m_sources = sources;
		Ui& ui    = *m_sources.m_ui;

		// the values the document shows.
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		std::snprintf( m_caption, sizeof( m_caption ), "%s", caption ? caption : "" );

		model_binder_t bind{ ui, m_model, this };
		bind.value( "bar", m_bar );
		bind.value( "caption", m_caption );

		const bool installed =
		    bind.m_bound && ui.add_screen( screen_id, document ) &&
		    m_sources.m_events->add_listener< frame_event_t >( member_callback< &BootScreen::on_frame >, this );
		if( !installed )
			return false;

		// open it, with the bar heading for the first stage.
		m_open     = ui.open( screen_id );
		m_start_us = steady_us( );
		m_motion.start( 0.0f, m_start_us );
		m_motion.reach( 0.0f, static_cast< float >( next_boot_percent( 0 ) ), m_start_us );

		// until the engine runs frames, the screen presents itself.
		if( m_open && m_sources.m_presents )
			m_sources.m_presents( m_sources.m_context, true );

		return true;
	}

	void BootScreen::remove( ) {
		m_stages.remove( );
		m_picture.remove( );
		close_cover( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_model         = invalid_model;
		m_open          = false;
		m_cover_checked = false;
		m_sources       = { };
	}

	// before the first present: this screen's first frame shows the bar where a
	// restart's cover left it.
	void BootScreen::take_cover( ) {
		if( m_cover_checked )
			return;

		m_cover_checked = true;

		// is there a cover, and where is its bar?
		const float percent = m_sources.m_cover_percent ? m_sources.m_cover_percent( m_sources.m_context ) : -1.0f;
		if( percent < 0.0f )
			return;

		// carry its bar on from there.
		const std::int64_t now = steady_us( );
		m_cover_open           = true;
		m_base                 = percent > 100.0f ? 100.0f : percent;
		m_bar                  = m_base;
		m_motion.start( m_base, now );
		reach_progress( now );
		m_sources.m_ui->dirty( m_model, "bar" );
	}

	void BootScreen::close_cover( ) {
		if( !m_cover_open )
			return;

		m_cover_open = false;

		if( m_sources.m_close_cover )
			m_sources.m_close_cover( m_sources.m_context );
	}

	// on the engine's main thread, before its first frame: nothing else presents
	// then, so the screen moves and presents itself.
	void BootScreen::stage( const char* stage ) {
		if( !m_open || m_framed )
			return;

		take_cover( );

		// move the bar on. presents are only counted when a step is due.
		const std::int64_t now = steady_us( );
		set_progress( boot_stage_percent( stage, m_progress ), now );

		const bool counted = m_motion.due( now ) && m_sources.m_presents_seen;
		advance( now, counted ? m_sources.m_presents_seen( m_sources.m_context ) : uncounted_presents );

		// the cover goes after the second present: by then the first is
		// on screen, whatever the swap chain still had queued.
		if( m_sources.m_present && m_sources.m_present( m_sources.m_context ) && ++m_presents >= 2 )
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
		m_sources.m_ui->dirty( m_model, "bar" );
	}

	void BootScreen::hand_over( ) {
		if( m_open )
			close( );
	}

	void BootScreen::close( ) {
		// take everything off the screen.
		close_cover( );
		m_sources.m_ui->close( screen_id );
		m_open = false;
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &BootScreen::on_frame >, this );

		// say how long it showed.
		if( m_sources.m_closed )
			m_sources.m_closed( m_sources.m_context, steady_us( ) - m_start_us );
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
		const bool ready = !m_sources.m_ready || m_sources.m_ready( m_sources.m_context );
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

		if( m_sources.m_presents )
			m_sources.m_presents( m_sources.m_context, false );

		set_progress( first_frame_percent, now_us );
		advance( now_us, uncounted_presents );
	}

	// -- the switching screen --

	SwitchingScreen::SwitchingScreen( ) : SelfAdding{ "switching_screen", stage_t::loading } {
	}

	SwitchingScreen::~SwitchingScreen( ) {
		remove( );
	}

	bool SwitchingScreen::install( Ui& ui, Events& events ) {
		remove( );
		m_ui     = &ui;
		m_events = &events;
		m_model  = ui.create_model( model_name );

		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui, m_model, this };
		bind.value( "bar", m_bar );
		bind.value( "caption", m_caption );

		return bind.m_bound && ui.add_screen( screen_id, document );
	}

	void SwitchingScreen::remove( ) {
		close( );

		if( m_ui && m_model != invalid_model )
			m_ui->destroy_model( m_model );

		m_model  = invalid_model;
		m_ui     = nullptr;
		m_events = nullptr;
	}

	bool SwitchingScreen::open( const char* caption ) {
		if( !m_ui || m_model == invalid_model || m_open )
			return m_open;

		// start over with this caption.
		std::snprintf( m_caption, sizeof( m_caption ), "%s", caption ? caption : "" );
		m_seconds = 0.0f;
		m_ui->dirty_all( m_model );

		// only an open screen listens.
		m_open = m_ui->open( screen_id ) &&
		         m_events->add_listener< frame_event_t >( member_callback< &SwitchingScreen::on_frame >, this );
		if( !m_open )
			m_ui->close( screen_id );

		return m_open;
	}

	void SwitchingScreen::close( ) {
		if( !m_open )
			return;

		m_open = false;
		m_events->remove_listener< frame_event_t >( member_callback< &SwitchingScreen::on_frame >, this );
		m_ui->close( screen_id );
	}

	void SwitchingScreen::on_frame( const frame_event_t& event ) {
		m_seconds += event.m_frame_time;
	}
}
