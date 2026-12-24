// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see THIRD_PARTY_NOTICES.md for the full notice.
#include "allocator_hook.h"

#include "arena.h"
#include "module.h"
#include "snapshot_memory.h"
#include "tier0/memory.h"
#include "typed_hook.h"
#include "vstdlib/key_values_system.h"
#include "x86.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace p2sr::savestates::allocator_hook {

	namespace {

		using sdk::IKeyValuesSystem;
		using sdk::IMemAlloc;

		// what replaces the functions of tier0's allocator and of KeyValues' pool, and the way to the game's own. all
		// of it stays in until the process ends (patches.h).
		struct hooks_t {
			static void* Alloc( IMemAlloc* allocator, std::size_t size );
			static void* AllocDebug( IMemAlloc* allocator, std::size_t size, const char* file, int line );
			static void* Realloc( IMemAlloc* allocator, void* memory, std::size_t size );
			static void* ReallocDebug( IMemAlloc* allocator, void* memory, std::size_t size, const char* file,
			                           int line );
			static void  Free( IMemAlloc* allocator, void* memory );
			static void  FreeDebug( IMemAlloc* allocator, void* memory, const char* file, int line );
			static void* Expand( IMemAlloc* allocator, void* memory, std::size_t size );
			static void* ExpandDebug( IMemAlloc* allocator, void* memory, std::size_t size, const char* file,
			                          int line );
			static void* RegionAlloc( IMemAlloc* allocator, int region, std::size_t size );
			static void* RegionAllocDebug( IMemAlloc* allocator, int region, std::size_t size, const char* file,
			                               int line );

			static std::size_t GetSize( IMemAlloc* allocator, void* memory );

			static void* AllocKeyValuesMemory( IKeyValuesSystem* system, int size );
			static void  FreeKeyValuesMemory( IKeyValuesSystem* system, void* memory );

			static inline Hook< void*( IMemAlloc*, std::size_t size ) >                             m_Alloc;
			static inline Hook< void*( IMemAlloc*, std::size_t size, const char* file, int line ) > m_AllocDebug;

			static inline Hook< void*( IMemAlloc*, void* memory, std::size_t size ) >                             m_Realloc;
			static inline Hook< void*( IMemAlloc*, void* memory, std::size_t size, const char* file, int line ) > m_ReallocDebug;

			static inline Hook< void( IMemAlloc*, void* memory ) >                             m_Free;
			static inline Hook< void( IMemAlloc*, void* memory, const char* file, int line ) > m_FreeDebug;

			static inline Hook< void*( IMemAlloc*, void* memory, std::size_t size ) >                             m_Expand;
			static inline Hook< void*( IMemAlloc*, void* memory, std::size_t size, const char* file, int line ) > m_ExpandDebug;

			static inline Hook< void*( IMemAlloc*, int region, std::size_t size ) >                             m_RegionAlloc;
			static inline Hook< void*( IMemAlloc*, int region, std::size_t size, const char* file, int line ) > m_RegionAllocDebug;

			static inline Hook< std::size_t( IMemAlloc*, void* memory ) > m_GetSize;

			static inline Hook< void*( IKeyValuesSystem*, int size ) >    m_AllocKeyValuesMemory;
			static inline Hook< void( IKeyValuesSystem*, void* memory ) > m_FreeKeyValuesMemory;
		};

		bool             g_installed{ };
		bool             g_key_values_installed{ };
		std::atomic_bool g_overflow{ };
		std::atomic_bool g_routing{ };  // set once every hook is in: from then on blocks come from the arena

		// the CRTs' per-thread data stays on tier0's heap: only the thread's own slot refers to it, outside any
		// savestate, so a restore would revert or free it under the CRT (docs/re/savestates.md).
		constexpr std::size_t   thread_data_size{ 0x214 };
		constexpr std::uint32_t thread_data_push{ 0x214 };

		bool readable_code( std::uintptr_t address ) noexcept {
			os::pages_t pages{ };
			return os::query_pages( reinterpret_cast< const void* >( address ), pages ) && pages.m_image &&
			       pages.m_state == os::page_state_t::committed;
		}

		// does the code before a return address read `push 214h; push 1; call`?
		bool calls_for_thread_data( std::uintptr_t return_address ) noexcept {
			if( !readable_code( return_address - 12 ) || !readable_code( return_address - 1 ) )
				return false;

			const auto*   code = reinterpret_cast< const std::uint8_t* >( return_address );
			std::uint32_t pushed{ };
			std::memcpy( &pushed, code - 11, sizeof( pushed ) );
			if( code[ -12 ] != x86::push_imm32 || pushed != thread_data_push )
				return false;

			return code[ -7 ] == x86::push_imm8 && code[ -6 ] == 1 && code[ -5 ] == x86::call_rel32;
		}

		// was the allocation asked for by a CRT, for a thread's data? then one return address on the stack lies right
		// below the call's arguments. never inlined, so that the search starts right below the callers' frames.
		__noinline bool crt_thread_data( std::size_t size ) noexcept {
			if( size != thread_data_size )
				return false;

			std::uintptr_t marker{ };
			const auto*    stack = &marker;
			for( int index = 0; index < 64; ++index ) {
				// the arguments first: asking the OS about every value on the
				// stack is slow, and the game has blocks of this size too.
				const bool arguments = stack[ index + 1 ] == 1 && stack[ index + 2 ] == thread_data_size;
				if( arguments && stack[ index ] >= 0x10000 && calls_for_thread_data( stack[ index ] ) )
					return true;
			}

			return false;
		}

		// a block for tier0's allocator from the arena; null leaves it to tier0.
		void* arena_allocate( std::size_t size ) noexcept {
			if( !g_routing.load( std::memory_order_relaxed ) || crt_thread_data( size ) )
				return nullptr;

			// when it is full tier0's heap takes the block, and savestates may miss it.
			void* block = arena::allocate( size );
			if( !block )
				g_overflow.store( true, std::memory_order_relaxed );

			return block;
		}

		void* move_to_tier0( IMemAlloc* allocator, void* memory, std::size_t size ) noexcept {
			void* moved = hooks_t::m_Alloc.original( allocator, size );
			if( moved ) {
				std::memcpy( moved, memory, std::min( arena::usable_size( memory ), size ) );
				arena::free( memory );
			}

			return moved;
		}

		void* reallocate_in_arena( IMemAlloc* allocator, void* memory, std::size_t size ) noexcept {
			if( !size ) {
				arena::free( memory );
				return nullptr;
			}

			if( void* const moved = arena::reallocate( memory, size ) )
				return moved;

			// the arena is full.
			g_overflow.store( true, std::memory_order_relaxed );
			return move_to_tier0( allocator, memory, size );
		}

		// what both Realloc overloads do before tier0's own: true with the block
		// in result when tier0 has nothing left to do.
		bool reallocate( IMemAlloc* allocator, void* memory, std::size_t size, void*& result ) noexcept {
			if( arena::contains( memory ) ) {
				result = reallocate_in_arena( allocator, memory, size );
				return true;
			}

			// tier0 frees its own block.
			if( memory && !size )
				return false;

			result = arena_allocate( size );
			if( !result )
				return false;

			// a tier0 block (one from before the hook, or a CRT's) moves into the arena.
			if( memory ) {
				std::memcpy( result, memory, std::min( hooks_t::m_GetSize.original( allocator, memory ), size ) );
				hooks_t::m_Free.original( allocator, memory );
			}

			return true;
		}

		void* hooks_t::Alloc( IMemAlloc* allocator, std::size_t size ) {
			void* const block = arena_allocate( size );
			return block ? block : m_Alloc.original( allocator, size );
		}

		void* hooks_t::AllocDebug( IMemAlloc* allocator, std::size_t size, const char* file, int line ) {
			void* const block = arena_allocate( size );
			return block ? block : m_AllocDebug.original( allocator, size, file, line );
		}

		void* hooks_t::RegionAlloc( IMemAlloc* allocator, int region, std::size_t size ) {
			void* const block = arena_allocate( size );
			return block ? block : m_RegionAlloc.original( allocator, region, size );
		}

		void* hooks_t::RegionAllocDebug( IMemAlloc* allocator, int region, std::size_t size, const char* file,
		                                 int line ) {
			void* const block = arena_allocate( size );
			return block ? block : m_RegionAllocDebug.original( allocator, region, size, file, line );
		}

		void* hooks_t::Realloc( IMemAlloc* allocator, void* memory, std::size_t size ) {
			void* block{ };
			if( reallocate( allocator, memory, size, block ) )
				return block;

			return memory ? m_Realloc.original( allocator, memory, size ) : m_Alloc.original( allocator, size );
		}

		void* hooks_t::ReallocDebug( IMemAlloc* allocator, void* memory, std::size_t size, const char* file,
		                             int line ) {
			void* block{ };
			if( reallocate( allocator, memory, size, block ) )
				return block;

			return memory ? m_ReallocDebug.original( allocator, memory, size, file, line )
			              : m_AllocDebug.original( allocator, size, file, line );
		}

		void hooks_t::Free( IMemAlloc* allocator, void* memory ) {
			if( arena::contains( memory ) )
				arena::free( memory );
			else if( memory )
				m_Free.original( allocator, memory );
		}

		void hooks_t::FreeDebug( IMemAlloc* allocator, void* memory, const char* file, int line ) {
			if( arena::contains( memory ) )
				arena::free( memory );
			else if( memory )
				m_FreeDebug.original( allocator, memory, file, line );
		}

		// an arena block never grows in place for tier0's Expand.
		void* hooks_t::Expand( IMemAlloc* allocator, void* memory, std::size_t size ) {
			return arena::contains( memory ) ? nullptr : m_Expand.original( allocator, memory, size );
		}

		void* hooks_t::ExpandDebug( IMemAlloc* allocator, void* memory, std::size_t size, const char* file, int line ) {
			return arena::contains( memory ) ? nullptr : m_ExpandDebug.original( allocator, memory, size, file, line );
		}

		std::size_t hooks_t::GetSize( IMemAlloc* allocator, void* memory ) {
			return memory && arena::contains( memory ) ? arena::usable_size( memory )
			                                           : m_GetSize.original( allocator, memory );
		}

		void* hooks_t::AllocKeyValuesMemory( IKeyValuesSystem* system, int size ) {
			void* const block = arena_allocate( static_cast< std::size_t >( size ) );
			return block ? block : m_AllocKeyValuesMemory.original( system, size );
		}

		void hooks_t::FreeKeyValuesMemory( IKeyValuesSystem* system, void* memory ) {
			if( memory && arena::contains( memory ) )
				arena::free( memory );
			else
				m_FreeKeyValuesMemory.original( system, memory );
		}

		// a function of tier0's allocator that is hooked.
		struct method_t {
			const char* m_name;
			void**      m_entry;
			int         m_popped;  // the bytes of arguments it pops; -1: not checked
		};

		// Expand has no fixed check: its debug overload just returns null.
		std::array< method_t, 11 > hooked_methods( const IMemAlloc* allocator ) {
			return { {
			    { "GetSize", ( &allocator->GetSize ).m_slot, 4 },
			    { "Free", ( &allocator->Free ).m_slot, 4 },
			    { "Free (debug)", ( &allocator->FreeDebug ).m_slot, 0xc },
			    { "Alloc", ( &allocator->Alloc ).m_slot, 4 },
			    { "Alloc (debug)", ( &allocator->AllocDebug ).m_slot, 0xc },
			    { "Realloc", ( &allocator->Realloc ).m_slot, 8 },
			    { "Realloc (debug)", ( &allocator->ReallocDebug ).m_slot, 0x10 },
			    { "Expand", ( &allocator->Expand ).m_slot, -1 },
			    { "Expand (debug)", ( &allocator->ExpandDebug ).m_slot, -1 },
			    { "RegionAlloc", ( &allocator->RegionAlloc ).m_slot, 8 },
			    { "RegionAlloc (debug)", ( &allocator->RegionAllocDebug ).m_slot, 0x10 },
			} };
		}

		// a callback that calls another hook's original goes in after that hook.
		bool hook_methods( const IMemAlloc* allocator, const Module& tier0 ) {
			using hooks = hooks_t;

			return hooks::m_GetSize.install_on_top< &hooks::GetSize >( &allocator->GetSize, tier0 ) &&
			       hooks::m_Free.install_on_top< &hooks::Free >( &allocator->Free, tier0 ) &&
			       hooks::m_FreeDebug.install_on_top< &hooks::FreeDebug >( &allocator->FreeDebug, tier0 ) &&
			       hooks::m_Alloc.install_on_top< &hooks::Alloc >( &allocator->Alloc, tier0 ) &&
			       hooks::m_AllocDebug.install_on_top< &hooks::AllocDebug >( &allocator->AllocDebug, tier0 ) &&
			       hooks::m_Realloc.install_on_top< &hooks::Realloc >( &allocator->Realloc, tier0 ) &&
			       hooks::m_ReallocDebug.install_on_top< &hooks::ReallocDebug >( &allocator->ReallocDebug, tier0 ) &&
			       hooks::m_Expand.install_on_top< &hooks::Expand >( &allocator->Expand, tier0 ) &&
			       hooks::m_ExpandDebug.install_on_top< &hooks::ExpandDebug >( &allocator->ExpandDebug, tier0 ) &&
			       hooks::m_RegionAlloc.install_on_top< &hooks::RegionAlloc >( &allocator->RegionAlloc, tier0 ) &&
			       hooks::m_RegionAllocDebug.install_on_top< &hooks::RegionAllocDebug >( &allocator->RegionAllocDebug,
			                                                                             tier0 );
		}

	}

	bool install_early( std::uintptr_t tier0, std::size_t arena_reserve, char* error, std::size_t size ) {
		if( g_installed )
			return true;

		const Module           module{ Address{ tier0 } };
		const IMemAlloc* const allocator = sdk::CStdMemAlloc.find( module );
		const auto             methods   = hooked_methods( allocator );
		if( !methods.front( ).m_entry ) {
			std::snprintf( error, size, "tier0's allocator wasn't found" );
			return false;
		}

		// the debug and plain overloads pop different numbers of bytes, which catches a changed layout before anything
		// is written.
		for( const method_t& method : methods ) {
			if( method.m_popped >= 0 && x86::popped_bytes( *method.m_entry ) != method.m_popped ) {
				std::snprintf( error, size, "%s of tier0's allocator isn't the expected function", method.m_name );
				return false;
			}
		}

		if( !arena::initialize( arena_reserve ) ) {
			std::snprintf( error, size, "the arena's address space couldn't be reserved" );
			return false;
		}

		// until all of them are in, each only calls on to tier0's own.
		if( !hook_methods( allocator, module ) ) {
			std::snprintf( error, size, "tier0's allocator couldn't be hooked" );
			return false;
		}

		g_routing.store( true );
		g_installed = true;

		return true;
	}

	bool check_table( std::uintptr_t tier0, std::size_t& checked, std::size_t& foreign ) {
		checked = foreign = 0;
		if( !tier0 )
			return false;

		const Module module{ Address{ tier0 } };
		const auto   methods = hooked_methods( sdk::CStdMemAlloc.find( module ) );
		if( !methods.front( ).m_entry )
			return false;

		checked = methods.size( );
		for( const method_t& method : methods ) {
			if( !module.contains( Address{ *method.m_entry } ) )
				++foreign;
		}

		return true;
	}

	bool install_key_values( std::uintptr_t vstdlib ) {
		if( g_key_values_installed || !g_installed || !vstdlib )
			return g_key_values_installed;

		const Module            module{ Address{ vstdlib } };
		const auto              get_system = sdk::KeyValuesSystem.in( module );
		IKeyValuesSystem* const system     = get_system ? get_system( ) : nullptr;
		if( !system )
			return false;

		// a static object of vstdlib: until vstdlib's initialisation ran, it has no method table yet.
		const auto alloc = &system->AllocKeyValuesMemory;
		const auto free  = &system->FreeKeyValuesMemory;
		if( !alloc || !module.contains( alloc.function( ) ) || !module.contains( free.function( ) ) )
			return false;

		// tried once: an entry hooked already must never be hooked again, which would take the hook for the original.
		static bool tried{ };
		if( tried )
			return false;

		tried = true;
		g_key_values_installed =
		    hooks_t::m_FreeKeyValuesMemory.install< &hooks_t::FreeKeyValuesMemory >( free, module ) &&
		    hooks_t::m_AllocKeyValuesMemory.install< &hooks_t::AllocKeyValuesMemory >( alloc, module );

		return g_key_values_installed;
	}

	bool installed( ) noexcept {
		return g_installed;
	}

	bool key_values_installed( ) noexcept {
		return g_key_values_installed;
	}

	bool overflowed( ) noexcept {
		return g_overflow.load( std::memory_order_relaxed );
	}

}
