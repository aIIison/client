#pragma once

#include "hook.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// an inline hook: the first bytes of a function become a jump to the
	// replacement, and a trampoline runs those bytes and jumps back, so the
	// replacement can call the original. for functions no vtable reaches,
	// such as a virtual every entity class shares. the caller proves with a
	// signature that the moved bytes are whole instructions that don't
	// depend on where they run (no relative call, jump or branch).
	// it belongs in memory/ next to VmtHook; it lives here until a memory/
	// task moves it.
	class Detour {
	public:
		// the moved bytes must hold the 5-byte jump and fit the trampoline.
		static constexpr std::size_t min_prologue{ 5 };
		static constexpr std::size_t max_prologue{ 16 };

		Detour( ) = default;
		~Detour( );
		Detour( const Detour& )            = delete;
		Detour& operator=( const Detour& ) = delete;

		// false, changing nothing, when the function's bytes can't be patched.
		bool install( void* function, std::size_t prologue, void* replacement );

		// restore the function. false when another tool patched it after us:
		// then its bytes stay as they are and the trampoline stays allocated,
		// because the other tool's hook may still call through ours.
		bool remove( );

		bool installed( ) const noexcept {
			return m_patch.installed( );
		}

		// the original function: the moved bytes, then a jump back.
		void* trampoline( ) const noexcept {
			return m_trampoline;
		}

	private:
		BytePatch     m_patch;
		std::uint8_t* m_trampoline{ };
		std::size_t   m_trampoline_size{ };
	};

}
