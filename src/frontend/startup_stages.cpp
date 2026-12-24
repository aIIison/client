#include "startup_stages.h"

#include "address.h"
#include "engine_signatures.h"
#include "os.h"
#include "snapshot_memory.h"
#include "tier0/timestamped_log.h"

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

		// stages count only from this thread.
		m_problem  = nullptr;
		m_thread   = os::current_thread_id( );
		m_instance = this;

		// a client loaded after the engine, not through p2sr, finds tier0 there already.
		if( const Module tier0{ game::portal2_engine_signatures( ).tier0_module } ) {
			hook( tier0 );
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

		if( std::strcmp( name, tier0 ) == 0 )
			instance->hook( Module{ Address{ base } } );
	}

	void StartupStages::hook( const Module& tier0 ) {
		// the game isn't known yet, so only this has its tier0.
		const found_signature_t log = sdk::COM_TimestampedLog.signature( ).find( tier0 );
		if( !log )
			m_problem = "tier0's COM_TimestampedLog wasn't found";
		else if( !m_COM_TimestampedLog.install< &COM_TimestampedLog >( { log } ) )
			m_problem = "tier0's COM_TimestampedLog couldn't be patched";
	}

	// this runs on any thread. the message is put together here, so tier0 gets it as finished text.
	void StartupStages::COM_TimestampedLog( const char* format, ... ) {
		StartupStages* const instance = m_instance;
		if( !instance || !format )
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
		m_COM_TimestampedLog.original( "%s", message );
	}

}
