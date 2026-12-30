// The Linux game's TLS call, with real per-thread blocks in this executable and libc.
#include "tests.h"

#include "thread_storage.h"

#include <dlfcn.h>
#include <link.h>

#include <cerrno>
#include <cstdint>
#include <thread>

namespace p2sr::tests {
	namespace {
		namespace storage = os::thread_storage;

		thread_local int g_values[ 2 ]{ };

		struct variable_t {
			std::uintptr_t   m_base{ };
			storage::index_t m_index{ };
		};

		// ask glibc which block and which offset hold a variable on this thread.
		bool locate( void* library, int* address, variable_t& variable ) {
			link_map* module{ };
			void*     block{ };

			if( !library || dlinfo( library, RTLD_DI_LINKMAP, &module ) || !module )
				return false;

			if( dlinfo( library, RTLD_DI_TLS_MODID, &variable.m_index.m_module ) ||
			    dlinfo( library, RTLD_DI_TLS_DATA, &block ) || !block )
				return false;

			variable.m_base           = module->l_addr;
			variable.m_index.m_offset = reinterpret_cast< std::uintptr_t >( address ) - reinterpret_cast< std::uintptr_t >( block );

			return true;
		}

		// an expression can hold a vector and an x87 value across the compiler's TLS call.
		bool preserved( const storage::index_t& index, int* expected ) {
			unsigned mask;
			int      one;

			asm volatile( "pcmpeqd %%xmm0, %%xmm0\n\tfld1" : : : "xmm0", "st" );
			void* const result = storage::lookup( &index );
			asm volatile( "pmovmskb %%xmm0, %0\n\tfistpl %1" : "=r"( mask ), "=m"( one ) : : "xmm0", "st" );

			return result == expected && mask == 0xffff && one == 1;
		}

		__attribute__( ( regparm( 1 ) ) ) void* missed( const storage::index_t* ) {
			return nullptr;
		}

		// the second variable has another offset in the first block. a hit needs no fallback.
		void check_thread( storage::index_t local, storage::index_t system, bool* passed ) {
			if( !preserved( local, &g_values[ 0 ] ) || !preserved( system, &errno ) )
				return;

			local.m_offset += sizeof( int );
			if( !preserved( local, &g_values[ 1 ] ) || !preserved( system, &errno ) )
				return;

			*passed = storage::resolve( &local, &missed ) == &g_values[ 1 ] &&
			          storage::resolve( &system, &missed ) == &errno;
		}

		bool check_blocks( const variable_t& local, const variable_t& system ) {
			const std::uintptr_t owners[]{ local.m_base, system.m_base };
			if( !storage::prepare( ) || !storage::enable( owners, 2 ) )
				return false;

			// two threads together and a new one after their blocks went away.
			bool        first{ }, second{ }, later{ };
			std::thread a{ check_thread, local.m_index, system.m_index, &first };
			std::thread b{ check_thread, local.m_index, system.m_index, &second };
			a.join( );
			b.join( );

			std::thread next{ check_thread, local.m_index, system.m_index, &later };
			next.join( );

			// an unknown id must go to the loader without indexing the table.
			storage::index_t outside{ };
			outside.m_module     = 4096;
			const bool forwarded = storage::resolve( &outside, &missed ) == nullptr;
			storage::disable( );

			return first && second && later && forwarded;
		}

		bool test_thread_blocks( ) {
			void* const program = dlopen( nullptr, RTLD_LAZY );
			void* const libc    = dlopen( "libc.so.6", RTLD_LAZY | RTLD_NOLOAD );

			variable_t local, system;
			const bool passed = locate( program, g_values, local ) && locate( libc, &errno, system ) &&
			                    check_blocks( local, system );

			if( libc )
				dlclose( libc );
			if( program )
				dlclose( program );

			return passed;
		}

		constexpr test_t tests[]{ { "Linux thread storage blocks", test_thread_blocks } };
	}

	const add_tests_t add{ tests };
}
