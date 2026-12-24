#pragma once

#include "engine/sound.h"
#include "tier0/threads.h"

#include <cstdint>

namespace p2sr {

	// the engine's mixer: its channels, and the mutex it holds while it paints them (docs/re/modpacks.md "Sounds",
	// docs/re/dialogue_mute.md).
	struct sound_mixer_t {
		using mutex_fn_t = function_pointer_t< void( sdk::CThreadMutex* mutex ) >;

		// false when it isn't found, a global isn't in the engine's image, or the mutex's functions aren't exported.
		bool find( );

		void lock( ) const {
			m_lock( m_mutex );
		}

		void unlock( ) const {
			m_unlock( m_mutex );
		}

		sdk::CThreadMutex*  m_mutex{ };
		mutex_fn_t          m_lock{ };
		mutex_fn_t          m_unlock{ };
		sdk::channel_t*     m_channels{ };  // sdk::max_channels
		const int*          m_active_count{ };
		const std::int16_t* m_active_list{ };  // the indices of the playing channels
	};

}
