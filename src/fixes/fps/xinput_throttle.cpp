#include "xinput_throttle.h"

#include "address.h"
#include "fixes_signatures.h"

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

	XInputThrottle::~XInputThrottle( ) {
		remove( );
	}

	bool XInputThrottle::install( const portal2_modules_t& modules ) {
		if( m_instance || m_get_state.installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_input_system || !game || !game->xinput_get_state_call )
			return false;

		// the operand of PollXDevices' indirect call is inputsystem's stored XInputGetState pointer, filled once from
		// XInput1_3.dll at startup.
		const Address call = modules.m_input_system.find( game->xinput_get_state_call );
		auto*         slot = call.operand< void** >( game->xref_xinput_get_state_pointer );
		if( !slot || !modules.m_input_system.contains( Address{ slot }, sizeof( void* ) ) || !*slot )
			return false;

		// ask every slot the first time.
		for( std::uint32_t index = 0; index < slot_count; ++index ) {
			m_absent[ index ]     = false;
			m_next_probe[ index ] = 0;
		}

		m_instance = this;

		if( !m_get_state.install( slot, reinterpret_cast< void* >( &GetState ) ) ) {
			m_instance = nullptr;
			return false;
		}

		return true;
	}

	void XInputThrottle::remove( ) {
		m_get_state.remove( );
		m_enabled.store( false, std::memory_order_relaxed );

		if( m_instance == this )
			m_instance = nullptr;
	}

	std::uint32_t P2SR_STDCALL XInputThrottle::GetState( std::uint32_t user_index, void* state ) {
		XInputThrottle* instance = m_instance;
		auto            original = instance ? instance->m_get_state.previous< get_state_fn_t >( ) : nullptr;
		if( !original )
			return xinput_device_not_connected;

		const std::uint64_t now = now_ms( );

		// still empty a moment ago? PollXDevices acts on a not-connected result only for a slot it still considers
		// connected, so repeating it for an absent slot changes nothing.
		if( user_index < slot_count && instance->enabled( ) &&
		    xinput_probe_skippable( instance->m_absent[ user_index ], now, instance->m_next_probe[ user_index ] ) ) {
			instance->m_skipped.fetch_add( 1, std::memory_order_relaxed );
			return xinput_device_not_connected;
		}

		const std::uint32_t result = original( user_index, state );

		// remember whether the slot was empty, and when to ask again.
		if( user_index < slot_count ) {
			instance->m_absent[ user_index ]     = result == xinput_device_not_connected;
			instance->m_next_probe[ user_index ] = now + xinput_absent_probe_interval_ms;
		}

		return result;
	}

}
