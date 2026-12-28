#include "guards.h"

#include "abi.h"
#include "d3d9/d3d9_methods.h"
#include "game_modules.h"
#include "module.h"
#include "os.h"
#include "page_array.h"
#include "patches.h"
#include "pin_set.h"
#include "return_address.h"
#include "snapshot_memory.h"
#include "vmt.h"

#include <algorithm>
#include <atomic>
#include <mutex>

// adapted from ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see THIRD_PARTY_NOTICES.md).
namespace p2sr::savestates::guards::graphics {

	// the Direct3D objects are the runtime's, the shader API's tables of them are
	// in the arena. so each savestate holds a reference to every live object, and
	// a load sets the counts to match (docs/re/savestates.md, "Guards").
	// what the device is set to is the runtime's as well: each savestate keeps it.
	namespace {

		using release_fn_t = decltype( sdk::d3d9::Release )::function_fn_t;

		bool              g_active{ };  // the engine's device is hooked
		IDirect3DDevice9* g_device{ };
		std::uintptr_t    g_api_low{ };  // the shader API's image
		std::uintptr_t    g_api_high{ };
		std::mutex        g_mutex;  // the registry and the class table's writers

		// the engine's live objects: open addressing with linear probing,
		// under g_mutex. mask: the savestates holding a reference.
		struct object_t {
			IUnknown*   m_object;
			slot_mask_t m_mask;
		};

		constexpr std::size_t capacity{ std::size_t{ 1 } << 17 };
		constexpr std::size_t max_live{ capacity / 4 * 3 };

		object_t*   g_table{ };
		object_t*   g_work{ };  // a copy to change reference counts from without the lock
		std::size_t g_live{ };
		bool        g_overflow{ };

		std::size_t home( const void* object ) noexcept {
			return static_cast< std::size_t >( ( ( reinterpret_cast< std::uintptr_t >( object ) >> 3 ) * 2654435761u ) &
			                                   ( capacity - 1 ) );
		}

		void insert( IUnknown* object ) {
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

				// how far it is from its home, and from the gap.
				const std::size_t from_home = ( next - home( g_table[ next ].m_object ) ) & ( capacity - 1 );
				const std::size_t from_gap  = ( next - index ) & ( capacity - 1 );
				if( from_home >= from_gap ) {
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
				const bool picked = !filter || ( g_table[ index ].m_mask & filter );
				if( !g_table[ index ].m_object || !picked )
					continue;

				g_work[ count++ ] = g_table[ index ];
				g_table[ index ].m_mask &= ~unpin;
			}

			return count;
		}

		// per savestate: the engine's reference count of each object it holds,
		// sorted by address, and what the device was set to.
		struct saved_t {
			void* m_object;
			long  m_references;
		};

		struct slot_t {
			saved_t*    m_objects;
			std::size_t m_count;
			std::size_t m_capacity;
			bool        m_intact;

			IDirect3DStateBlock9* m_device_state;

			bool make_room( std::size_t count ) noexcept {
				if( m_capacity >= count )
					return true;

				free_array( m_objects, m_capacity );
				m_capacity = count + count / 2 + 256;
				m_objects  = allocate_array< saved_t >( m_capacity );
				if( !m_objects )
					m_capacity = 0;

				return m_objects != nullptr;
			}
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
			void**       m_vtable;
			release_fn_t m_release;
		};

		constexpr std::size_t      max_classes{ 32 };
		class_t                    g_classes[ max_classes ]{ };
		std::atomic< std::size_t > g_class_count{ };

		ULONG __stdcall released( IUnknown* object ) {
			void** const vtable   = vmt_of( object );
			release_fn_t original = nullptr;

			const std::size_t count = g_class_count.load( std::memory_order_acquire );
			for( std::size_t index = 0; index < count && !original; ++index )
				if( g_classes[ index ].m_vtable == vtable )
					original = g_classes[ index ].m_release;

			// only registered classes are patched.
			if( !original )
				return 1;

			const ULONG references = original( object );
			if( !references ) {
				std::lock_guard< std::mutex > guard{ g_mutex };
				erase( object );
			}

			return references;
		}

		// under g_mutex: hook the Release of object's class the first time
		// one is seen. false when it can't be: such an object must not be
		// tracked, its death would go unseen.
		bool hook_class( IUnknown* object ) {
			void** const      vtable = vmt_of( object );
			void** const      entry  = sdk::d3d9::Release.entry( object );
			const std::size_t count  = g_class_count.load( );
			for( std::size_t index = 0; index < count; ++index )
				if( g_classes[ index ].m_vtable == vtable )
					return true;

			if( count == max_classes || *entry == reinterpret_cast< void* >( &released ) )
				return false;

			g_classes[ count ] = class_t{ vtable, reinterpret_cast< release_fn_t >( *entry ) };
			g_class_count.store( count + 1, std::memory_order_release );
			void* original = nullptr;

			return patch_slot( entry, reinterpret_cast< void* >( &released ), &original );
		}

		bool shader_api( const void* address ) noexcept {
			return reinterpret_cast< std::uintptr_t >( address ) - g_api_low < g_api_high - g_api_low;
		}

		// out: where a method of the device put the object it made.
		template < typename interface_t >
		void track( IDirect3DDevice9* device, const void* caller, interface_t** out ) {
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
				g_work[ index ].m_object->Release( );

			slot_t& saved = g_slots[ slot ];
			if( saved.m_device_state )
				saved.m_device_state->Release( );

			g_pinned &= ~slot_bit( slot );
			saved.m_device_state = nullptr;
			saved.m_count        = 0;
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
			static inline decltype( sdk::d3d9::Reset )::function_fn_t                       m_Reset{ };
			static inline decltype( sdk::d3d9::CreateTexture )::function_fn_t               m_CreateTexture{ };
			static inline decltype( sdk::d3d9::CreateVolumeTexture )::function_fn_t         m_CreateVolumeTexture{ };
			static inline decltype( sdk::d3d9::CreateCubeTexture )::function_fn_t           m_CreateCubeTexture{ };
			static inline decltype( sdk::d3d9::CreateVertexBuffer )::function_fn_t          m_CreateVertexBuffer{ };
			static inline decltype( sdk::d3d9::CreateIndexBuffer )::function_fn_t           m_CreateIndexBuffer{ };
			static inline decltype( sdk::d3d9::CreateRenderTarget )::function_fn_t          m_CreateRenderTarget{ };
			static inline decltype( sdk::d3d9::CreateDepthStencilSurface )::function_fn_t   m_CreateDepthStencilSurface{ };
			static inline decltype( sdk::d3d9::CreateOffscreenPlainSurface )::function_fn_t m_CreateOffscreenPlainSurface{ };
			static inline decltype( sdk::d3d9::CreateStateBlock )::function_fn_t            m_CreateStateBlock{ };
			static inline decltype( sdk::d3d9::EndStateBlock )::function_fn_t               m_EndStateBlock{ };
			static inline decltype( sdk::d3d9::CreateVertexDeclaration )::function_fn_t     m_CreateVertexDeclaration{ };
			static inline decltype( sdk::d3d9::CreateVertexShader )::function_fn_t          m_CreateVertexShader{ };
			static inline decltype( sdk::d3d9::CreatePixelShader )::function_fn_t           m_CreatePixelShader{ };
			static inline decltype( sdk::d3d9::CreateQuery )::function_fn_t                 m_CreateQuery{ };

			static HRESULT __stdcall Reset( IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters ) {
				if( device == g_device )
					drop_all( );

				return m_Reset( device, parameters );
			}

			static HRESULT __stdcall CreateTexture( IDirect3DDevice9* device, UINT width, UINT height, UINT levels,
			                                        DWORD usage, D3DFORMAT format, D3DPOOL pool,
			                                        IDirect3DTexture9** out, HANDLE* shared ) {
				const HRESULT result = m_CreateTexture( device, width, height, levels, usage, format, pool, out, shared );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateVolumeTexture(
			    IDirect3DDevice9* device, UINT width, UINT height, UINT depth, UINT levels, DWORD usage,
			    D3DFORMAT format, D3DPOOL pool, IDirect3DVolumeTexture9** out, HANDLE* shared ) {
				const HRESULT result = m_CreateVolumeTexture( device, width, height, depth, levels, usage, format, pool, out,
				                                              shared );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateCubeTexture( IDirect3DDevice9* device, UINT edge, UINT levels,
			                                            DWORD usage, D3DFORMAT format, D3DPOOL pool,
			                                            IDirect3DCubeTexture9** out, HANDLE* shared ) {
				const HRESULT result = m_CreateCubeTexture( device, edge, levels, usage, format, pool, out, shared );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateVertexBuffer( IDirect3DDevice9* device, UINT length, DWORD usage,
			                                             DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer9** out,
			                                             HANDLE* shared ) {
				const HRESULT result = m_CreateVertexBuffer( device, length, usage, fvf, pool, out, shared );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateIndexBuffer( IDirect3DDevice9* device, UINT length, DWORD usage,
			                                            D3DFORMAT format, D3DPOOL pool, IDirect3DIndexBuffer9** out,
			                                            HANDLE* shared ) {
				const HRESULT result = m_CreateIndexBuffer( device, length, usage, format, pool, out, shared );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateRenderTarget(
			    IDirect3DDevice9* device, UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE samples,
			    DWORD quality, BOOL lockable, IDirect3DSurface9** out, HANDLE* shared ) {
				const HRESULT result = m_CreateRenderTarget( device, width, height, format, samples, quality, lockable, out,
				                                             shared );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateDepthStencilSurface(
			    IDirect3DDevice9* device, UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE samples,
			    DWORD quality, BOOL discard, IDirect3DSurface9** out, HANDLE* shared ) {
				const HRESULT result = m_CreateDepthStencilSurface( device, width, height, format, samples, quality, discard, out,
				                                                    shared );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateOffscreenPlainSurface( IDirect3DDevice9* device, UINT width, UINT height,
			                                                      D3DFORMAT format, D3DPOOL pool,
			                                                      IDirect3DSurface9** out, HANDLE* shared ) {
				const HRESULT result = m_CreateOffscreenPlainSurface( device, width, height, format, pool, out, shared );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateStateBlock( IDirect3DDevice9* device, D3DSTATEBLOCKTYPE type,
			                                           IDirect3DStateBlock9** out ) {
				const HRESULT result = m_CreateStateBlock( device, type, out );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall EndStateBlock( IDirect3DDevice9* device, IDirect3DStateBlock9** out ) {
				const HRESULT result = m_EndStateBlock( device, out );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateVertexDeclaration(
			    IDirect3DDevice9* device, const D3DVERTEXELEMENT9* elements, IDirect3DVertexDeclaration9** out ) {
				const HRESULT result = m_CreateVertexDeclaration( device, elements, out );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreateVertexShader( IDirect3DDevice9* device, const DWORD* code,
			                                             IDirect3DVertexShader9** out ) {
				const HRESULT result = m_CreateVertexShader( device, code, out );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			static HRESULT __stdcall CreatePixelShader( IDirect3DDevice9* device, const DWORD* code,
			                                            IDirect3DPixelShader9** out ) {
				const HRESULT result = m_CreatePixelShader( device, code, out );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			// out is null for a support check.
			static HRESULT __stdcall CreateQuery( IDirect3DDevice9* device, D3DQUERYTYPE type,
			                                      IDirect3DQuery9** out ) {
				const HRESULT result = m_CreateQuery( device, type, out );
				if( SUCCEEDED( result ) )
					track( device, _ReturnAddress( ), out );

				return result;
			}

			// takes one method over; original gets what its entry held.
			template < typename method_t, typename function_fn_t = typename method_t::function_fn_t >
			static bool take( method_t method, IDirect3DDevice9* device, function_fn_t ours, function_fn_t& original ) {
				return patch_slot( method.entry( device ), reinterpret_cast< void* >( ours ),
				                   reinterpret_cast< void** >( &original ) );
			}

			// every method that makes an object, and Reset. false once one can't be.
			static bool install( IDirect3DDevice9* device ) {
				return take( sdk::d3d9::Reset, device, &Reset, m_Reset ) &&
				       take( sdk::d3d9::CreateTexture, device, &CreateTexture, m_CreateTexture ) &&
				       take( sdk::d3d9::CreateVolumeTexture, device, &CreateVolumeTexture, m_CreateVolumeTexture ) &&
				       take( sdk::d3d9::CreateCubeTexture, device, &CreateCubeTexture, m_CreateCubeTexture ) &&
				       take( sdk::d3d9::CreateVertexBuffer, device, &CreateVertexBuffer, m_CreateVertexBuffer ) &&
				       take( sdk::d3d9::CreateIndexBuffer, device, &CreateIndexBuffer, m_CreateIndexBuffer ) &&
				       take( sdk::d3d9::CreateRenderTarget, device, &CreateRenderTarget, m_CreateRenderTarget ) &&
				       take( sdk::d3d9::CreateDepthStencilSurface, device, &CreateDepthStencilSurface,
				             m_CreateDepthStencilSurface ) &&
				       take( sdk::d3d9::CreateOffscreenPlainSurface, device, &CreateOffscreenPlainSurface,
				             m_CreateOffscreenPlainSurface ) &&
				       take( sdk::d3d9::CreateStateBlock, device, &CreateStateBlock, m_CreateStateBlock ) &&
				       take( sdk::d3d9::EndStateBlock, device, &EndStateBlock, m_EndStateBlock ) &&
				       take( sdk::d3d9::CreateVertexDeclaration, device, &CreateVertexDeclaration, m_CreateVertexDeclaration ) &&
				       take( sdk::d3d9::CreateVertexShader, device, &CreateVertexShader, m_CreateVertexShader ) &&
				       take( sdk::d3d9::CreatePixelShader, device, &CreatePixelShader, m_CreatePixelShader ) &&
				       take( sdk::d3d9::CreateQuery, device, &CreateQuery, m_CreateQuery );
			}
		};

		void** g_device_vtable{ };
		bool   g_device_failed{ };

		// under g_mutex.
		void engine_device( IDirect3DDevice9* device ) {
			void** const vtable = vmt_of( device );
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
				g_device_failed = !device_hooks_t::install( device );
			}

			g_active = !g_device_failed;
		}

		// whether the engine's shader API is among the callers. not just the direct one: the Steam overlay wraps
		// Direct3DCreate9 and CreateDevice, so those calls come from GameOverlayRenderer.dll on its behalf.
		bool shader_api_on_stack( ) {
			if( !g_api_low ) {
				const Module api{ sdk::module_files::shader_api };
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

		decltype( sdk::d3d9::CreateDevice )::function_fn_t g_create_device{ };
		void**                                             g_d3d_vtable{ };

		HRESULT __stdcall CreateDevice( IDirect3D9* d3d, UINT adapter, D3DDEVTYPE type, HWND window, DWORD flags,
		                                D3DPRESENT_PARAMETERS* parameters, IDirect3DDevice9** out ) {
			const HRESULT result = g_create_device( d3d, adapter, type, window, flags, parameters, out );
			if( SUCCEEDED( result ) && out && *out && shader_api_on_stack( ) ) {
				// the savestates' objects belong to the old device.
				if( g_device )
					drop_all( );

				std::lock_guard< std::mutex > guard{ g_mutex };
				engine_device( *out );
			}

			return result;
		}

		void created_d3d( IDirect3D9* d3d ) {
			if( !d3d || g_d3d_vtable || !shader_api_on_stack( ) )
				return;

			if( patch_slot( sdk::d3d9::CreateDevice.entry( d3d ), reinterpret_cast< void* >( &CreateDevice ),
			                reinterpret_cast< void** >( &g_create_device ) ) )
				g_d3d_vtable = vmt_of( d3d );
		}

		// one hook per runtime that may be loaded: d3d9.dll and DXVK's.
		constexpr std::size_t max_runtimes{ 2 };
		function_hook_t       g_create9[ max_runtimes ];
		std::size_t           g_runtimes{ };

		template < std::size_t runtime >
		IDirect3D9* __stdcall Direct3DCreate9( UINT version ) {
			const auto original =
			    reinterpret_cast< sdk::d3d9::Direct3DCreate9_fn_t >( g_create9[ runtime ].original( ) );
			IDirect3D9* const d3d = original( version );
			created_d3d( d3d );

			return d3d;
		}

		void* const create9_hooks[ max_runtimes ]{ reinterpret_cast< void* >( &Direct3DCreate9< 0 > ),
		                                           reinterpret_cast< void* >( &Direct3DCreate9< 1 > ) };

	}

	bool hook_runtime( std::uintptr_t base ) {
		if( !g_table ) {
			g_table = allocate_array< object_t >( capacity );
			g_work  = allocate_array< object_t >( capacity );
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
		if( !saved.make_room( count ) ) {
			g_overflow = true;
			return;
		}

		// take a reference to every object the engine holds.
		saved.m_count = 0;
		for( std::size_t index = 0; index < count; ++index ) {
			const object_t& entry = g_work[ index ];

			// without the reference just taken and the other savestates'.
			const long engine = static_cast< long >( entry.m_object->AddRef( ) ) - 1 -
			                    static_cast< long >( slot_count( entry.m_mask ) );
			if( engine <= 0 ) {
				// only other savestates hold it.
				entry.m_object->Release( );
				continue;
			}

			// the new reference is this savestate's.
			saved.m_objects[ saved.m_count++ ] = saved_t{ entry.m_object, engine };

			std::lock_guard< std::mutex > guard{ g_mutex };
			if( object_t* const object = find( entry.m_object ) )
				object->m_mask |= slot_bit( slot );
		}

		// sorted, for saved_references.
		std::sort( saved.m_objects, saved.m_objects + saved.m_count,
		           []( const saved_t& left, const saved_t& right ) { return left.m_object < right.m_object; } );

		// its textures, sampler states, shader constants and the rest.
		if( FAILED( g_device->CreateStateBlock( D3DSBT_ALL, &saved.m_device_state ) ) )
			g_overflow = true;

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

			long current = static_cast< long >( entry.m_object->AddRef( ) ) - 1;
			for( ; current < wanted; ++current )
				entry.m_object->AddRef( );

			for( ; current > wanted; --current )
				entry.m_object->Release( );

			// the temporary reference: an object nothing holds dies here.
			entry.m_object->Release( );
		}

		// the restored shader API only sends what differs from what it set last, so the device has to be set to that.
		g_slots[ slot ].m_device_state->Apply( );
	}

	void on_drop( std::size_t slot ) {
		if( !g_active || slot >= max_slots )
			return;

		slot_t& saved = g_slots[ slot ];
		drop_slot( slot );

		free_array( saved.m_objects, saved.m_capacity );
		saved = slot_t{ };
	}

}
