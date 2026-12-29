#pragma once

#include "feature.h"
#include "inputsystem/input_system.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace p2sr {

	// the wait SleepUntilInput is asked for: the engine's own while the row is off, none while it is on.
	inline int no_focus_sleep_time( bool enabled, int requested ) noexcept {
		return enabled ? 0 : requested;
	}

	// no_focus_sleep: lets the game run at its focused rate while its window isn't focused. the engine then hands the
	// input system a few milliseconds a frame to wait for input (CInputSystem::SleepUntilInput), well below the frame
	// cap; the row makes that wait 0. game thread only.
	class NoFocusSleep : public Feature< NoFocusSleep > {
	public:
		NoFocusSleep( );
		~NoFocusSleep( ) override;

		void install( ) override;
		void remove( ) override;

		std::string detail( ) const override;

	private:
		static void SleepUntilInput( sdk::IInputSystem* input, int max_sleep_ms );

		static NoFocusSleep* m_instance;

		static inline Hook< void( sdk::IInputSystem* input, int max_sleep_ms ) > m_SleepUntilInput;

		std::atomic< std::uint64_t > m_skipped{ };  // waits asked for and dropped
	};

}
