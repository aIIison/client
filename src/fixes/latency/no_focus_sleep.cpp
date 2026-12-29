#include "no_focus_sleep.h"

#include "fixes.h"
#include "interface_factory.h"

namespace p2sr {

	NoFocusSleep* NoFocusSleep::m_instance{ };

	NoFocusSleep::NoFocusSleep( )
	    : Feature{ "no_focus_sleep",
	               "keep the game running at full speed while its window isn't focused, instead of pausing a little "
	               "every frame to save power" } {
		row( "Fixes", "Full speed in the background",
		     "The game doesn't slow down while another window is in front." );
		off_by_default( );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	NoFocusSleep::~NoFocusSleep( ) {
		remove( );
	}

	void NoFocusSleep::install( ) {
		// the input system's one object (docs/re/fixes.md).
		const Module module = get< Fixes >( ).modules( ).m_input_system;
		auto* const  input  = sdk::InterfaceFactory{ module }.get< sdk::IInputSystem >( );

		// put ours in its function's place.
		m_skipped.store( 0, std::memory_order_relaxed );
		m_instance = this;

		if( !input || !m_SleepUntilInput.install< &SleepUntilInput >( &input->SleepUntilInput, module ) )
			fail( "the input system or its SleepUntilInput slot wasn't found on this build; an unfocused game still "
			      "slows down" );
	}

	void NoFocusSleep::remove( ) {
		if( m_instance != this )
			return;

		m_SleepUntilInput.remove( );
		m_instance = nullptr;
	}

	std::string NoFocusSleep::detail( ) const {
		return std::to_string( m_skipped.load( std::memory_order_relaxed ) ) + " waits skipped";
	}

	void NoFocusSleep::SleepUntilInput( sdk::IInputSystem* input, int max_sleep_ms ) {
		NoFocusSleep* const fix     = m_instance;
		const bool          enabled = fix && fix->on( );

		// only a wait that was asked for and dropped counts.
		if( enabled && max_sleep_ms != 0 )
			fix->m_skipped.fetch_add( 1, std::memory_order_relaxed );

		m_SleepUntilInput.original( input, no_focus_sleep_time( enabled, max_sleep_ms ) );
	}

}
