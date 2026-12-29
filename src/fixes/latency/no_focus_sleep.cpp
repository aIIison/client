#include "no_focus_sleep.h"

#include "interface_factory.h"

namespace p2sr {

	NoFocusSleep* NoFocusSleep::m_instance{ };

	NoFocusSleep::~NoFocusSleep( ) {
		remove( );
	}

	bool NoFocusSleep::install( const portal2_modules_t& modules ) {
		// the input system's one object (docs/re/fixes.md).
		auto* const input = sdk::InterfaceFactory{ modules.m_input_system }.get< sdk::IInputSystem >( );
		if( m_instance || !input )
			return false;

		// put ours in its place.
		m_skipped.store( 0, std::memory_order_relaxed );
		m_instance = this;

		if( m_SleepUntilInput.install< &SleepUntilInput >( &input->SleepUntilInput, modules.m_input_system ) )
			return true;

		m_instance = nullptr;
		return false;
	}

	void NoFocusSleep::remove( ) {
		m_enabled.store( false, std::memory_order_relaxed );
		if( m_instance != this )
			return;

		m_SleepUntilInput.remove( );
		m_instance = nullptr;
	}

	void NoFocusSleep::SleepUntilInput( sdk::IInputSystem* input, int max_sleep_ms ) {
		NoFocusSleep* const fix     = m_instance;
		const bool          enabled = fix && fix->m_enabled.load( std::memory_order_relaxed );

		// only a wait that was asked for and dropped counts.
		if( enabled && max_sleep_ms != 0 )
			fix->m_skipped.fetch_add( 1, std::memory_order_relaxed );

		m_SleepUntilInput.original( input, no_focus_sleep_time( enabled, max_sleep_ms ) );
	}

}
