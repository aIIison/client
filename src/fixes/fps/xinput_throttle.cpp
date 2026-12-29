#include "xinput_throttle.h"

#include <chrono>

namespace p2sr {

	XInputThrottle* XInputThrottle::m_instance{ };

	namespace {
		// milliseconds on a monotonic clock.
		std::uint64_t now_ms( ) noexcept {
			const auto since = std::chrono::steady_clock::now( ).time_since_epoch( );
			const auto count = std::chrono::duration_cast< std::chrono::milliseconds >( since ).count( );

			return static_cast< std::uint64_t >( count );
		}
	}

	bool xinput_probe_skippable( bool absent, std::uint64_t now, std::uint64_t next_probe ) noexcept {
		return absent && now < next_probe;
	}

	XInputThrottle::XInputThrottle( )
	    : Feature{ "xinput_throttle", "re-probe empty controller slots once per second" } {
		row( "Input", "Fewer controller probes", "Looks for new controllers once a second instead of every frame." );
		performance( );
		goes_in( stage_t::first_frame );
	}

	XInputThrottle::~XInputThrottle( ) {
		remove( );
	}

	void XInputThrottle::install( ) {
		// ask every slot the first time.
		for( std::uint32_t index = 0; index < slot_count; ++index ) {
			m_absent[ index ]     = false;
			m_next_probe[ index ] = 0;
		}

		m_instance = this;

		if( !m_XInputGetState.install< &XInputGetState >( &sdk::XInputGetState, sdk::input_system( ) ) )
			fail( sdk::XInputGetState.signature( ).ported( ) ? "inputsystem XInput signature mismatch"
			                                                 : "not applicable here: this OS has no XInput" );
	}

	void XInputThrottle::remove( ) {
		m_XInputGetState.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	std::string XInputThrottle::detail( ) const {
		return std::to_string( m_skipped.load( std::memory_order_relaxed ) ) + " probes skipped";
	}

	std::uint32_t XInputThrottle::XInputGetState( std::uint32_t slot, void* state ) {
		XInputThrottle* instance = m_instance;
		if( !instance )
			return xinput_device_not_connected;

		const std::uint64_t now = now_ms( );

		// still empty a moment ago? PollXDevices acts on a not-connected result only for a slot it still considers
		// connected, so repeating it for an absent slot changes nothing.
		if( slot < slot_count && instance->on( ) &&
		    xinput_probe_skippable( instance->m_absent[ slot ], now, instance->m_next_probe[ slot ] ) ) {
			instance->m_skipped.fetch_add( 1, std::memory_order_relaxed );
			return xinput_device_not_connected;
		}

		const std::uint32_t result = m_XInputGetState.original( slot, state );

		// remember whether the slot was empty, and when to ask again.
		if( slot < slot_count ) {
			instance->m_absent[ slot ]     = result == xinput_device_not_connected;
			instance->m_next_probe[ slot ] = now + xinput_absent_probe_interval_ms;
		}

		return result;
	}

}
