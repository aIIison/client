#pragma once

#include <cstddef>
#include <cstdint>

namespace p2sr::os::thread_storage {
	// Linux only. Redirect the lookup while each game library loads, but pass every call to glibc until the
	// first frame identifies the owners of the blocks that live as long as the game.
	bool prepare( ) noexcept;
	bool redirect( std::uintptr_t library ) noexcept;
	bool used( ) noexcept;
	bool enable( const std::uintptr_t* owners, std::size_t count ) noexcept;
	void disable( ) noexcept;

#if defined( __linux__ )
	// The i386 GNU TLS ABI passes this pair by address in eax.
	struct index_t {
		std::size_t m_module;
		std::size_t m_offset;
	};

	using lookup_t = void*(__attribute__( ( regparm( 1 ) ) ) *)( const index_t* );

	// The same lookup with a supplied fallback, for checking a miss without giving glibc an invalid module.
	void* resolve( const index_t* index, lookup_t fallback );

	__attribute__( ( regparm( 1 ), no_caller_saved_registers ) ) void* lookup( const index_t* index );
#endif
}
