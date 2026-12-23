#pragma once

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// minimal public Source ABI the client needs: the interface factory and the
	// engine-owned CCommand passed to console callbacks.
	using create_interface_fn_t = void* (*)( const char*, int* );

	class CCommand {
	public:
		int ArgC( ) const noexcept {
			return m_nArgc;
		}

		const char* Arg( int index ) const noexcept {
			return index >= 0 && index < m_nArgc && m_ppArgv[ index ] ? m_ppArgv[ index ] : "";
		}

	private:
		// layout mirrors the engine-owned CCommand passed to callbacks. the
		// fields only the engine reads are marked, because Clang warns about
		// unused private fields.
		int                   m_nArgc;
		[[maybe_unused]] int  m_nArgv0Size;
		[[maybe_unused]] char m_pArgSBuffer[ 512 ];
		[[maybe_unused]] char m_pArgvBuffer[ 512 ];
		const char*           m_ppArgv[ 64 ];
	};

	static_assert( sizeof( CCommand ) == 1288, "Portal 2 CCommand ABI changed" );

}
