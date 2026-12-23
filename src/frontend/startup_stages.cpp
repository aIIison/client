#include "startup_stages.h"

#include "engine_signatures.h"
#include "frontend_signatures.h"
#include "module.h"
#include "os.h"
#include "snapshot_memory.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace p2sr {

	StartupStages* StartupStages::m_instance{ };

	StartupStages::~StartupStages( ) {
		remove( );
	}

	bool StartupStages::install( ) {
		if( m_instance && m_instance != this )
			return false;

		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		const char* const                  tier0 = game::portal2_engine_signatures( ).tier0_module;
		if( !names.startup_stage_export || !names.startup_stage_log || !tier0 ) {
			m_problem = "its values aren't known on this OS yet";
			return false;
		}

		// stages count only from this thread.
		m_problem  = nullptr;
		m_thread   = os::current_thread_id( );
		m_instance = this;

		// a client loaded after the engine, not through p2sr, finds tier0 there already.
		if( const std::uintptr_t base = os::find_module( tier0 ) ) {
			hook( base );
			return hooked( );
		}

		// the watch can't be taken back, but it no longer reports anything once this is removed.
		if( !m_watching && !os::watch_library_loads( &library_loaded, nullptr ) ) {
			m_instance = nullptr;
			m_problem  = "module loads can't be watched";

			return false;
		}

		m_watching = true;
		return true;
	}

	// the detour stays in, as a thread may be inside it.
	void StartupStages::remove( ) {
		m_listener         = nullptr;
		m_listener_context = nullptr;
	}

	void StartupStages::set_listener( stage_fn_t listener, void* context ) noexcept {
		m_listener_context = context;
		m_listener         = listener;
	}

	// this runs under the loader lock, before tier0's own code, so nothing here may load a module.
	void StartupStages::library_loaded( const char* name, std::uintptr_t base, std::size_t, void* ) {
		StartupStages* const instance = m_instance;
		const char* const    tier0    = game::portal2_engine_signatures( ).tier0_module;
		if( !instance || instance->hooked( ) )
			return;

		if( tier0 && std::strcmp( name, tier0 ) == 0 )
			instance->hook( base );
	}

	void StartupStages::hook( std::uintptr_t tier0 ) {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		const Module                       module{ Address{ tier0 } };

		// the export, checked before a byte of it changes.
		const Address log{ os::module_export( tier0, names.startup_stage_export ) };
		if( !log || !module.matches( log, names.startup_stage_log ) ) {
			m_problem = "tier0's COM_TimestampedLog wasn't found";
			return;
		}

		// until the original is there, a stage goes nowhere.
		m_original.store( nullptr, std::memory_order_relaxed );

		if( !m_detour.install( log.as< void* >( ), names.startup_stage_log_prologue,
		                       reinterpret_cast< void* >( &COM_TimestampedLog ) ) ) {
			m_problem = "tier0's COM_TimestampedLog couldn't be patched";
			return;
		}

		m_original.store( reinterpret_cast< log_fn_t >( m_detour.trampoline( ) ), std::memory_order_release );
	}

	// this runs on any thread. the message is put together here, so tier0 gets it as finished text.
	void P2SR_CDECL StartupStages::COM_TimestampedLog( const char* format, ... ) {
		StartupStages* const instance = m_instance;
		const log_fn_t       original = instance ? instance->m_original.load( std::memory_order_acquire ) : nullptr;
		if( !original || !format )
			return;

		char         message[ max_message ];
		std::va_list arguments;
		va_start( arguments, format );
		std::vsnprintf( message, sizeof( message ), format, arguments );
		va_end( arguments );

		// the boot screen follows only the main thread.
		if( instance->m_listener && os::current_thread_id( ) == instance->m_thread ) {
			++instance->m_stages;
			instance->m_listener( instance->m_listener_context, format );
		}

		// tier0 logs it as ever.
		original( "%s", message );
	}

}
