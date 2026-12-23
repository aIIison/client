#include "load_hooks.h"

#include "callback.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "interfaces/engine.h"

namespace p2sr {

	LoadHooks* LoadHooks::m_instance{ };

	bool LoadHooks::supported( ) noexcept {
		const game::engine_signatures_t& names = game::portal2_engine_signatures( );
		return names.engine_vgui_load_started_slot && names.engine_vgui_load_finished_slot &&
		       names.engine_vgui_update_progress_slot;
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

		return events.add_listener< frame_event_t >( member_callback< &LoadHooks::on_frame >, this );
	}

	void LoadHooks::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );

		m_events = nullptr;

		// the hooks come out in the reverse order.
		m_progress.remove( );
		m_finished.remove( );
		m_started.remove( );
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

	// the engine's VEngineVGui001 is one object, so each method has one slot.
	bool LoadHooks::hook( ) noexcept {
		// the engine's object with the three methods.
		auto* engine_vgui =
		    frontend::find_interface< sdk::IEngineVGui >( game::portal2_engine_signatures( ).engine_module );
		if( !engine_vgui ) {
			m_problem = "the engine's VEngineVGui001 wasn't found";
			return false;
		}

		// all three or none. the hooks find this object through m_instance, so that comes first.
		m_instance = this;

		if( !m_started.install( engine_vgui->OnLevelLoadingStartedSlot( ),
		                        reinterpret_cast< void* >( &OnLevelLoadingStarted ) ) ||
		    !m_finished.install( engine_vgui->OnLevelLoadingFinishedSlot( ),
		                         reinterpret_cast< void* >( &OnLevelLoadingFinished ) ) ||
		    !m_progress.install( engine_vgui->UpdateProgressBarSlot( ),
		                         reinterpret_cast< void* >( &UpdateProgressBar ) ) ) {
			m_progress.remove( );
			m_finished.remove( );
			m_started.remove( );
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
	void P2SR_THISCALL_HOOK LoadHooks::OnLevelLoadingStarted( void* self P2SR_EDX, const char* level,
	                                                          bool local_server ) {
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
		const auto original = hooks ? hooks->m_started.previous< started_fn_t >( ) : nullptr;
		if( original )
			original( self, level, local_server );
	}

	// of the end they hear last, once the engine has closed it.
	void P2SR_THISCALL_HOOK LoadHooks::OnLevelLoadingFinished( void* self P2SR_EDX ) {
		// the engine first.
		LoadHooks* hooks    = m_instance;
		const auto original = hooks ? hooks->m_finished.previous< finished_fn_t >( ) : nullptr;
		if( original )
			original( self );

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

		original( self, stage );
	}

}
