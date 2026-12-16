#include "boot_screen.h"

#include "loading_screen.h"
#include "present_trace.h"

#include <cstdio>
#include <cstring>

namespace p2sr::loading {
	namespace {
		// one start-up stage and the bar's percentage from it: about the
		// share of a start's time from launcher.dll to the first frame that
		// has passed when the engine logs it (docs/re/boot.md, measured on
		// Windows). only stages each start logs once, in this order.
		struct boot_step_t {
			const char*  m_stage;
			std::int32_t m_percent;
		};

		constexpr boot_step_t boot_steps[]{
		    { "CSourceAppSystemGroup::Create()", 2 },
		    { "game->Init", 40 },
		    { "SetMode - Finish", 47 },
		    { "DrawStartupGraphic - Finish", 50 },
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

	BootScreen::~BootScreen( ) {
		remove( );
	}

	bool BootScreen::install( const sources_t& sources, const char* caption ) {
		if( !sources.m_ui || !sources.m_events )
			return false;

		remove( );
		m_sources = sources;
		Ui& ui    = *m_sources.m_ui;
		m_model   = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		std::snprintf( m_caption, sizeof( m_caption ), "%s", caption ? caption : "" );
		m_installed = ui.bind_decimal( m_model, "bar", &m_bar ) && ui.bind_text( m_model, "caption", m_caption, sizeof( m_caption ) ) && ui.add_screen( screen_id, document ) &&
		              m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		if( !m_installed )
			return false;

		m_open     = ui.open( screen_id );
		m_start_us = steady_us( );
		m_eased_us = m_start_us;
		if( m_open && m_sources.m_presents )
			m_sources.m_presents( m_sources.m_context, true );

		return m_installed;
	}

	void BootScreen::remove( ) {
		close_cover( );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model         = invalid_model;
		m_open          = false;
		m_installed     = false;
		m_cover_checked = false;
		m_sources       = { };
	}

	// before the first present: a restart's cover hands its bar over, so
	// this screen's first frame shows the bar where the cover left it.
	void BootScreen::take_cover( ) {
		if( m_cover_checked )
			return;

		m_cover_checked     = true;
		const float percent = m_sources.m_cover_percent ? m_sources.m_cover_percent( m_sources.m_context ) : -1.0f;
		if( percent < 0.0f )
			return;

		m_cover_open = true;
		m_base       = percent > 100.0f ? 100.0f : percent;
		m_bar        = m_base;
		m_sources.m_ui->dirty( m_model, "bar" );
	}

	void BootScreen::close_cover( ) {
		if( !m_cover_open )
			return;

		m_cover_open = false;
		if( m_sources.m_close_cover )
			m_sources.m_close_cover( m_sources.m_context );
	}

	// the engine's main thread, before its first frame: the screen moves
	// and presents itself, since nothing else presents then.
	void BootScreen::stage( const char* stage ) {
		if( !m_open || m_framed )
			return;

		m_progress = boot_stage_percent( stage, m_progress );
		take_cover( );
		advance( steady_us( ) );
		// the cover goes after the second present: by then the first is
		// on screen, whatever the swap chain still had queued.
		if( m_sources.m_present && m_sources.m_present( m_sources.m_context ) && ++m_presents >= 2 )
			close_cover( );
	}

	void BootScreen::set_progress( std::int32_t percent ) {
		if( percent > m_progress )
			m_progress = percent;
		advance( steady_us( ) );
	}

	// the bar one step closer to the stages' percentage, as the loading
	// screen's; the UI hears of it only when it moved enough to show.
	void BootScreen::advance( std::int64_t now_us ) {
		const float target = static_cast< float >( continued_percent( m_base, m_progress ) );
		const float bar    = ease_progress( m_bar, target, static_cast< float >( now_us - m_eased_us ) / 1000000.0f );
		if( bar - m_bar < 0.01f && bar != target )
			return;

		m_eased_us = now_us;
		if( bar != m_bar ) {
			m_bar = bar;
			m_sources.m_ui->dirty( m_model, "bar" );
		}
	}

	void BootScreen::hand_over( ) {
		if( m_open )
			close( );
	}

	void BootScreen::close( ) {
		close_cover( );
		m_sources.m_ui->close( screen_id );
		m_open = false;
		m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		if( m_sources.m_closed )
			m_sources.m_closed( m_sources.m_context, steady_us( ) - m_start_us );
	}

	// only while open: the first frame hands the presents back to the
	// engine, and the screen fades once what the start leads to is ready.
	void BootScreen::on_frame( void* context, const frame_event_t& event ) {
		auto* screen = static_cast< BootScreen* >( context );
		if( !screen->m_open )
			return;

		// no stage presented: the first frame shows the screen, and the
		// cover goes at the next.
		if( screen->m_framed )
			screen->close_cover( );
		if( !screen->m_framed ) {
			screen->take_cover( );
			screen->m_framed = true;
			if( screen->m_sources.m_presents )
				screen->m_sources.m_presents( screen->m_sources.m_context, false );
			screen->set_progress( first_frame_percent );
			return;
		}

		screen->m_frame_seconds += event.m_frame_time;
		const bool ready       = !screen->m_sources.m_ready || screen->m_sources.m_ready( screen->m_sources.m_context );
		screen->m_ready_frames = ready ? screen->m_ready_frames + 1 : 0;
		if( ready )
			screen->set_progress( ready_percent );
		else
			screen->advance( steady_us( ) );
		if( screen->m_ready_frames >= ready_frames || screen->m_frame_seconds >= give_up_seconds )
			screen->close( );
	}

	SwitchingScreen::~SwitchingScreen( ) {
		remove( );
	}

	bool SwitchingScreen::install( Ui& ui, Events& events ) {
		remove( );
		m_ui     = &ui;
		m_events = &events;
		m_model  = ui.create_model( model_name );
		return m_model != invalid_model && ui.bind_decimal( m_model, "bar", &m_bar ) && ui.bind_text( m_model, "caption", m_caption, sizeof( m_caption ) ) &&
		       ui.add_screen( screen_id, document );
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

		std::snprintf( m_caption, sizeof( m_caption ), "%s", caption ? caption : "" );
		m_seconds = 0.0f;
		m_ui->dirty_all( m_model );
		m_open = m_ui->open( screen_id ) && m_events->add_listener< frame_event_t >( &on_frame, this );
		if( !m_open )
			m_ui->close( screen_id );
		return m_open;
	}

	void SwitchingScreen::close( ) {
		if( !m_open )
			return;

		m_open = false;
		m_events->remove_listener< frame_event_t >( &on_frame, this );
		m_ui->close( screen_id );
	}

	void SwitchingScreen::on_frame( void* context, const frame_event_t& event ) {
		static_cast< SwitchingScreen* >( context )->m_seconds += event.m_frame_time;
	}
}
