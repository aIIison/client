#pragma once

#include "inputsystem/input_system.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// slots that last reported ERROR_DEVICE_NOT_CONNECTED are re-probed at most this often; a connected controller is
	// still read on every poll.
	inline constexpr std::uint64_t xinput_absent_probe_interval_ms{ 1000 };

	// XInputGetState's result for an empty slot (winerror.h's ERROR_DEVICE_NOT_CONNECTED), spelled out so fixes/ needs
	// no OS header.
	inline constexpr std::uint32_t xinput_device_not_connected{ 1167 };

	// whether one XInputGetState call may reuse the slot's last not-connected result instead of asking the driver.
	bool xinput_probe_skippable( bool absent, std::uint64_t now, std::uint64_t next_probe ) noexcept;

	// xinput_throttle: asks an empty controller slot for its state once a second instead of on every input poll.
	// inputsystem polls all four slots, and each call for an empty one fails through the Steam overlay's XInput hooks,
	// which enumerate devices on the main thread.
	class XInputThrottle {
	public:
		~XInputThrottle( );

		bool install( );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_XInputGetState.installed( );
		}

		std::uint64_t skipped_count( ) const noexcept {
			return m_skipped.load( std::memory_order_relaxed );
		}

	private:
		static std::uint32_t XInputGetState( std::uint32_t slot, void* state );

		static XInputThrottle* m_instance;

		static inline Hook< sdk::XInputGetState_t > m_XInputGetState;

		static constexpr std::uint32_t slot_count{ 4 };

		// each controller slot: whether it was empty, and when to ask again (now_ms).
		bool          m_absent[ slot_count ]{ };
		std::uint64_t m_next_probe[ slot_count ]{ };

		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint64_t > m_skipped{ };
	};

}
