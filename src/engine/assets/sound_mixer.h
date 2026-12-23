#pragma once

#include "abi.h"
#include "module.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	namespace sdk {
		struct channel_t;
	}

	// the engine's mixer: its channels, and the mutex it holds while it paints them. they are found through the globals
	// S_StopAllSounds names (docs/re/modpacks.md "Sounds", docs/re/dialogue_mute.md).
	struct sound_mixer_t {
		using mutex_fn_t = void( P2SR_THISCALL* )( void* mutex );

		// everything it needs is known on this OS.
		static bool known( const game::engine_signatures_t& signatures ) noexcept;

		// false when a signature isn't found, a global isn't in engine's image, or tier0 lacks the mutex's exports.
		bool find( const Module& engine, const game::engine_signatures_t& signatures );

		void lock( ) const {
			m_lock( m_mutex );
		}

		void unlock( ) const {
			m_unlock( m_mutex );
		}

		void*               m_mutex{ };
		mutex_fn_t          m_lock{ };
		mutex_fn_t          m_unlock{ };
		sdk::channel_t*     m_channels{ };
		std::size_t         m_max_channels{ };
		const int*          m_active_count{ };
		const std::int16_t* m_active_list{ };  // the indices of the playing channels
	};

}
