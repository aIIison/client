#pragma once

#include "tier1/convar.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	class ConsoleCommandRegistry;
	class Report;

	// the engine's own threads, which a savestate waits for: one that is caught halfway through one of its lock-free
	// structures would leave it inconsistent. they are switched off by their variables' values, and back on.
	class EngineThreads {
	public:
		void connect( const ConsoleCommandRegistry& commands );

		// a savestate waits from now on. while a level still comes in the threads stay on: as it is in, the engine asks
		// mat_queue_mode, only once, whether it may draw that level on a second thread at all.
		void go_idle( bool in_map );

		// the start of a frame of that wait. true once they had time to finish what they have.
		bool next_frame( bool in_map );

		// next_frame( ) will say so in a frame in a map.
		bool nearly_idle( ) const noexcept {
			return m_frames <= 1;
		}

		// late in the frame, after everything that may have set the variables back (a fix re-asserting the render queue):
		// the engine reads them after it.
		void keep_off( );

		void back_on( );

		bool off( ) const noexcept {
			return m_off;
		}

		// threads_off: whether they are asked to be, then each variable's value as the engine reads it.
		void report( Report& report ) const;

	private:
		struct variable_t {
			sdk::ConVar* m_variable{ };
			int          m_integer{ };  // the player's own, while it is off
			float        m_float{ };
		};

		void turn_off( );

		std::array< variable_t, 4 > m_variables{ };
		std::uint32_t               m_frames{ };  // that the threads still get
		bool                        m_off{ };
	};

}
