#pragma once

#include "function.h"
#include "game_modules.h"
#include "interface.h"
#include "module.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace p2sr::sdk {

	class CMatQueuedRenderContext;
	class FileList;

	// a material: its reference count, and the mark that a parameter changed.
	class IMaterial final : public Interface {
	public:
		union {
			Virtual< void( ), 12 > IncrementReferenceCount;
			Virtual< void( ), 13 > DecrementReferenceCount;

			// IMaterialInternal's own: it only counts a change, whatever the parameter (docs/re/modpacks.md, "A
			// texture's handles").
			Virtual< void( void* var ), 87 > ReportVarChanged;
		};
	};
	static_assert( sizeof( IMaterial ) == 1, "nothing may stand before a Virtual" );

	// runs a CFunctor (engine/functor.h) in render-thread order.
	class ICallQueue final : public Interface {
	public:
		union {
			Virtual< void( void* functor ), 0 > QueueFunctor;
		};
	};
	static_assert( sizeof( ICallQueue ) == 1, "nothing may stand before a Virtual" );

	// a render context, with a reference count of its own. hold one through RenderContextRef.
	class IMatRenderContext final : public Interface {
	public:
		union {
			Virtual< int( ), 1 > Release;

			Virtual< void( unsigned char red, unsigned char green, unsigned char blue ), 73 > ClearColor3ub;

			// CMatQueuedRenderContext returns &m_CallQueueExternal, and the immediate context returns null.
			Virtual< ICallQueue*( ), 142 > GetCallQueue;
		};

		// whether GetCallQueue is safe to call: the slot's function in module, the material system, is one of the
		// getters it should be.
		bool CallQueueKnown( const Module& module ) const {
			const Address function = ( &GetCallQueue ).function( );

			// the immediate context's: xor eax, eax; ret, in either encoding.
			if( module.matches( function, "33 C0 C3" ) || module.matches( function, "31 C0 C3" ) )
				return true;

			// the queued context's. MSVC: lea eax, [ecx + offset]; ret. GCC: mov eax, [esp + 4]; add eax, offset; ret.
			return module.matches( function, "8D 81 ? ? ? ? C3" ) ||
			       module.matches( function, "8B 44 24 04 05 ? ? ? ? C3" );
		}
	};
	static_assert( sizeof( IMatRenderContext ) == 1, "nothing may stand before a Virtual" );

	// the material system's current video config: only the video mode's size and the flags are read. the
	// engine's mat_setvideomode sets the windowed and no-border flags, and OverrideConfig copies the whole
	// config into the material system's own (docs/re/engine_events.md).
	class MaterialSystem_Config_t final {
	public:
		static constexpr std::size_t width_offset{ 0x0 };
		static constexpr std::size_t height_offset{ 0x4 };
		static constexpr std::size_t flags_offset{ 0x34 };

		static constexpr std::uint32_t flag_windowed{ 1u << 0 };
		static constexpr std::uint32_t flag_no_window_border{ 1u << 17 };

		int Width( ) const noexcept {
			return read< int >( width_offset );
		}

		int Height( ) const noexcept {
			return read< int >( height_offset );
		}

		std::uint32_t Flags( ) const noexcept {
			return read< std::uint32_t >( flags_offset );
		}

	private:
		template < typename value_t >
		value_t read( std::size_t offset ) const noexcept {
			value_t value{ };
			std::memcpy( &value, reinterpret_cast< const std::uint8_t* >( this ) + offset, sizeof( value ) );

			return value;
		}
	};

	// a material's place in the material system's list.
	using MaterialHandle_t = std::uint16_t;

	// VMaterialSystem080: the game's materials and textures, its render contexts and the video config.
	class IMaterialSystem : public Interface {
	public:
		static constexpr const char* version{ "VMaterialSystem080" };

		// MaterialContextType_t's MATERIAL_QUEUED_CONTEXT, for CreateRenderContext.
		static constexpr int queued_context_type{ 1 };

		union {
			// what EndFrame calls once a frame, with 0: it applies a changed config. the name is ours.
			Virtual< void( int ), 19 > frame_hook;

			// returns the material system's one config (mov eax, offset; ret).
			Virtual< const MaterialSystem_Config_t*( ), 21 > GetCurrentConfigForVideoCard;

			// loads every material that something uses, and its textures (docs/re/fixes.md).
			Virtual< void( ), 78 > CacheUsedMaterials;

			// every texture; every material, or those whose name holds the filter; what a list of files names
			// (docs/re/modpacks.md).
			Virtual< void( ), 79 >                    ReloadTextures;
			Virtual< void( const char* filter ), 80 > ReloadMaterials;
			Virtual< void( FileList* files ), 131 >   ReloadFilesInList;

			Virtual< IMaterial*( const char* name, const char* group, bool complain, const char* filter ), 82 >
			    FindMaterial;

			// every material: from FirstMaterial through NextMaterial to InvalidMaterial.
			Virtual< MaterialHandle_t( ), 84 >                         FirstMaterial;
			Virtual< MaterialHandle_t( MaterialHandle_t handle ), 85 > NextMaterial;
			Virtual< MaterialHandle_t( ), 86 >                         InvalidMaterial;
			Virtual< IMaterial*( MaterialHandle_t handle ), 87 >       GetMaterial;

			Virtual< IMatRenderContext*( ), 113 > GetRenderContext;

			// makes a context with the engine's allocator. nothing needs it on Windows, so its slot there isn't known.
			Virtual< CMatQueuedRenderContext*( int type ), linux_only, on_linux( 118 ) > CreateRenderContext;

			// whether EndFrame may end this frame. the name is ours.
			Virtual< bool( ), 128 > can_end_frame;
		};
	};
	static_assert( sizeof( IMaterialSystem ) == 1, "nothing may stand before a Virtual" );

	// the current render context for one scope, released on exit, as Source's own CMatRenderContextPtr does.
	// null when the material system has none.
	class RenderContextRef {
	public:
		explicit RenderContextRef( IMaterialSystem* materials ) noexcept
		    : m_context{ materials ? materials->GetRenderContext( ) : nullptr } {
		}

		~RenderContextRef( ) {
			if( m_context )
				m_context->Release( );
		}

		RenderContextRef( const RenderContextRef& )            = delete;
		RenderContextRef& operator=( const RenderContextRef& ) = delete;

		explicit operator bool( ) const noexcept {
			return m_context != nullptr;
		}

		IMatRenderContext* operator->( ) const noexcept {
			return m_context;
		}

	private:
		IMatRenderContext* m_context;
	};

}
