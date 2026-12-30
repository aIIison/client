#include "thread_storage.h"

#include "elf_imports.h"

#include <dlfcn.h>
#include <link.h>

namespace p2sr::os::thread_storage {
	namespace {
		// the core is preloaded. Its own table lives at a fixed offset in each thread, so reading it needs no
		// lookup of its own. A new thread starts with every slot empty.
		constexpr std::size_t capacity{ 128 };

		__attribute__( ( tls_model( "initial-exec" ) ) ) thread_local std::uintptr_t g_blocks[ capacity ]{ };

		lookup_t g_original{ };
		bool     g_used{ };
		bool     g_enabled{ };
		bool     g_permanent[ capacity ]{ };

		struct owners_t {
			const std::uintptr_t* m_bases;
			std::size_t           m_count;
			std::size_t           m_found{ };
		};

		int identify( dl_phdr_info* module, std::size_t, void* context ) {
			auto& owners = *static_cast< owners_t* >( context );

			for( std::size_t index = 0; index < owners.m_count; ++index ) {
				if( module->dlpi_addr != owners.m_bases[ index ] )
					continue;

				const std::size_t id = module->dlpi_tls_modid;
				if( id && id < capacity ) {
					g_permanent[ id ] = true;
					++owners.m_found;
				}
			}

			return 0;
		}
	}

	// the table is published once on the first frame. block addresses themselves belong to one thread.
	__attribute__( ( target( "general-regs-only" ) ) ) void* resolve( const index_t* index, lookup_t fallback ) {
		if( !__atomic_load_n( &g_enabled, __ATOMIC_ACQUIRE ) ) {
			__atomic_store_n( &g_used, true, __ATOMIC_RELAXED );
			return fallback( index );
		}

		const std::size_t id = index->m_module;
		if( id >= capacity || !g_permanent[ id ] )
			return fallback( index );

		std::uintptr_t& block = g_blocks[ id ];
		if( !block )
			block = reinterpret_cast< std::uintptr_t >( fallback( index ) ) - index->m_offset;

		return reinterpret_cast< void* >( block + index->m_offset );
	}

	// a lookup can sit in an expression with live x87 and vector registers. use only integer registers and
	// preserve even ecx and edx. glibc's own wrapper preserves the same registers on a miss.
#if defined( __clang__ )
#pragma clang diagnostic push
// Clang checks the file's target instead of resolve's general-regs-only attribute.
#pragma clang diagnostic ignored "-Wexcessive-regsave"
#endif
	__attribute__( ( target( "general-regs-only" ), regparm( 1 ), no_caller_saved_registers ) ) void* lookup( const index_t* index ) {
		return resolve( index, g_original );
	}
#if defined( __clang__ )
#pragma clang diagnostic pop
#endif

	bool prepare( ) noexcept {
		g_original = reinterpret_cast< lookup_t >( dlsym( RTLD_DEFAULT, "___tls_get_addr" ) );

		return g_original != nullptr;
	}

	bool redirect( std::uintptr_t library ) noexcept {
		import_t entry{ };
		entry.m_name        = "___tls_get_addr";
		entry.m_replacement = reinterpret_cast< void* >( &lookup );

		return redirect_imports( library, &entry, 1 );
	}

	bool used( ) noexcept {
		return __atomic_load_n( &g_used, __ATOMIC_RELAXED );
	}

	bool enable( const std::uintptr_t* owners, std::size_t count ) noexcept {
		owners_t list{ };
		list.m_bases = owners;
		list.m_count = count;

		dl_iterate_phdr( &identify, &list );

		if( !count || list.m_found != count )
			return false;

		__atomic_store_n( &g_enabled, true, __ATOMIC_RELEASE );

		return true;
	}

	void disable( ) noexcept {
		__atomic_store_n( &g_enabled, false, __ATOMIC_RELEASE );
	}
}
