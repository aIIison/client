// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "guards.h"

#include "abi.h"
#include "engine_signatures.h"
#include "module.h"
#include "os.h"
#include "patches.h"
#include "pin_set.h"
#include "snapshot_memory.h"

#include <algorithm>
#include <atomic>
#include <mutex>

namespace p2sr::savestates::guards::graphics {

	// every texture, buffer, surface, shader, declaration and query the
	// engine draws with is a COM object of the D3D9 runtime (DXVK's
	// dxvk_d3d9.dll), outside the arena, while the shader API's tables of
	// them are in it. within one map a restore finds them all alive; after a
	// level change the engine has released most of them and the restored
	// pointers would dangle. so every object the shader API creates is
	// tracked (Direct3DCreate9, CreateDevice, the device's Create* methods,
	// and each object class's Release to see them die); a savestate holds one
	// reference to every live object and records the engine's own count; a
	// restore sets each count back to the restored engine's plus one per
	// savestate holding it, and an object nothing holds any more dies. a
	// device reset needs every default-pool resource released: the
	// references go, and those savestates can't be restored any more.
	namespace {

		// the COM slots of IUnknown, IDirect3D9 and IDirect3DDevice9 in d3d9.h
		// order (a public ABI DXVK implements too); every method is __stdcall
		// with the object first.
		constexpr std::size_t add_ref_slot{ 1 };
		constexpr std::size_t release_slot{ 2 };
		constexpr std::size_t create_device_slot{ 16 };

		enum device_slot_t : std::size_t {
			reset_slot                          = 16,
			create_texture_slot                 = 23,
			create_volume_texture_slot          = 24,
			create_cube_texture_slot            = 25,
			create_vertex_buffer_slot           = 26,
			create_index_buffer_slot            = 27,
			create_render_target_slot           = 28,
			create_depth_stencil_surface_slot   = 29,
			create_offscreen_plain_surface_slot = 36,
			create_state_block_slot             = 59,
			end_state_block_slot                = 61,
			create_vertex_declaration_slot      = 86,
			create_vertex_shader_slot           = 91,
			create_pixel_shader_slot            = 106,
			create_query_slot                   = 118,
		};

		using u32_t    = unsigned long;
		using ref_fn_t = u32_t( P2SR_STDCALL* )( void* object );

		u32_t add_ref( void* object ) {
			return ( *static_cast< ref_fn_t** >( object ) )[ add_ref_slot ]( object );
		}

		// through the hooked Release, so the registry sees a death.
		u32_t release( void* object ) {
			return ( *static_cast< ref_fn_t** >( object ) )[ release_slot ]( object );
		}

		bool           g_active{ };  // the engine's device is hooked
		void*          g_device{ };
		std::uintptr_t g_api_low{ };  // the shader API's image
		std::uintptr_t g_api_high{ };
		std::mutex     g_mutex;  // the registry and the class table's writers

		// the engine's live objects: open addressing with linear probing,
		// under g_mutex. mask: the savestates holding a reference.
		struct object_t {
			void*       m_object;
			slot_mask_t m_mask;
		};

		constexpr std::size_t capacity{ std::size_t{ 1 } << 17 };
		constexpr std::size_t max_live{ capacity / 4 * 3 };
		constexpr std::size_t table_bytes{ capacity * sizeof( object_t ) };

		object_t*   g_table{ };
		object_t*   g_work{ };  // a copy to change reference counts from without the lock
		std::size_t g_live{ };
		bool        g_overflow{ };

		std::size_t home( const void* object ) noexcept {
			return static_cast< std::size_t >( ( ( reinterpret_cast< std::uintptr_t >( object ) >> 3 ) * 2654435761u ) &
			                                   ( capacity - 1 ) );
		}

		void insert( void* object ) {
			std::size_t index = home( object );
			while( g_table[ index ].m_object && g_table[ index ].m_object != object )
				index = ( index + 1 ) & ( capacity - 1 );

			if( !g_table[ index ].m_object ) {
				if( g_live >= max_live ) {
					g_overflow = true;
					return;
				}

				++g_live;
			}

			// an address used again is a new object.
			g_table[ index ] = object_t{ object, 0 };
		}

		void erase( void* object ) {
			std::size_t index = home( object );
			for( ;; index = ( index + 1 ) & ( capacity - 1 ) ) {
				if( !g_table[ index ].m_object )
					return;

				if( g_table[ index ].m_object == object )
					break;
			}

			// backward-shift deletion: move up the entries after it whose home
			// isn't in ( index, next ].
			for( std::size_t next = index;; ) {
				next = ( next + 1 ) & ( capacity - 1 );
				if( !g_table[ next ].m_object )
					break;

				const std::size_t wanted = home( g_table[ next ].m_object );

				const bool move = index <= next ? ( wanted <= index || wanted > next )
				                                : ( wanted <= index && wanted > next );
				if( move ) {
					g_table[ index ] = g_table[ next ];
					index            = next;
				}
			}

			g_table[ index ].m_object = nullptr;
			--g_live;
		}

		object_t* find( const void* object ) {
			for( std::size_t index = home( object );; index = ( index + 1 ) & ( capacity - 1 ) ) {
				if( !g_table[ index ].m_object )
					return nullptr;

				if( g_table[ index ].m_object == object )
					return &g_table[ index ];
			}
		}

		// copy the live entries (those with a bit of filter, or all for 0) to
		// g_work, clearing unpin's bits in the table, so references can be
		// changed without the lock.
		std::size_t copy_entries( slot_mask_t filter, slot_mask_t unpin ) {
			std::size_t                   count = 0;
			std::lock_guard< std::mutex > guard{ g_mutex };

			for( std::size_t index = 0; index < capacity; ++index ) {
				if( !g_table[ index ].m_object || ( filter && !( g_table[ index ].m_mask & filter ) ) )
					continue;

				g_work[ count++ ] = g_table[ index ];
				g_table[ index ].m_mask &= ~unpin;
			}

			return count;
		}

		// per savestate: the engine's reference count of each object it holds,
		// sorted by address.
		struct saved_t {
			void* m_object;
			long  m_references;
		};

		struct slot_t {
			saved_t*    m_objects;
			std::size_t m_count;
			std::size_t m_capacity;
			bool        m_intact;
		};

		slot_t      g_slots[ max_slots ]{ };
		slot_mask_t g_pinned{ };  // the slots holding references

		long saved_references( std::size_t slot, const void* object ) {
			const slot_t&  saved = g_slots[ slot ];
			const saved_t* begin = saved.m_objects;
			const saved_t* end   = begin + saved.m_count;
			const saved_t* found = std::lower_bound(
			    begin, end, object, []( const saved_t& entry, const void* key ) { return entry.m_object < key; } );

			return found != end && found->m_object == object ? found->m_references : 0;
		}

		// each object class's Release: the moment an object dies it leaves
		// the registry. entries are published before their slot is patched.
		struct class_t {
			void**   m_vtable;
			ref_fn_t m_release;
		};

		constexpr std::size_t      max_classes{ 32 };
		class_t                    g_classes[ max_classes ]{ };
		std::atomic< std::size_t > g_class_count{ };

		u32_t P2SR_STDCALL released( void* object ) {
			void** const vtable   = *static_cast< void*** >( object );
			ref_fn_t     original = nullptr;

			const std::size_t count = g_class_count.load( std::memory_order_acquire );
			for( std::size_t index = 0; index < count && !original; ++index )
				if( g_classes[ index ].m_vtable == vtable )
					original = g_classes[ index ].m_release;

			// only registered classes are patched.
			if( !original )
				return 1;

			const u32_t references = original( object );
			if( !references ) {
				std::lock_guard< std::mutex > guard{ g_mutex };
				erase( object );
			}

			return references;
		}

		// under g_mutex: hook the Release of object's class the first time
		// one is seen. false when it can't be: such an object must not be
		// tracked, its death would go unseen.
		bool hook_class( void* object ) {
			void** const      vtable = *static_cast< void*** >( object );
			const std::size_t count  = g_class_count.load( );
			for( std::size_t index = 0; index < count; ++index )
				if( g_classes[ index ].m_vtable == vtable )
					return true;

			if( count == max_classes || vtable[ release_slot ] == reinterpret_cast< void* >( &released ) )
				return false;

			g_classes[ count ] = class_t{ vtable, reinterpret_cast< ref_fn_t >( vtable[ release_slot ] ) };
			g_class_count.store( count + 1, std::memory_order_release );
			void* original = nullptr;

			return patch_slot( &vtable[ release_slot ], reinterpret_cast< void* >( &released ), &original );
		}

		bool shader_api( const void* address ) noexcept {
			return reinterpret_cast< std::uintptr_t >( address ) - g_api_low < g_api_high - g_api_low;
		}

		void track( void* device, const void* caller, void** out ) {
			if( !out || !*out || device != g_device || !shader_api( caller ) )
				return;

			std::lock_guard< std::mutex > guard{ g_mutex };

			if( hook_class( *out ) )
				insert( *out );
			else
				g_overflow = true;  // an untracked object: savestates can't be relied on
		}

		// a savestate is gone: its references go, and an object nothing else
		// holds dies.
		void drop_slot( std::size_t slot ) {
			if( !( g_pinned & slot_bit( slot ) ) )
				return;

			const std::size_t count = copy_entries( slot_bit( slot ), slot_bit( slot ) );
			for( std::size_t index = 0; index < count; ++index )
				release( g_work[ index ].m_object );

			g_pinned &= ~slot_bit( slot );
			g_slots[ slot ].m_count = 0;
		}

		// before a device reset or a new device: every reference goes, and
		// those savestates can't be restored any more.
		void drop_all( ) {
			for( std::size_t slot = 0; slot < max_slots; ++slot ) {
				if( g_pinned & slot_bit( slot ) ) {
					drop_slot( slot );
					g_slots[ slot ].m_intact = false;
				}
			}
		}

		struct device_hooks_t {
			using reset_fn_t   = long( P2SR_STDCALL* )( void*, void* );
			using texture_fn_t = long( P2SR_STDCALL* )( void*, unsigned, unsigned, unsigned, u32_t, u32_t, u32_t,
			                                            void**, void** );
			using volume_fn_t  = long( P2SR_STDCALL* )( void*, unsigned, unsigned, unsigned, unsigned, u32_t, u32_t,
                                                       u32_t, void**, void** );
			using cube_fn_t   = long( P2SR_STDCALL* )( void*, unsigned, unsigned, u32_t, u32_t, u32_t, void**, void** );
			using buffer_fn_t = long( P2SR_STDCALL* )( void*, unsigned, u32_t, u32_t, u32_t, void**, void** );
			using surface_fn_t = long( P2SR_STDCALL* )( void*, unsigned, unsigned, u32_t, u32_t, u32_t, int, void**,
			                                            void** );
			using plain_fn_t   = long( P2SR_STDCALL* )( void*, unsigned, unsigned, u32_t, u32_t, void**, void** );
			using typed_fn_t   = long( P2SR_STDCALL* )( void*, u32_t, void** );
			using out_fn_t     = long( P2SR_STDCALL* )( void*, void** );
			using code_fn_t    = long( P2SR_STDCALL* )( void*, const void*, void** );

			static inline reset_fn_t   m_reset{ };
			static inline texture_fn_t m_texture{ };
			static inline volume_fn_t  m_volume{ };
			static inline cube_fn_t    m_cube{ };
			static inline buffer_fn_t  m_vertex_buffer{ };
			static inline buffer_fn_t  m_index_buffer{ };
			static inline surface_fn_t m_render_target{ };
			static inline surface_fn_t m_depth_stencil{ };
			static inline plain_fn_t   m_plain_surface{ };
			static inline typed_fn_t   m_state_block{ };
			static inline out_fn_t     m_end_state_block{ };
			static inline code_fn_t    m_declaration{ };
			static inline code_fn_t    m_vertex_shader{ };
			static inline code_fn_t    m_pixel_shader{ };
			static inline typed_fn_t   m_query{ };

			static long P2SR_STDCALL Reset( void* device, void* parameters ) {
				if( device == g_device )
					drop_all( );

				return m_reset( device, parameters );
			}

			static long P2SR_STDCALL CreateTexture( void* device, unsigned width, unsigned height, unsigned levels,
			                                        u32_t usage, u32_t format, u32_t pool, void** out, void** shared ) {
				const long result = m_texture( device, width, height, levels, usage, format, pool, out, shared );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateVolumeTexture( void* device, unsigned width, unsigned height, unsigned depth,
			                                              unsigned levels, u32_t usage, u32_t format, u32_t pool,
			                                              void** out, void** shared ) {
				const long result = m_volume( device, width, height, depth, levels, usage, format, pool, out, shared );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateCubeTexture( void* device, unsigned edge, unsigned levels, u32_t usage,
			                                            u32_t format, u32_t pool, void** out, void** shared ) {
				const long result = m_cube( device, edge, levels, usage, format, pool, out, shared );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateVertexBuffer( void* device, unsigned length, u32_t usage, u32_t fvf,
			                                             u32_t pool, void** out, void** shared ) {
				const long result = m_vertex_buffer( device, length, usage, fvf, pool, out, shared );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateIndexBuffer( void* device, unsigned length, u32_t usage, u32_t format,
			                                            u32_t pool, void** out, void** shared ) {
				const long result = m_index_buffer( device, length, usage, format, pool, out, shared );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateRenderTarget( void* device, unsigned width, unsigned height, u32_t format,
			                                             u32_t samples, u32_t quality, int lockable, void** out,
			                                             void** shared ) {
				const long result = m_render_target( device, width, height, format, samples, quality, lockable, out,
				                                     shared );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateDepthStencilSurface( void* device, unsigned width, unsigned height,
			                                                    u32_t format, u32_t samples, u32_t quality, int discard,
			                                                    void** out, void** shared ) {
				const long result = m_depth_stencil( device, width, height, format, samples, quality, discard, out,
				                                     shared );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateOffscreenPlainSurface(
			    void* device, unsigned width, unsigned height, u32_t format, u32_t pool, void** out, void** shared ) {
				const long result = m_plain_surface( device, width, height, format, pool, out, shared );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateStateBlock( void* device, u32_t type, void** out ) {
				const long result = m_state_block( device, type, out );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL EndStateBlock( void* device, void** out ) {
				const long result = m_end_state_block( device, out );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateVertexDeclaration( void* device, const void* elements, void** out ) {
				const long result = m_declaration( device, elements, out );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreateVertexShader( void* device, const void* code, void** out ) {
				const long result = m_vertex_shader( device, code, out );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			static long P2SR_STDCALL CreatePixelShader( void* device, const void* code, void** out ) {
				const long result = m_pixel_shader( device, code, out );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}

			// out is null for a support check.
			static long P2SR_STDCALL CreateQuery( void* device, u32_t type, void** out ) {
				const long result = m_query( device, type, out );
				if( result >= 0 )
					track( device, P2SR_RETURN_ADDRESS( ), out );

				return result;
			}
		};

		struct device_hook_t {
			std::size_t m_slot;
			void*       m_hook;
			void**      m_original;
		};

		const device_hook_t device_hooks[]{
		    { reset_slot, reinterpret_cast< void* >( &device_hooks_t::Reset ),
		      reinterpret_cast< void** >( &device_hooks_t::m_reset ) },
		    { create_texture_slot, reinterpret_cast< void* >( &device_hooks_t::CreateTexture ),
		      reinterpret_cast< void** >( &device_hooks_t::m_texture ) },
		    { create_volume_texture_slot, reinterpret_cast< void* >( &device_hooks_t::CreateVolumeTexture ),
		      reinterpret_cast< void** >( &device_hooks_t::m_volume ) },
		    { create_cube_texture_slot, reinterpret_cast< void* >( &device_hooks_t::CreateCubeTexture ),
		      reinterpret_cast< void** >( &device_hooks_t::m_cube ) },
		    { create_vertex_buffer_slot, reinterpret_cast< void* >( &device_hooks_t::CreateVertexBuffer ),
		      reinterpret_cast< void** >( &device_hooks_t::m_vertex_buffer ) },
		    { create_index_buffer_slot, reinterpret_cast< void* >( &device_hooks_t::CreateIndexBuffer ),
		      reinterpret_cast< void** >( &device_hooks_t::m_index_buffer ) },
		    { create_render_target_slot, reinterpret_cast< void* >( &device_hooks_t::CreateRenderTarget ),
		      reinterpret_cast< void** >( &device_hooks_t::m_render_target ) },
		    { create_depth_stencil_surface_slot,
		      reinterpret_cast< void* >( &device_hooks_t::CreateDepthStencilSurface ),
		      reinterpret_cast< void** >( &device_hooks_t::m_depth_stencil ) },
		    { create_offscreen_plain_surface_slot,
		      reinterpret_cast< void* >( &device_hooks_t::CreateOffscreenPlainSurface ),
		      reinterpret_cast< void** >( &device_hooks_t::m_plain_surface ) },
		    { create_state_block_slot, reinterpret_cast< void* >( &device_hooks_t::CreateStateBlock ),
		      reinterpret_cast< void** >( &device_hooks_t::m_state_block ) },
		    { end_state_block_slot, reinterpret_cast< void* >( &device_hooks_t::EndStateBlock ),
		      reinterpret_cast< void** >( &device_hooks_t::m_end_state_block ) },
		    { create_vertex_declaration_slot, reinterpret_cast< void* >( &device_hooks_t::CreateVertexDeclaration ),
		      reinterpret_cast< void** >( &device_hooks_t::m_declaration ) },
		    { create_vertex_shader_slot, reinterpret_cast< void* >( &device_hooks_t::CreateVertexShader ),
		      reinterpret_cast< void** >( &device_hooks_t::m_vertex_shader ) },
		    { create_pixel_shader_slot, reinterpret_cast< void* >( &device_hooks_t::CreatePixelShader ),
		      reinterpret_cast< void** >( &device_hooks_t::m_pixel_shader ) },
		    { create_query_slot, reinterpret_cast< void* >( &device_hooks_t::CreateQuery ),
		      reinterpret_cast< void** >( &device_hooks_t::m_query ) },
		};

		void** g_device_vtable{ };
		bool   g_device_failed{ };

		// under g_mutex.
		void engine_device( void* device ) {
			void** const vtable = *static_cast< void*** >( device );
			if( g_device_vtable && g_device_vtable != vtable ) {
				// a device of another class: nothing is tracked any more.
				g_active = false;
				g_device = nullptr;

				return;
			}

			g_device = device;

			if( !g_device_vtable ) {
				// patched once, even partly: patching again would take our
				// hooks for the originals. the slots patched before a failure
				// only track; nothing is held.
				g_device_vtable = vtable;

				for( const device_hook_t& hook : device_hooks ) {
					if( !patch_slot( &vtable[ hook.m_slot ], hook.m_hook, hook.m_original ) ) {
						g_device_failed = true;
						break;
					}
				}
			}

			g_active = !g_device_failed;
		}

		// whether the engine's shader API is among the callers. not just the
		// direct one: the Steam overlay wraps Direct3DCreate9 and CreateDevice,
		// so those calls reach the hooks from GameOverlayRenderer.dll on the
		// shader API's behalf.
		bool shader_api_on_stack( ) {
			if( !g_api_low ) {
				const Module api{ game::portal2_engine_signatures( ).shader_api_module };
				if( !api )
					return false;

				g_api_high = api.end( ).as< std::uintptr_t >( );
				g_api_low  = api.base( ).as< std::uintptr_t >( );
			}

			void*             frames[ 12 ];
			const std::size_t count = os::capture_stack( frames, 12 );
			for( std::size_t index = 0; index < count; ++index )
				if( shader_api( frames[ index ] ) )
					return true;

			return false;
		}

		using create_device_fn_t = long( P2SR_STDCALL* )( void* d3d, unsigned adapter, u32_t type, void* window,
		                                                  u32_t flags, void* parameters, void** out );
		create_device_fn_t g_create_device{ };
		void**             g_d3d_vtable{ };

		long P2SR_STDCALL create_device( void* d3d, unsigned adapter, u32_t type, void* window, u32_t flags,
		                                 void* parameters, void** out ) {
			const long result = g_create_device( d3d, adapter, type, window, flags, parameters, out );
			if( result >= 0 && out && *out && shader_api_on_stack( ) ) {
				// the savestates' objects belong to the old device.
				if( g_device )
					drop_all( );

				std::lock_guard< std::mutex > guard{ g_mutex };
				engine_device( *out );
			}

			return result;
		}

		void created_d3d( void* d3d ) {
			if( !d3d || g_d3d_vtable || !shader_api_on_stack( ) )
				return;

			void** const vtable = *static_cast< void*** >( d3d );
			if( patch_slot( &vtable[ create_device_slot ], reinterpret_cast< void* >( &create_device ),
			                reinterpret_cast< void** >( &g_create_device ) ) )
				g_d3d_vtable = vtable;
		}

		// one hook per runtime that may be loaded: d3d9.dll and DXVK's.
		using create9_fn_t = void*(P2SR_STDCALL*)( unsigned version );
		constexpr std::size_t max_runtimes{ 2 };
		function_hook_t       g_create9[ max_runtimes ];
		std::size_t           g_runtimes{ };

		template < std::size_t runtime >
		void* P2SR_STDCALL direct3d_create9( unsigned version ) {
			void* const d3d = reinterpret_cast< create9_fn_t >( g_create9[ runtime ].original( ) )( version );
			created_d3d( d3d );

			return d3d;
		}

		void* const create9_hooks[ max_runtimes ]{ reinterpret_cast< void* >( &direct3d_create9< 0 > ),
		                                           reinterpret_cast< void* >( &direct3d_create9< 1 > ) };

	}

	bool hook_runtime( std::uintptr_t base ) {
		if( !g_table ) {
			g_table = static_cast< object_t* >( os::allocate_pages( table_bytes, os::protection_t::read_write ) );
			g_work  = static_cast< object_t* >( os::allocate_pages( table_bytes, os::protection_t::read_write ) );
		}

		if( !g_table || !g_work || g_runtimes == max_runtimes )
			return false;

		if( !g_create9[ g_runtimes ].install( base, "Direct3DCreate9", create9_hooks[ g_runtimes ] ) )
			return false;

		++g_runtimes;
		return true;
	}

	bool active( ) noexcept {
		return g_active;
	}

	bool healthy( ) noexcept {
		return g_active && !g_overflow;
	}

	bool intact( std::size_t slot ) noexcept {
		return healthy( ) && slot < max_slots && g_slots[ slot ].m_intact;
	}

	void on_save( std::size_t slot ) {
		if( !g_active || slot >= max_slots )
			return;

		// a save replaces what the slot held.
		drop_slot( slot );
		slot_t& saved = g_slots[ slot ];

		const std::size_t count = copy_entries( 0, 0 );
		if( saved.m_capacity < count ) {
			if( saved.m_objects )
				os::free_pages( saved.m_objects, saved.m_capacity * sizeof( saved_t ) );

			saved.m_capacity = count + count / 2 + 256;
			saved.m_objects  = static_cast< saved_t* >(
                os::allocate_pages( saved.m_capacity * sizeof( saved_t ), os::protection_t::read_write ) );
			if( !saved.m_objects ) {
				saved.m_capacity = 0;
				g_overflow       = true;

				return;
			}
		}

		saved.m_count = 0;

		for( std::size_t index = 0; index < count; ++index ) {
			const object_t& entry = g_work[ index ];

			// without the reference just taken and the other savestates'.
			const long engine = static_cast< long >( add_ref( entry.m_object ) ) - 1 -
			                    static_cast< long >( slot_count( entry.m_mask ) );
			if( engine <= 0 ) {
				// only other savestates hold it.
				release( entry.m_object );
				continue;
			}

			// the new reference is this savestate's.
			saved.m_objects[ saved.m_count++ ] = saved_t{ entry.m_object, engine };
			std::lock_guard< std::mutex > guard{ g_mutex };

			if( object_t* const object = find( entry.m_object ) )
				object->m_mask |= slot_bit( slot );
		}

		std::sort( saved.m_objects, saved.m_objects + saved.m_count,
		           []( const saved_t& left, const saved_t& right ) { return left.m_object < right.m_object; } );
		saved.m_intact = true;
		g_pinned |= slot_bit( slot );
	}

	void after_restore( std::size_t slot ) {
		if( !g_active || slot >= max_slots )
			return;

		const std::size_t count = copy_entries( 0, 0 );
		for( std::size_t index = 0; index < count; ++index ) {
			const object_t& entry = g_work[ index ];

			// the restored engine holds what it held at save time (nothing
			// for an object the restored timeline doesn't have), and each
			// savestate holding it one more.
			const long wanted = saved_references( slot, entry.m_object ) +
			                    static_cast< long >( slot_count( entry.m_mask ) );

			long current = static_cast< long >( add_ref( entry.m_object ) ) - 1;
			for( ; current < wanted; ++current )
				add_ref( entry.m_object );

			for( ; current > wanted; --current )
				release( entry.m_object );

			// the temporary reference: an object nothing holds dies here.
			release( entry.m_object );
		}
	}

	void on_drop( std::size_t slot ) {
		if( !g_active || slot >= max_slots )
			return;

		slot_t& saved = g_slots[ slot ];
		drop_slot( slot );

		if( saved.m_objects )
			os::free_pages( saved.m_objects, saved.m_capacity * sizeof( saved_t ) );

		saved = slot_t{ };
	}

}
