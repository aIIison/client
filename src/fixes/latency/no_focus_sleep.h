#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// the wait SleepUntilInput is asked for: the engine's own while the row
	// is off, none while it is on.
	inline int no_focus_sleep_time( bool enabled, int requested ) noexcept {
		return enabled ? 0 : requested;
	}

	// no_focus_sleep (#563): while the game window isn't focused, the engine
	// hands the input system a few milliseconds a frame to wait for input
	// (CInputSystem::SleepUntilInput), which holds a background game well
	// below its frame cap. With the row on that wait is 0, so an unfocused
	// game runs at its focused rate; off, the engine's own wait passes
	// through. The input system's slot is replaced once at install, as
	// xinput_throttle replaces its stored XInput pointer. Game thread only.
	class NoFocusSleep {
	public:
		NoFocusSleep( ) = default;
		~NoFocusSleep( );
		NoFocusSleep( const NoFocusSleep& )            = delete;
		NoFocusSleep& operator=( const NoFocusSleep& ) = delete;

		// replaces SleepUntilInput's slot in the input system's vtable; false,
		// changing nothing, when this OS has no slot or the interface isn't there.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_sleep.installed( );
		}

		std::uint64_t skipped_count( ) const noexcept {
			return m_skipped.load( std::memory_order_relaxed );
		}

	private:
		using sleep_fn_t = void( P2SR_THISCALL* )( void*, int );

		static void P2SR_THISCALL_HOOK SleepUntilInput( void* self P2SR_EDX, int max_sleep_ms );

		static NoFocusSleep* m_instance;

		VmtHook                      m_sleep;
		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint64_t > m_skipped{ };
	};

}
