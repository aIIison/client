#include "load_hooks.h"

#include "frontend_interface.h"
#include "game_modules.h"

namespace p2sr {

	LoadHooks* LoadHooks::m_instance{ };

	LoadHooks::LoadHooks( ) : SelfAdding{ "load_hooks", stage_t::loading } {
	}

	LoadHooks::~LoadHooks( ) {
		remove( );
	}

	// the engine is there by the first frame.
	void LoadHooks::first_frame( ) {
		m_hook_problem = nullptr;
		m_hooked       = hook( );
	}

	void LoadHooks::remove( ) {
		// the hooks come out in the reverse order.
		m_UpdateProgressBar.remove( );
		m_OnLevelLoadingFinished.remove( );
		m_OnLevelLoadingStarted.remove( );
		m_hooked         = false;
		m_loading        = false;
		m_listener_count = 0;

		if( m_instance == this )
			m_instance = nullptr;
	}

	std::string LoadHooks::status( ) const {
		if( m_hook_problem )
			return std::string{ "load hooks: unavailable, " } + m_hook_problem;

		return m_hooked ? "load hooks: hooked" : "load hooks: waiting for the engine";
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
			m_hook_problem = "the engine's VEngineVGui001 wasn't found";
			return false;
		}

		// all three or none. the hooks find this object through m_instance, so that comes first.
		m_instance = this;

		if( !m_OnLevelLoadingStarted.install< &OnLevelLoadingStarted >( &engine_vgui->OnLevelLoadingStarted, engine ) ||
		    !m_OnLevelLoadingFinished.install< &OnLevelLoadingFinished >( &engine_vgui->OnLevelLoadingFinished,
		                                                                  engine ) ||
		    !m_UpdateProgressBar.install< &UpdateProgressBar >( &engine_vgui->UpdateProgressBar, engine ) ) {
			m_UpdateProgressBar.remove( );
			m_OnLevelLoadingFinished.remove( );
			m_OnLevelLoadingStarted.remove( );
			m_instance     = nullptr;
			m_hook_problem = "IEngineVGui's loading screen methods couldn't be hooked";

			return false;
		}

		return true;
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
