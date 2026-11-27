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
			return m_argc;
		}
		const char* Arg( int index ) const noexcept {
			return index >= 0 && index < m_argc && m_argv[ index ] ? m_argv[ index ] : "";
		}

	private:
		// layout mirrors the engine-owned CCommand passed to callbacks.
		int         m_argc;
		int         m_argv0_size;
		char        m_args_buffer[ 512 ];
		char        m_argv_buffer[ 512 ];
		const char* m_argv[ 64 ];
	};

	static_assert( sizeof( CCommand ) == 1288, "Portal 2 CCommand ABI changed" );

}
