#include "load_hooks.h"

#include "callback.h"
#include "frontend_interface.h"
#include "game_modules.h"

namespace p2sr {

	LoadHooks* LoadHooks::m_instance{ };

	LoadHooks::~LoadHooks( ) {
		remove( );
	}

	bool LoadHooks::install( Events& events ) {
		if( m_instance && m_instance != this )
			return false;

		remove( );

		m_events  = &events;
		m_problem = nullptr;

		return events.add_listener< frame_event_t >( member_callback< &LoadHooks::on_frame >, this );
	}

	void LoadHooks::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );

		m_events = nullptr;

		// the hooks come out in the reverse order.
		m_UpdateProgressBar.remove( );
		m_OnLevelLoadingFinished.remove( );
		m_OnLevelLoadingStarted.remove( );
		m_hooked  = false;
		m_loading = false;

		if( m_instance == this )
			m_instance = nullptr;
	}

	bool LoadHooks::add_listener( const load_listener_t& listener ) noexcept {
		if( m_listener_count >= max_listeners )
			return false;

		if( !listener.m_started && !listener.m_progress && !listener.m_finished )
			return false;

		m_listeners[ m_listener_count++ ] = listener;
		return true;
	}

	void LoadHooks::remove_listener( void* context ) noexcept {
		// move the ones that stay together.
		std::size_t kept = 0;

		for( std::size_t index = 0; index < m_listener_count; ++index ) {
			if( m_listeners[ index ].m_context != context )
				m_listeners[ kept++ ] = m_listeners[ index ];
		}

		m_listener_count = kept;
	}

	bool LoadHooks::hook( ) {
		// the engine's object with the three methods.
		const Module engine      = sdk::engine( );
		auto* const  engine_vgui = frontend::find_interface< sdk::IEngineVGui >( engine );
		if( !engine_vgui ) {
			m_problem = "the engine's VEngineVGui001 wasn't found";
			return false;
		}

		// all three or none. the hooks find this object through m_instance, so that comes first.
		m_instance = this;

		if( !m_OnLevelLoadingStarted.install_on_top< &OnLevelLoadingStarted >( &engine_vgui->OnLevelLoadingStarted,
		                                                                       engine ) ||
		    !m_OnLevelLoadingFinished.install_on_top< &OnLevelLoadingFinished >( &engine_vgui->OnLevelLoadingFinished,
		                                                                         engine ) ||
		    !m_UpdateProgressBar.install_on_top< &UpdateProgressBar >( &engine_vgui->UpdateProgressBar, engine ) ) {
			m_UpdateProgressBar.remove( );
			m_OnLevelLoadingFinished.remove( );
			m_OnLevelLoadingStarted.remove( );
			m_instance = nullptr;
			m_problem  = "IEngineVGui's loading screen methods couldn't be hooked";

			return false;
		}

		return true;
	}

	// the engine is there by the first frame, so one is enough.
	void LoadHooks::on_frame( const frame_event_t& ) {
		m_events->remove_listener< frame_event_t >( member_callback< &LoadHooks::on_frame >, this );
		m_hooked = hook( );
	}

	// the listeners hear of the start first, before the engine opens its loading dialog.
	void LoadHooks::OnLevelLoadingStarted( sdk::IEngineVGui* engine_vgui, const char* level, bool local_server ) {
		LoadHooks* hooks = m_instance;

		// the listeners first.
		if( hooks ) {
			hooks->m_loading = true;

			for( std::size_t index = 0; index < hooks->m_listener_count; ++index ) {
				const load_listener_t& listener = hooks->m_listeners[ index ];
				if( listener.m_started )
					listener.m_started( listener.m_context, level, local_server );
			}
		}

		// then the engine.
		m_OnLevelLoadingStarted.original( engine_vgui, level, local_server );
	}

	// of the end they hear last, once the engine has closed it.
	void LoadHooks::OnLevelLoadingFinished( sdk::IEngineVGui* engine_vgui ) {
		// the engine first.
		m_OnLevelLoadingFinished.original( engine_vgui );

		LoadHooks* hooks = m_instance;
		if( !hooks )
			return;

		// then the listeners.
		hooks->m_loading = false;

		for( std::size_t index = 0; index < hooks->m_listener_count; ++index ) {
			const load_listener_t& listener = hooks->m_listeners[ index ];
			if( listener.m_finished )
				listener.m_finished( listener.m_context );
		}
	}

	// the listeners hear of the stage first, so it already shows when the engine repaints for it.
	void LoadHooks::UpdateProgressBar( sdk::IEngineVGui* engine_vgui, int stage ) {
		const LoadHooks*  hooks = m_instance;
		const std::size_t count = hooks ? hooks->m_listener_count : 0;

		for( std::size_t index = 0; index < count; ++index ) {
			const load_listener_t& listener = hooks->m_listeners[ index ];
			if( listener.m_progress )
				listener.m_progress( listener.m_context, stage );
		}

		m_UpdateProgressBar.original( engine_vgui, stage );
	}

}
