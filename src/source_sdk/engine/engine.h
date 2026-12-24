#pragma once

#include "game_modules.h"
#include "linux_build.h"
#include "method_table.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// CEngine, but only the times its Frame keeps (docs/re/latency.md), on Plat_FloatTime's clock. GCC puts a double
	// at a multiple of four bytes, MSVC at one of eight.
	struct CEngine {
		std::uint8_t m_unknown_00[ 0x10 ];
		double       m_current_time;
		float        m_accumulated_time;  // the real time since the last frame ran
		double       m_previous_time;     // when Frame last added to it
		float        m_unknown_time;      // what this one is isn't known

		static inline MethodTable< CEngine > table{ engine, class_name( ".?AVCEngine@@" ), on_linux( "7CEngine" ) };
	};

	static_assert( offsetof( CEngine, m_current_time ) == 0x10, "CEngine ABI changed" );
	static_assert( offsetof( CEngine, m_accumulated_time ) == 0x18, "CEngine ABI changed" );
	static_assert( offsetof( CEngine, m_previous_time ) == ( os::linux_build ? 0x1c : 0x20 ), "CEngine ABI changed" );
	static_assert( offsetof( CEngine, m_unknown_time ) == ( os::linux_build ? 0x24 : 0x28 ), "CEngine ABI changed" );

}
