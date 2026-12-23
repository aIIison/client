#pragma once

#include "engine_signatures.h"
#include "interface.h"
#include "module.h"

#include <cstdint>
#include <cstring>

namespace p2sr::sdk {

	// a material's parameter. its integer value is a plain field, the one CMaterial::GetMaterialVarFlag tests on the $flags
	// var.
	class IMaterialVar final {
	public:
		static constexpr std::size_t int_value_offset{ 8 };
	};

	// a material: its reference count, and the mark that a parameter changed.
	class IMaterial final : public Interface {
	public:
		static constexpr std::size_t get_texture_group_name_slot{ 1 };
		static constexpr std::size_t increment_reference_count_slot{ 12 };
		static constexpr std::size_t decrement_reference_count_slot{ 13 };
		static constexpr std::size_t set_material_var_flag_slot{ 29 };
		static constexpr std::size_t get_material_var_flag_slot{ 30 };
		static constexpr std::size_t find_var_fast_slot{ 47 };
		static constexpr std::size_t get_shader_name_slot{ 49 };

		// IMaterialInternal's own: it only counts a change, whatever the var.
		void ReportVarChanged( IMaterialVar* var ) {
			call_virtual< void, IMaterialVar* >(
			    this, game::portal2_engine_signatures( ).material_report_var_changed_slot, var );
		}

		void IncrementReferenceCount( ) {
			call_virtual< void >( this, increment_reference_count_slot );
		}

		void DecrementReferenceCount( ) {
			call_virtual< void >( this, decrement_reference_count_slot );
		}
	};

	// a texture: its reference count, and creating its GPU surface.
	class ITexture final : public Interface {
	public:
		static constexpr std::size_t get_actual_width_slot{ 3 };
		static constexpr std::size_t get_actual_height_slot{ 4 };
		static constexpr std::size_t increment_reference_count_slot{ 10 };
		static constexpr std::size_t download_slot{ 13 };

		void IncrementReferenceCount( ) {
			call_virtual< void >( this, increment_reference_count_slot );
		}

		// Download( rect, additional creation flags ): creates or refreshes the GPU surface.
		void Download( ) {
			call_virtual< void, void*, int >( this, download_slot, nullptr, 0 );
		}
	};

	// runs a CFunctor (engine/functor.h) in render-thread order.
	class ICallQueue final : public Interface {
	public:
		static constexpr std::size_t queue_functor_slot{ 0 };

		void QueueFunctor( void* functor ) {
			call_virtual< void, void* >( this, queue_functor_slot, functor );
		}
	};

	// a render context, with a reference count of its own. hold one through RenderContextRef.
	class IMatRenderContext final : public Interface {
	public:
		static constexpr std::size_t release_slot{ 1 };
		static constexpr std::size_t begin_render_slot{ 2 };
		static constexpr std::size_t end_render_slot{ 3 };
		static constexpr std::size_t clear_buffers_slot{ 12 };
		static constexpr std::size_t clear_color3_slot{ 73 };
		static constexpr std::size_t clear_color4_slot{ 74 };
		static constexpr std::size_t override_depth_enable_slot{ 75 };
		static constexpr std::size_t push_render_target_slot{ 108 };
		static constexpr std::size_t pop_render_target_slot{ 111 };

		// CMatQueuedRenderContext returns &m_CallQueueExternal, and the immediate context returns null.
		static constexpr std::size_t get_call_queue_slot{ 142 };

		int Release( ) {
			return call_virtual< int >( this, release_slot );
		}

		void ClearColor3ub( unsigned char red, unsigned char green, unsigned char blue ) {
			call_virtual< void, unsigned char, unsigned char, unsigned char >( this, clear_color3_slot, red, green,
			                                                                   blue );
		}

		ICallQueue* GetCallQueue( ) {
			return call_virtual< ICallQueue* >( this, get_call_queue_slot );
		}

		// whether GetCallQueue is safe to call: the slot's function in module, the material system, is one of the getters it
		// should be.
		bool CallQueueKnown( const Module& module ) const {
			const Address function = method( get_call_queue_slot );

			// the immediate context's: xor eax, eax; ret, in either encoding.
			if( module.matches( function, "33 C0 C3" ) || module.matches( function, "31 C0 C3" ) )
				return true;

			// the queued context's. MSVC: lea eax, [ecx + offset]; ret. GCC: mov eax, [esp + 4]; add eax, offset; ret.
			return module.matches( function, "8D 81 ? ? ? ? C3" ) ||
			       module.matches( function, "8B 44 24 04 05 ? ? ? ? C3" );
		}
	};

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

	class FileList;

	// a material's place in the material system's list.
	using MaterialHandle_t = std::uint16_t;

	// VMaterialSystem080: the game's materials and textures, its render contexts and the video config.
	class IMaterialSystem : public Interface {
	public:
		static constexpr const char* version{ "VMaterialSystem080" };

		// returns the material system's one config (mov eax, offset; ret).
		static constexpr std::size_t get_current_config_slot{ 21 };
		static constexpr std::size_t reload_textures_slot{ 79 };
		static constexpr std::size_t reload_materials_slot{ 80 };
		static constexpr std::size_t get_render_context_slot{ 113 };

		// FindMaterial( name, group, complain, filter ) and CreateNamedRenderTargetTextureEx2( name, width,
		// height, size mode, format, depth mode, texture flags, rt flags ).
		static constexpr std::size_t find_material_slot{ 82 };
		static constexpr std::size_t create_named_render_target_slot{ 97 };

		const MaterialSystem_Config_t* GetCurrentConfigForVideoCard( ) {
			return call_virtual< const MaterialSystem_Config_t* >( this, get_current_config_slot );
		}

		IMaterial* FindMaterial( const char* name, const char* group, bool complain, const char* filter ) {
			return call_virtual< IMaterial*, const char*, const char*, bool, const char* >(
			    this, find_material_slot, name, group, complain, filter );
		}

		void ReloadTextures( ) {
			call_virtual< void >( this, reload_textures_slot );
		}

		void ReloadMaterials( const char* filter = nullptr ) {
			call_virtual< void, const char* >( this, reload_materials_slot, filter );
		}

		void ReloadFilesInList( FileList* files ) {
			call_virtual< void, FileList* >( this, game::portal2_engine_signatures( ).material_system_reload_files_slot,
			                                 files );
		}

		// every material: from FirstMaterial through NextMaterial to InvalidMaterial.
		MaterialHandle_t FirstMaterial( ) {
			return call_virtual< MaterialHandle_t >(
			    this, game::portal2_engine_signatures( ).material_system_first_material_slot );
		}

		MaterialHandle_t NextMaterial( MaterialHandle_t handle ) {
			return call_virtual< MaterialHandle_t, MaterialHandle_t >(
			    this, game::portal2_engine_signatures( ).material_system_next_material_slot, handle );
		}

		MaterialHandle_t InvalidMaterial( ) {
			return call_virtual< MaterialHandle_t >(
			    this, game::portal2_engine_signatures( ).material_system_invalid_material_slot );
		}

		IMaterial* GetMaterial( MaterialHandle_t handle ) {
			return call_virtual< IMaterial*, MaterialHandle_t >(
			    this, game::portal2_engine_signatures( ).material_system_get_material_slot, handle );
		}

		IMatRenderContext* GetRenderContext( ) {
			return call_virtual< IMatRenderContext* >( this, get_render_context_slot );
		}
	};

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
