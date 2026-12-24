#include "detour.h"

#include "address.h"
#include "os.h"
#include "x86.h"

#include <cstring>
#include <vector>

// making and removing a detour and its trampoline.

namespace p2sr {
	Detour::~Detour( ) {
		remove( );
	}

	bool Detour::install( void* function, std::size_t prologue, void* replacement ) {
		if( installed( ) || !function || !replacement )
			return false;

		if( prologue < min_prologue || prologue > max_prologue )
			return false;

		// a page for the trampoline.
		const std::size_t size       = os::page_size( );
		auto*             trampoline = static_cast< std::uint8_t* >( os::allocate_pages( size, os::protection_t::read_write ) );
		if( !trampoline )
			return false;

		// it holds the moved bytes, then a jump to the first byte after them.
		auto* const code = static_cast< std::uint8_t* >( function );
		const auto  back = x86::relative_jump( Address{ trampoline + prologue }, Address{ code + prologue } );
		std::memcpy( trampoline, code, prologue );
		std::memcpy( trampoline + prologue, back.data( ), back.size( ) );

		// make it runnable.
		os::protection_t ignored{ };
		if( back.empty( ) || !os::protect( trampoline, size, os::protection_t::read_execute, &ignored ) ) {
			os::free_pages( trampoline, size );
			return false;
		}

		os::flush_instruction_cache( trampoline, size );

		// the trampoline is set first: another thread may enter the replacement, which calls trampoline( ), the
		// moment the jump is written.
		m_trampoline      = trampoline;
		m_trampoline_size = size;

		// the function's own bytes are patched only while they still are the ones copied above; the spare bytes
		// after the jump become nops.
		const std::vector< std::uint8_t > expected( code, code + prologue );
		const auto                        jump = x86::relative_jump( Address{ function }, Address{ replacement }, prologue );

		if( !m_patch.install( function, expected, jump ) ) {
			m_trampoline      = nullptr;
			m_trampoline_size = 0;
			os::free_pages( trampoline, size );

			return false;
		}

		return true;
	}

	bool Detour::remove( ) {
		if( !installed( ) )
			return true;

		// the page couldn't be unprotected: still patched, so still ours.
		const bool restored = m_patch.remove( );

		if( m_patch.installed( ) )
			return false;

		// another tool's hook over ours still calls the replacement, which needs the trampoline.
		if( !restored )
			return false;

		os::free_pages( m_trampoline, m_trampoline_size );
		m_trampoline      = nullptr;
		m_trampoline_size = 0;

		return true;
	}
}
