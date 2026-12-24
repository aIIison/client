#pragma once

#include "inputsystem/input_system.h"
#include "portal2_context.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// the wait SleepUntilInput is asked for: the engine's own while the row is off, none while it is on.
	inline int no_focus_sleep_time( bool enabled, int requested ) noexcept {
		return enabled ? 0 : requested;
	}

	// no_focus_sleep: lets the game run at its focused rate while its window isn't focused. the engine then hands the
	// input system a few milliseconds a frame to wait for input (CInputSystem::SleepUntilInput), well below the frame
	// cap; the row makes that wait 0. game thread only.
	class NoFocusSleep {
	public:
		NoFocusSleep( ) = default;
		~NoFocusSleep( );
		NoFocusSleep( const NoFocusSleep& )            = delete;
		NoFocusSleep& operator=( const NoFocusSleep& ) = delete;

		// false, changing nothing, when the input system isn't there or its function isn't its own.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_SleepUntilInput.installed( );
		}

		// waits that were asked for and dropped so far.
		std::uint64_t skipped_count( ) const noexcept {
			return m_skipped.load( std::memory_order_relaxed );
		}

	private:
		static void SleepUntilInput( sdk::IInputSystem* input, int max_sleep_ms );

		static NoFocusSleep* m_instance;

		static inline Hook< void( sdk::IInputSystem* input, int max_sleep_ms ) > m_SleepUntilInput;

		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint64_t > m_skipped{ };
	};

}
