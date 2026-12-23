// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "allocator_hook.h"

#include "abi.h"
#include "arena.h"
#include "engine_signatures.h"
#include "module.h"
#include "patches.h"
#include "rtti.h"
#include "snapshot_memory.h"
#include "x86.h"

#include <atomic>
#include <cstdio>
#include <cstring>

namespace p2sr::savestates::allocator_hook {

	namespace {

		using alloc_fn_t         = void*(P2SR_THISCALL*)( void* self, std::size_t size );
		using alloc_debug_fn_t   = void*(P2SR_THISCALL*)( void* self, std::size_t size, const char* file, int line );
		using realloc_fn_t       = void*(P2SR_THISCALL*)( void* self, void* pointer, std::size_t size );
		using realloc_debug_fn_t = void*(P2SR_THISCALL*)( void* self, void* pointer, std::size_t size, const char* file,
		                                                  int line );
		using free_fn_t          = void( P2SR_THISCALL* )( void* self, void* pointer );
		using free_debug_fn_t    = void( P2SR_THISCALL* )( void* self, void* pointer, const char* file, int line );
		using expand_fn_t        = void*(P2SR_THISCALL*)( void* self, void* pointer, std::size_t size );
		using expand_debug_fn_t  = void*(P2SR_THISCALL*)( void* self, void* pointer, std::size_t size, const char* file,
                                                         int line );
		using get_size_fn_t      = std::size_t( P2SR_THISCALL* )( void* self, void* pointer );
		using region_alloc_fn_t  = void*(P2SR_THISCALL*)( void* self, int region, std::size_t size );
		using region_alloc_debug_fn_t = void*(P2SR_THISCALL*)( void* self, int region, std::size_t size,
		                                                       const char* file, int line );
		using key_values_alloc_fn_t   = void*(P2SR_THISCALL*)( void* self, int size );
		using key_values_free_fn_t    = void( P2SR_THISCALL* )( void* self, void* pointer );

		alloc_fn_t              g_alloc{ };
		alloc_debug_fn_t        g_alloc_debug{ };
		realloc_fn_t            g_realloc{ };
		realloc_debug_fn_t      g_realloc_debug{ };
		free_fn_t               g_free{ };
		free_debug_fn_t         g_free_debug{ };
		expand_fn_t             g_expand{ };
		expand_debug_fn_t       g_expand_debug{ };
		get_size_fn_t           g_get_size{ };
		region_alloc_fn_t       g_region_alloc{ };
		region_alloc_debug_fn_t g_region_alloc_debug{ };
		key_values_alloc_fn_t   g_key_values_alloc{ };
		key_values_free_fn_t    g_key_values_free{ };

		bool             g_installed{ };
		bool             g_key_values_installed{ };
		std::atomic_bool g_overflow{ };
		std::atomic_bool g_routing{ };  // set before the patch: the very first call goes to the arena

		// the CRTs' per-thread data stays on tier0's heap. every game module
		// links its own static CRT, whose per-thread block (_tiddata: errno,
		// strtok state, locale references) is allocated through tier0 but
		// referenced only from the thread's fiber-local slot, outside any
		// snapshot. in the arena a restore would revert or free it, and the
		// CRT read garbage when the thread exited or the module unloaded at
		// quit. VS2010's CRT allocates it with `push 214h; push 1; call
		// _calloc_crt`: one return address on the stack follows such a call,
		// right below the two arguments.
		constexpr std::size_t   thread_data_size{ 0x214 };
		constexpr std::uint32_t thread_data_push{ 0x214 };

		bool readable_code( std::uintptr_t address ) noexcept {
			os::pages_t pages{ };
			return os::query_pages( reinterpret_cast< const void* >( address ), pages ) && pages.m_image &&
			       pages.m_state == os::page_state_t::committed;
		}

		P2SR_NOINLINE bool crt_thread_data( std::size_t size ) noexcept {
			if( size != thread_data_size )
				return false;

			std::uintptr_t marker{ };
			const auto*    stack = &marker;

			for( int index = 0; index < 64; ++index ) {
				const std::uintptr_t value = stack[ index ];

				// the arguments first: the OS is asked about a return address
				// only there. the game's own 0x214-byte blocks (15 for each
				// portal placed on a moving panel) then cost nothing, where
				// asking about every value cost up to 45 ms: the OS measures
				// the whole run of pages around an address, the arena's or a
				// module's code (#845).
				if( value < 0x10000 || stack[ index + 1 ] != 1 || stack[ index + 2 ] != thread_data_size ||
				    !readable_code( value - 12 ) || !readable_code( value - 1 ) )
					continue;

				const auto*   code = reinterpret_cast< const std::uint8_t* >( value );
				std::uint32_t pushed{ };
				std::memcpy( &pushed, code - 11, sizeof( pushed ) );

				if( code[ -5 ] == 0xe8 && code[ -7 ] == 0x6a && code[ -6 ] == 0x01 && code[ -12 ] == 0x68 &&
				    pushed == thread_data_push )
					return true;
			}

			return false;
		}

		// a block for tier0's allocator from the arena; null leaves it to tier0.
		void* arena_allocate( std::size_t size ) noexcept {
			if( !g_routing.load( std::memory_order_relaxed ) || crt_thread_data( size ) )
				return nullptr;

			void* block = arena::allocate( size );
			if( !block )
				g_overflow.store(
				    true, std::memory_order_relaxed );  // full: tier0's heap takes it, and the savestates may miss it

			return block;
		}

		void* move_to_tier0( void* self, void* pointer, std::size_t size ) noexcept {
			void* moved = g_alloc( self, size );
			if( moved ) {
				const std::size_t old = arena::usable_size( pointer );
				std::memcpy( moved, pointer, old < size ? old : size );
				arena::free( pointer );
			}

			return moved;
		}

		void* reallocate( void* self, void* pointer, std::size_t size, const char* file, int line,
		                  bool debug ) noexcept {
			if( !pointer ) {
				void* block = arena_allocate( size );
				return block ? block : debug ? g_alloc_debug( self, size, file, line ) : g_alloc( self, size );
			}

			if( arena::contains( pointer ) ) {
				if( !size ) {
					arena::free( pointer );
					return nullptr;
				}

				void* moved = arena::reallocate( pointer, size );
				if( moved )
					return moved;

				g_overflow.store( true, std::memory_order_relaxed );
				return move_to_tier0( self, pointer, size );
			}

			// a tier0 block (one from before the hook, or a CRT block) grows into the arena.
			if( size ) {
				if( void* block = arena_allocate( size ) ) {
					const std::size_t old = g_get_size( self, pointer );
					std::memcpy( block, pointer, old < size ? old : size );
					g_free( self, pointer );

					return block;
				}
			}

			return debug ? g_realloc_debug( self, pointer, size, file, line ) : g_realloc( self, pointer, size );
		}

		struct hooks_t {
			static void* P2SR_THISCALL_HOOK Alloc( void* self P2SR_EDX, std::size_t size ) {
				void* block = arena_allocate( size );
				return block ? block : g_alloc( self, size );
			}

			static void* P2SR_THISCALL_HOOK AllocDebug( void* self P2SR_EDX, std::size_t size, const char* file,
			                                            int line ) {
				void* block = arena_allocate( size );
				return block ? block : g_alloc_debug( self, size, file, line );
			}

			static void* P2SR_THISCALL_HOOK RegionAlloc( void* self P2SR_EDX, int region, std::size_t size ) {
				void* block = arena_allocate( size );
				return block ? block : g_region_alloc( self, region, size );
			}

			static void* P2SR_THISCALL_HOOK RegionAllocDebug( void* self P2SR_EDX, int region, std::size_t size,
			                                                  const char* file, int line ) {
				void* block = arena_allocate( size );
				return block ? block : g_region_alloc_debug( self, region, size, file, line );
			}

			static void* P2SR_THISCALL_HOOK Realloc( void* self P2SR_EDX, void* pointer, std::size_t size ) {
				return reallocate( self, pointer, size, nullptr, 0, false );
			}

			static void* P2SR_THISCALL_HOOK ReallocDebug( void* self P2SR_EDX, void* pointer, std::size_t size,
			                                              const char* file, int line ) {
				return reallocate( self, pointer, size, file, line, true );
			}

			static void P2SR_THISCALL_HOOK Free( void* self P2SR_EDX, void* pointer ) {
				if( arena::contains( pointer ) )
					arena::free( pointer );
				else if( pointer )
					g_free( self, pointer );
			}

			static void P2SR_THISCALL_HOOK FreeDebug( void* self P2SR_EDX, void* pointer, const char* file, int line ) {
				if( arena::contains( pointer ) )
					arena::free( pointer );
				else if( pointer )
					g_free_debug( self, pointer, file, line );
			}

			// an arena block never grows in place for tier0's Expand.
			static void* P2SR_THISCALL_HOOK Expand( void* self P2SR_EDX, void* pointer, std::size_t size ) {
				return arena::contains( pointer ) ? nullptr : g_expand( self, pointer, size );
			}

			static void* P2SR_THISCALL_HOOK ExpandDebug( void* self P2SR_EDX, void* pointer, std::size_t size,
			                                             const char* file, int line ) {
				return arena::contains( pointer ) ? nullptr : g_expand_debug( self, pointer, size, file, line );
			}

			static std::size_t P2SR_THISCALL_HOOK GetSize( void* self P2SR_EDX, void* pointer ) {
				return pointer && arena::contains( pointer ) ? arena::usable_size( pointer )
				                                             : g_get_size( self, pointer );
			}

			static void* P2SR_THISCALL_HOOK KeyValuesAlloc( void* self P2SR_EDX, int size ) {
				void* block = arena_allocate( static_cast< std::size_t >( size ) );
				return block ? block : g_key_values_alloc( self, size );
			}

			static void P2SR_THISCALL_HOOK KeyValuesFree( void* self P2SR_EDX, void* pointer ) {
				if( pointer && arena::contains( pointer ) )
					arena::free( pointer );
				else
					g_key_values_free( self, pointer );
			}
		};

		struct slot_t {
			std::size_t m_slot;
			int         m_popped;  // the bytes of arguments its function pops
			void*       m_replacement;
			void**      m_original;
		};

	}

	bool install_early( std::uintptr_t tier0, std::size_t arena_reserve, char* error, std::size_t size ) {
		if( g_installed )
			return true;

		const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
		void** const vtable = rtti::find_msvc_vtable( Module{ Address{ tier0 } }, signatures.mem_alloc_type );
		if( !vtable ) {
			std::snprintf( error, size, "tier0's allocator wasn't found" );
			return false;
		}

		// the functions that take arena blocks are patched before the ones
		// that start handing them out. the debug and plain overloads differ
		// by the bytes of arguments they pop, which catches a changed layout
		// before anything is written.
		const slot_t slots[]{
		    { signatures.mem_alloc_get_size_slot, 4, reinterpret_cast< void* >( &hooks_t::GetSize ),
		      reinterpret_cast< void** >( &g_get_size ) },
		    { signatures.mem_alloc_free_slot, 4, reinterpret_cast< void* >( &hooks_t::Free ),
		      reinterpret_cast< void** >( &g_free ) },
		    { signatures.mem_alloc_free_debug_slot, 0xc, reinterpret_cast< void* >( &hooks_t::FreeDebug ),
		      reinterpret_cast< void** >( &g_free_debug ) },
		    { signatures.mem_alloc_realloc_slot, 8, reinterpret_cast< void* >( &hooks_t::Realloc ),
		      reinterpret_cast< void** >( &g_realloc ) },
		    { signatures.mem_alloc_realloc_debug_slot, 0x10, reinterpret_cast< void* >( &hooks_t::ReallocDebug ),
		      reinterpret_cast< void** >( &g_realloc_debug ) },
		    { signatures.mem_alloc_expand_slot, -2, reinterpret_cast< void* >( &hooks_t::Expand ),
		      reinterpret_cast< void** >( &g_expand ) },
		    { signatures.mem_alloc_expand_debug_slot, -2, reinterpret_cast< void* >( &hooks_t::ExpandDebug ),
		      reinterpret_cast< void** >( &g_expand_debug ) },
		    { signatures.mem_alloc_alloc_slot, 4, reinterpret_cast< void* >( &hooks_t::Alloc ),
		      reinterpret_cast< void** >( &g_alloc ) },
		    { signatures.mem_alloc_alloc_debug_slot, 0xc, reinterpret_cast< void* >( &hooks_t::AllocDebug ),
		      reinterpret_cast< void** >( &g_alloc_debug ) },
		    { signatures.mem_alloc_region_alloc_slot, 8, reinterpret_cast< void* >( &hooks_t::RegionAlloc ),
		      reinterpret_cast< void** >( &g_region_alloc ) },
		    { signatures.mem_alloc_region_alloc_debug_slot, 0x10,
		      reinterpret_cast< void* >( &hooks_t::RegionAllocDebug ),
		      reinterpret_cast< void** >( &g_region_alloc_debug ) },
		};

		for( const slot_t& slot : slots ) {
			// Expand has no fixed check: its debug overload just returns null.
			if( slot.m_popped >= 0 && x86::popped_bytes( vtable[ slot.m_slot ] ) != slot.m_popped ) {
				std::snprintf( error, size, "tier0's allocator slot %u isn't the expected function",
				               static_cast< unsigned >( slot.m_slot ) );

				return false;
			}
		}

		// the arena: the requested size, else smaller ones down to 256 MB.
		std::size_t reserve = arena_reserve;
		while( reserve >= ( 256u << 20 ) && !arena::initialize( reserve ) )
			reserve -= 128u << 20;

		if( reserve < ( 256u << 20 ) ) {
			std::snprintf( error, size, "the arena's address space couldn't be reserved" );
			return false;
		}

		for( const slot_t& slot : slots )
			*slot.m_original = vtable[ slot.m_slot ];

		g_routing.store( true );

		for( const slot_t& slot : slots ) {
			// a slot patched halfway leaves the rest on tier0, which still
			// takes and frees its own blocks: the arena just isn't complete.
			if( !patch_slot( &vtable[ slot.m_slot ], slot.m_replacement, nullptr ) ) {
				g_overflow.store( true );
				std::snprintf( error, size, "tier0's allocator slot %u couldn't be patched",
				               static_cast< unsigned >( slot.m_slot ) );

				return false;
			}
		}

		g_installed = true;
		return true;
	}

	bool check_table( std::uintptr_t tier0, std::size_t& checked, std::size_t& foreign ) {
		checked = foreign = 0;

		if( !tier0 )
			return false;

		const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
		const Module                     module{ Address{ tier0 } };

		void** const vtable = rtti::find_msvc_vtable( module, signatures.mem_alloc_type );
		if( !vtable )
			return false;

		for( const std::size_t slot :
		     { signatures.mem_alloc_get_size_slot, signatures.mem_alloc_free_slot, signatures.mem_alloc_free_debug_slot,
		       signatures.mem_alloc_realloc_slot, signatures.mem_alloc_realloc_debug_slot,
		       signatures.mem_alloc_expand_slot, signatures.mem_alloc_expand_debug_slot,
		       signatures.mem_alloc_alloc_slot, signatures.mem_alloc_alloc_debug_slot,
		       signatures.mem_alloc_region_alloc_slot, signatures.mem_alloc_region_alloc_debug_slot } ) {
			++checked;

			if( !module.contains( Address{ vtable[ slot ] } ) )
				++foreign;
		}

		return true;
	}

	bool install_key_values( std::uintptr_t vstdlib ) {
		if( g_key_values_installed || !g_installed || !vstdlib )
			return g_key_values_installed;

		const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
		using key_values_system_fn_t                = void*(P2SR_CDECL*)( );
		const auto system                           = reinterpret_cast< key_values_system_fn_t >(
            os::module_export( vstdlib, signatures.key_values_system_export ) );

		void* object = system ? system( ) : nullptr;
		if( !object )
			return false;

		// a static object of vstdlib: until vstdlib's initialisation ran, its
		// vtable pointer isn't set, so both slots must point into vstdlib.
		const Module module{ Address{ vstdlib } };
		void** const vtable = *static_cast< void*** >( object );
		if( !module.contains( Address{ vtable } ) ||
		    !module.contains( Address{ vtable[ signatures.key_values_alloc_slot ] } ) ||
		    !module.contains( Address{ vtable[ signatures.key_values_free_slot ] } ) )
			return false;

		// tried once: a slot patched already must never be patched again,
		// which would take the hook for the original.
		static bool tried{ };
		if( tried )
			return false;

		tried              = true;
		g_key_values_alloc = reinterpret_cast< key_values_alloc_fn_t >( vtable[ signatures.key_values_alloc_slot ] );
		g_key_values_free  = reinterpret_cast< key_values_free_fn_t >( vtable[ signatures.key_values_free_slot ] );
		g_key_values_installed = patch_slot( &vtable[ signatures.key_values_free_slot ],
		                                     reinterpret_cast< void* >( &hooks_t::KeyValuesFree ), nullptr ) &&
		                         patch_slot( &vtable[ signatures.key_values_alloc_slot ],
		                                     reinterpret_cast< void* >( &hooks_t::KeyValuesAlloc ), nullptr );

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
