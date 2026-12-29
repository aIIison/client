#pragma once

#include "abi.h"
#include "game_modules.h"
#include "linux_build.h"
#include "method_table.h"
#include "signature.h"
#include "stack.h"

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

		static inline MethodTable< CEngine > table{ engine, class_name( ".?AVCEngine@@" ), "7CEngine" };

		// the end of CEngine::Frame once a frame has run. [1: ] is where it clears the time it had added up.
		static constexpr Signature frame_tail{
		    engine,
		    "[1: 0F 57 C0 F3 0F 11 46 18]",
		    "[1: C7 43 18 00 00 00 00] 8D 65",
		};

		// the engine at that place, where each compiler has it in another register.
		static CEngine* at_frame_tail( const os::registers_t& registers ) noexcept {
			return reinterpret_cast< CEngine* >( os::linux_build ? registers.m_ebx : registers.m_esi );
		}

		// Frame's call of the host frame, given that time as the frame's.
		static constexpr Signature host_frame_call{
		    engine,
		    "24 [1: E8 ? ? ? ?] 83 C4 04 8B 46",
		    "83 EC 0C FF 73 18 [1: E8 ? ? ? ?]",
		};

		// Frame's call of the fps_max check (docs/re/latency.md).
		static constexpr Signature frame_ready_call{
		    engine,
		    "8B CE D9 1C 24 [1: E8 ? ? ? ?] 84",
		    "8D 45 E4 83 EC 04 50 83 EC 04 F3 0F 11 04 24 53 [1: E8 ? ? ? ?]",
		};

		// the interval that call fills in, a local of the frame it is in.
		static float target_interval( const Stack& frame ) noexcept {
			return frame.local( os::linux_build ? 0x1c : 0x08 ).to< float >( );
		}
	};

	static_assert( offsetof( CEngine, m_current_time ) == 0x10, "CEngine ABI changed" );
	static_assert( offsetof( CEngine, m_accumulated_time ) == 0x18, "CEngine ABI changed" );
	static_assert( offsetof( CEngine, m_previous_time ) == ( os::linux_build ? 0x1c : 0x20 ), "CEngine ABI changed" );
	static_assert( offsetof( CEngine, m_unknown_time ) == ( os::linux_build ? 0x24 : 0x28 ), "CEngine ABI changed" );

}
