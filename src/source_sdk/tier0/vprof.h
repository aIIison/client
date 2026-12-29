#pragma once

#include "exported.h"
#include "game_modules.h"

#include <cstddef>
#include <cstdint>

// tier0's profiler (the public SDK's vprof.h), only for whether it runs.
namespace p2sr::sdk {

	struct CVProfile {
		std::uint8_t m_unknown_0000[ 0x100c ];
		int          m_enabled;

		bool IsEnabled( ) const noexcept {
			return m_enabled != 0;
		}
	};
	static_assert( offsetof( CVProfile, m_enabled ) == 0x100c, "CVProfile ABI changed" );

	inline constexpr ExportedGlobal< CVProfile > g_VProfCurrentProfile{ tier0, "g_VProfCurrentProfile" };

}
