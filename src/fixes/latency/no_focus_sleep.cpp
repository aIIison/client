#include "no_focus_sleep.h"

#include "address.h"
#include "fixes_signatures.h"
#include "interface_factory.h"

namespace p2sr {

	NoFocusSleep* NoFocusSleep::m_instance{ };

	NoFocusSleep::~NoFocusSleep( ) {
		remove( );
	}

	bool NoFocusSleep::install( const portal2_modules_t& modules ) {
		if( m_instance || m_sleep.installed( ) || !modules.m_input_system )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !game || !game->input_system_interface || !game->sleep_until_input_slot )
			return false;

		// the input system's one object and its vtable (docs/re/fixes.md).
		auto* input_system = static_cast< void*** >(
		    sdk::InterfaceFactory{ modules.m_input_system }.get( game->input_system_interface ) );
		if( !input_system || !*input_system )
			return false;

		// the slot and the function in it have to be the input system's own.
		void** slot = *input_system + game->sleep_until_input_slot;
		if( !modules.m_input_system.contains( Address{ slot }, sizeof( void* ) ) ||
		    !modules.m_input_system.contains( Address{ *slot }, 1 ) )
			return false;

		// put ours in its place.
		m_skipped.store( 0, std::memory_order_relaxed );
		m_instance = this;

		if( !m_sleep.install( slot, reinterpret_cast< void* >( &SleepUntilInput ) ) ) {
			m_instance = nullptr;
			return false;
		}

		return true;
	}

	void NoFocusSleep::remove( ) {
		m_sleep.remove( );
		m_enabled.store( false, std::memory_order_relaxed );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void P2SR_THISCALL_HOOK NoFocusSleep::SleepUntilInput( void* self P2SR_EDX, int max_sleep_ms ) {
		NoFocusSleep* fix      = m_instance;
		const auto    original = fix ? fix->m_sleep.previous< sleep_fn_t >( ) : nullptr;
		if( !original )
			return;

		// only a wait that was asked for and dropped counts.
		const bool enabled = fix->m_enabled.load( std::memory_order_relaxed );
		if( enabled && max_sleep_ms != 0 )
			fix->m_skipped.fetch_add( 1, std::memory_order_relaxed );

		original( self, no_focus_sleep_time( enabled, max_sleep_ms ) );
	}

}
