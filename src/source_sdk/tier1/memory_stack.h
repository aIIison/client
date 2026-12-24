#pragma once

#include "function.h"
#include "game_modules.h"
#include "linux_build.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// a stack of memory that is reserved whole and committed bit by bit (the public SDK's memstack.h). each module that
	// uses it has its own copy of the code; these are the material system's.
	struct CMemoryStack {
		// GCC's build ends before m_commitSize.
		static constexpr std::size_t size{ os::linux_build ? 0x20 : 0x28 };

		static inline Function< bool( CMemoryStack* stack, const char* name, std::uint32_t max_size,
		                              std::uint32_t commit_size, std::uint32_t initial_commit,
		                              std::uint32_t alignment ) >
		    Init{ material_system,
		          "55 8B EC 8B 45 0C 83 EC 24 53 56 8B F1 8B 4D 18 83 C1 03 57 8B 7D 08 83 E1 FC C6 46 11 00 89 46 18 "
		          "89 4E 1C",
		          on_linux( "55 57 56 53 83 EC 14 8B 74 24 28 8B 5C 24 3C 8B 44 24 30 C6 46 11 00 89 46 18 8D 43 03 "
		                    "83 E0 FC 89 46 1C" ) };

		static inline Function< void( CMemoryStack* stack ) > Term{
		    material_system,
		    "53 56 8B F1 8B 4E 0C 33 DB 3B CB 74 ? 3B 4E 04 73 ? 8B 56 1C 4A 8B C2 F7 D0 23 C2 03 C1 3B C1 72 ? 3B 06 "
		    "77 ? 89 06 38 5E 11",
		    on_linux( "53 83 EC 08 8B 5C 24 10 8B 43 0C 85 C0 74 ? 3B 43 04 72 ? 8B 15 ? ? ? ? 83 EC 08 83 E0 FC 8B 0A "
		              "FF 70 FC 52 FF 51 08 C7 43 0C 00 00 00 00" ) };

		std::uint8_t  m_unknown_00[ 0x18 ];
		std::uint32_t m_maxSize;
		std::uint32_t m_alignment;
		std::uint32_t m_commitSize;
		std::uint32_t m_minCommit;

		// what Init takes as commit_size. GCC's doesn't look at it.
		std::uint32_t commit_size( ) const noexcept {
			return os::linux_build ? 0 : m_commitSize;
		}
	};
	static_assert( offsetof( CMemoryStack, m_maxSize ) == 0x18, "CMemoryStack ABI changed" );
	static_assert( offsetof( CMemoryStack, m_alignment ) == 0x1c, "CMemoryStack ABI changed" );
	static_assert( offsetof( CMemoryStack, m_commitSize ) == 0x20, "CMemoryStack ABI changed" );

}
