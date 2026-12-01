#include "load_hooks.h"

#include "engine_signatures.h"
#include "frontend_interface.h"
#include "frontend_signatures.h"
#include "vmt.h"

namespace p2sr {

	LoadHooks* LoadHooks::m_instance{ };

	bool LoadHooks::supported( ) noexcept {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		return names.engine_vgui_load_started_slot && names.engine_vgui_load_finished_slot && names.engine_vgui_update_progress_slot;
	}

	LoadHooks::~LoadHooks( ) {
		remove( );
	}

	bool LoadHooks::install( Events& events ) {
		if( !supported( ) || ( m_instance && m_instance != this ) )
			return false;

		remove( );
		m_events  = &events;
		m_problem = nullptr;
		return events.add_listener< frame_event_t >( &on_frame, this );
	}

	void LoadHooks::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );
		m_events = nullptr;
		m_progress.remove( );
		m_finished.remove( );
		m_started.remove( );
		m_hooked  = false;
		m_loading = false;
		if( m_instance == this )
			m_instance = nullptr;
	}

	bool LoadHooks::add_listener( const load_listener_t& listener ) noexcept {
		if( m_listener_count >= max_listeners || ( !listener.m_started && !listener.m_progress && !listener.m_finished ) )
			return false;

		m_listeners[ m_listener_count++ ] = listener;
		return true;
	}

	void LoadHooks::remove_listener( void* context ) noexcept {
		std::size_t kept = 0;
		for( std::size_t index = 0; index < m_listener_count; ++index ) {
			if( m_listeners[ index ].m_context != context )
				m_listeners[ kept++ ] = m_listeners[ index ];
		}
		m_listener_count = kept;
	}

	void LoadHooks::set_progress_filter( progress_filter_fn_t filter, void* context ) noexcept {
		m_filter         = filter;
		m_filter_context = context;
	}

	// the engine's VEngineVGui001 is one object with one vtable, so each
	// method has one slot to swap.
	bool LoadHooks::hook( ) noexcept {
		const game::engine_signatures_t&   engine      = game::portal2_engine_signatures( );
		const game::frontend_signatures_t& names       = game::portal2_frontend_signatures( );
		void*                              engine_vgui = frontend::create_interface( engine.engine_module, frontend::engine_vgui_interface );
		if( !engine_vgui ) {
			m_problem = "the engine's VEngineVGui001 wasn't found";
			return false;
		}

		m_instance = this;
		if( !m_started.install( vmt_slot( engine_vgui, names.engine_vgui_load_started_slot ), reinterpret_cast< void* >( &OnLevelLoadingStarted ) ) ||
		    !m_finished.install( vmt_slot( engine_vgui, names.engine_vgui_load_finished_slot ), reinterpret_cast< void* >( &OnLevelLoadingFinished ) ) ||
		    !m_progress.install( vmt_slot( engine_vgui, names.engine_vgui_update_progress_slot ), reinterpret_cast< void* >( &UpdateProgressBar ) ) ) {
			m_progress.remove( );
			m_finished.remove( );
			m_started.remove( );
			m_instance = nullptr;
			m_problem  = "IEngineVGui's loading screen methods couldn't be hooked";
			return false;
		}

		return true;
	}

	// once: the engine is up by the first frame.
	void LoadHooks::on_frame( void* context, const frame_event_t& ) {
		auto* hooks = static_cast< LoadHooks* >( context );
		hooks->m_events->remove_listener< frame_event_t >( &on_frame, context );
		hooks->m_hooked = hooks->hook( );
	}

	// the listeners see the start before the engine's GameUI opens its
	// loading dialog for it.
	void P2SR_THISCALL_HOOK LoadHooks::OnLevelLoadingStarted( void* self P2SR_EDX, const char* level, bool local_server ) {
		LoadHooks* hooks = m_instance;
		if( hooks ) {
			hooks->m_loading = true;
			for( std::size_t index = 0; index < hooks->m_listener_count; ++index ) {
				const load_listener_t& listener = hooks->m_listeners[ index ];
				if( listener.m_started )
					listener.m_started( listener.m_context, level, local_server );
			}
		}

		const auto original = hooks ? hooks->m_started.previous< started_fn_t >( ) : nullptr;
		if( original )
			original( self, level, local_server );
	}

	void P2SR_THISCALL_HOOK LoadHooks::OnLevelLoadingFinished( void* self P2SR_EDX ) {
		LoadHooks* hooks    = m_instance;
		const auto original = hooks ? hooks->m_finished.previous< finished_fn_t >( ) : nullptr;
		if( original )
			original( self );
		if( !hooks )
			return;

		hooks->m_loading = false;
		for( std::size_t index = 0; index < hooks->m_listener_count; ++index ) {
			const load_listener_t& listener = hooks->m_listeners[ index ];
			if( listener.m_finished )
				listener.m_finished( listener.m_context );
		}
	}

	// the listeners see the stage first, so the repaint the engine may do
	// for it already shows it.
	void P2SR_THISCALL_HOOK LoadHooks::UpdateProgressBar( void* self P2SR_EDX, std::int32_t stage ) {
		LoadHooks* hooks    = m_instance;
		const auto original = hooks ? hooks->m_progress.previous< progress_fn_t >( ) : nullptr;
		if( !original )
			return;

		for( std::size_t index = 0; index < hooks->m_listener_count; ++index ) {
			const load_listener_t& listener = hooks->m_listeners[ index ];
			if( listener.m_progress )
				listener.m_progress( listener.m_context, stage );
		}
		if( !hooks->m_filter || hooks->m_filter( hooks->m_filter_context, stage ) )
			original( self, stage );
	}

}
