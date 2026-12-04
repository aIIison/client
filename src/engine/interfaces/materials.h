#pragma once

#include "engine_signatures.h"
#include "interface.h"
#include "module.h"

#include <cstdint>
#include <cstring>

namespace p2sr::sdk {

	// IMaterialVar: only the integer value is read. It is the plain field at +8,
	// the same one CMaterial::GetMaterialVarFlag tests on the $flags var.
	class IMaterialVar final {
	public:
		static constexpr std::size_t int_value_offset{ 8 };

		int GetIntValue( ) const noexcept {
			int value{ };
			std::memcpy( &value, reinterpret_cast< const std::uint8_t* >( this ) + int_value_offset, sizeof( value ) );
			return value;
		}
	};

	// FindVarFast caches the parameter lookup in this caller-owned token. Zero
	// means not yet resolved; the material system fills it in on first use.
	struct material_var_token_t {
		std::uint32_t m_value{ };
	};

	// IMaterial: classification data read at bind time, and its reference count.
	class IMaterial final : public Interface {
	public:
		static constexpr std::size_t get_texture_group_name_slot{ 1 };
		static constexpr std::size_t increment_reference_count_slot{ 12 };
		static constexpr std::size_t decrement_reference_count_slot{ 13 };
		static constexpr std::size_t set_material_var_flag_slot{ 29 };
		static constexpr std::size_t get_material_var_flag_slot{ 30 };
		static constexpr std::size_t find_var_fast_slot{ 47 };
		static constexpr std::size_t get_shader_name_slot{ 49 };

		// MaterialVarFlags_t bits, from materialsystem.dll's flag-name table.
		// CMaterial::DrawMesh (slot 70) skips the draw while $no_draw is set.
		static constexpr int material_var_no_draw{ 1 << 2 };
		static constexpr int material_var_selfillum{ 1 << 6 };
		static constexpr int material_var_decal{ 1 << 16 };

		const char* GetTextureGroupName( ) {
			return call_virtual< const char* >( this, get_texture_group_name_slot );
		}

		// queues itself onto the render thread when the material system is threaded.
		void SetMaterialVarFlag( int flag, bool on ) {
			call_virtual< void, int, bool >( this, set_material_var_flag_slot, flag, on );
		}

		bool GetMaterialVarFlag( int flag ) {
			return call_virtual< bool, int >( this, get_material_var_flag_slot, flag );
		}

		// returns null when the material has no such parameter.
		IMaterialVar* FindVarFast( const char* name, material_var_token_t* token ) {
			return call_virtual< IMaterialVar*, const char*, material_var_token_t* >( this, find_var_fast_slot, name, token );
		}

		const char* GetShaderName( ) {
			return call_virtual< const char* >( this, get_shader_name_slot );
		}

		// IMaterialInternal's: it only counts a change, whatever the var.
		void ReportVarChanged( IMaterialVar* var ) {
			call_virtual< void, IMaterialVar* >( this, game::portal2_engine_signatures( ).material_report_var_changed_slot, var );
		}

		void IncrementReferenceCount( ) {
			call_virtual< void >( this, increment_reference_count_slot );
		}

		void DecrementReferenceCount( ) {
			call_virtual< void >( this, decrement_reference_count_slot );
		}
	};

	// ITexture: size, reference count, and creating its GPU surface.
	class ITexture final : public Interface {
	public:
		static constexpr std::size_t get_actual_width_slot{ 3 };
		static constexpr std::size_t get_actual_height_slot{ 4 };
		static constexpr std::size_t increment_reference_count_slot{ 10 };
		static constexpr std::size_t download_slot{ 13 };

		int GetActualWidth( ) {
			return call_virtual< int >( this, get_actual_width_slot );
		}

		int GetActualHeight( ) {
			return call_virtual< int >( this, get_actual_height_slot );
		}

		void IncrementReferenceCount( ) {
			call_virtual< void >( this, increment_reference_count_slot );
		}

		// Download( rect, additional creation flags ): create or refresh the GPU surface.
		void Download( ) {
			call_virtual< void, void*, int >( this, download_slot, nullptr, 0 );
		}
	};

	// ICallQueue runs a CFunctor (engine/functor.h) in render-thread order.
	class ICallQueue final : public Interface {
	public:
		static constexpr std::size_t queue_functor_slot{ 0 };

		void QueueFunctor( void* functor ) {
			call_virtual< void, void* >( this, queue_functor_slot, functor );
		}
	};

	// IMatRenderContext: material binding, render targets, clears, and a
	// temporary reference count. Hold one through RenderContextRef.
	class IMatRenderContext final : public Interface {
	public:
		static constexpr std::size_t release_slot{ 1 };
		static constexpr std::size_t begin_render_slot{ 2 };
		static constexpr std::size_t end_render_slot{ 3 };
		static constexpr std::size_t bind_slot{ 9 };
		static constexpr std::size_t clear_buffers_slot{ 12 };
		static constexpr std::size_t clear_color3_slot{ 73 };
		static constexpr std::size_t clear_color4_slot{ 74 };
		static constexpr std::size_t override_depth_enable_slot{ 75 };
		static constexpr std::size_t push_render_target_slot{ 108 };
		static constexpr std::size_t pop_render_target_slot{ 111 };
		// CMatQueuedRenderContext returns &m_CallQueueExternal (MSVC: lea eax,
		// [ecx+X]; ret. GCC: mov eax, [esp+4]; add eax, X; ret); the immediate
		// context returns null (xor eax,eax; ret, 33 C0 or 31 C0).
		static constexpr std::size_t get_call_queue_slot{ 142 };

		int Release( ) {
			return call_virtual< int >( this, release_slot );
		}

		void BeginRender( ) {
			call_virtual< void >( this, begin_render_slot );
		}

		void EndRender( ) {
			call_virtual< void >( this, end_render_slot );
		}

		void ClearBuffers( bool color, bool depth, bool stencil ) {
			call_virtual< void, bool, bool, bool >( this, clear_buffers_slot, color, depth, stencil );
		}

		void ClearColor3ub( unsigned char red, unsigned char green, unsigned char blue ) {
			call_virtual< void, unsigned char, unsigned char, unsigned char >( this, clear_color3_slot, red, green, blue );
		}

		void ClearColor4ub( unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha ) {
			call_virtual< void, unsigned char, unsigned char, unsigned char, unsigned char >( this, clear_color4_slot, red, green, blue, alpha );
		}

		void OverrideDepthEnable( bool enable, bool depth_enable, bool depth_test ) {
			call_virtual< void, bool, bool, bool >( this, override_depth_enable_slot, enable, depth_enable, depth_test );
		}

		void PushRenderTargetAndViewport( ITexture* texture, int x, int y, int width, int height ) {
			call_virtual< void, void*, int, int, int, int >( this, push_render_target_slot, texture, x, y, width, height );
		}

		void PopRenderTargetAndViewport( ) {
			call_virtual< void >( this, pop_render_target_slot );
		}

		ICallQueue* GetCallQueue( ) {
			return call_virtual< ICallQueue* >( this, get_call_queue_slot );
		}

		// whether get_call_queue_slot is one of the getters above in module
		// (the material system), so calling it is safe.
		bool CallQueueKnown( const Module& module ) const noexcept {
			const Address function = method( get_call_queue_slot );
			if( !module.contains( function, 3 ) )
				return false;

			const auto* bytes     = function.as< const std::uint8_t* >( );
			const bool  immediate = ( bytes[ 0 ] == 0x33 || bytes[ 0 ] == 0x31 ) && bytes[ 1 ] == 0xc0 && bytes[ 2 ] == 0xc3;
			if( immediate )
				return true;

			const bool queued_msvc = module.contains( function, 7 ) && bytes[ 0 ] == 0x8d && bytes[ 1 ] == 0x81 && bytes[ 6 ] == 0xc3;
			const bool queued_gcc  = module.contains( function, 10 ) && bytes[ 0 ] == 0x8b && bytes[ 1 ] == 0x44 && bytes[ 2 ] == 0x24 && bytes[ 3 ] == 0x04 &&
			                        bytes[ 4 ] == 0x05 && bytes[ 9 ] == 0xc3;
			return queued_msvc || queued_gcc;
		}

		Address BindAddress( ) const noexcept {
			return method( bind_slot );
		}

		void** BindSlot( ) noexcept {
			return method_slot( bind_slot );
		}
	};

	// MaterialSystem_Config_t, the material system's current video config:
	// only the video mode's size and the flags are read. The engine's
	// mat_setvideomode sets the windowed and no-border flags, and OverrideConfig
	// copies the whole config into the material system's own
	// (docs/re/engine_events.md).
	class MaterialSystemConfig final {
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

	// MaterialHandle_t.
	using material_handle_t = std::uint16_t;

	// VMaterialSystem080 owns material reloads, render contexts and the
	// video config.
	class IMaterialSystem : public Interface {
	public:
		static constexpr const char* version{ "VMaterialSystem080" };
		// returns the material system's one config (mov eax, offset; ret).
		static constexpr std::size_t get_current_config_slot{ 21 };
		static constexpr std::size_t reload_textures_slot{ 79 };
		static constexpr std::size_t reload_materials_slot{ 80 };
		static constexpr std::size_t get_render_context_slot{ 113 };
		// FindMaterial( name, group, complain, filter ) and
		// CreateNamedRenderTargetTextureEx2( name, width, height, size mode,
		// format, depth mode, texture flags, rt flags ).
		static constexpr std::size_t find_material_slot{ 82 };
		static constexpr std::size_t create_named_render_target_slot{ 97 };

		const MaterialSystemConfig* GetCurrentConfigForVideoCard( ) {
			return call_virtual< const MaterialSystemConfig* >( this, get_current_config_slot );
		}

		IMaterial* FindMaterial( const char* name, const char* group, bool complain, const char* filter ) {
			return call_virtual< IMaterial*, const char*, const char*, bool, const char* >( this, find_material_slot, name, group, complain, filter );
		}

		ITexture* CreateNamedRenderTargetTextureEx2( const char* name, int width, int height, int size_mode, int format, int depth, unsigned int texture_flags, unsigned int target_flags ) {
			return call_virtual< ITexture*, const char*, int, int, int, int, int, unsigned int, unsigned int >( this, create_named_render_target_slot, name, width, height, size_mode, format, depth, texture_flags, target_flags );
		}

		Address FindMaterialAddress( ) const noexcept {
			return method( find_material_slot );
		}

		Address CreateNamedRenderTargetAddress( ) const noexcept {
			return method( create_named_render_target_slot );
		}

		void ReloadTextures( ) {
			call_virtual< void >( this, reload_textures_slot );
		}

		void ReloadMaterials( const char* filter = nullptr ) {
			call_virtual< void, const char* >( this, reload_materials_slot, filter );
		}

		void ReloadFilesInList( FileList* files ) {
			call_virtual< void, FileList* >( this, game::portal2_engine_signatures( ).material_system_reload_files_slot, files );
		}

		// every material: from FirstMaterial through NextMaterial to InvalidMaterial.
		material_handle_t FirstMaterial( ) {
			return call_virtual< material_handle_t >( this, game::portal2_engine_signatures( ).material_system_first_material_slot );
		}

		material_handle_t NextMaterial( material_handle_t handle ) {
			return call_virtual< material_handle_t, material_handle_t >( this, game::portal2_engine_signatures( ).material_system_next_material_slot, handle );
		}

		material_handle_t InvalidMaterial( ) {
			return call_virtual< material_handle_t >( this, game::portal2_engine_signatures( ).material_system_invalid_material_slot );
		}

		IMaterial* GetMaterial( material_handle_t handle ) {
			return call_virtual< IMaterial*, material_handle_t >( this, game::portal2_engine_signatures( ).material_system_get_material_slot, handle );
		}

		IMatRenderContext* GetRenderContext( ) {
			return call_virtual< IMatRenderContext* >( this, get_render_context_slot );
		}

		Address ReloadTexturesAddress( ) const noexcept {
			return method( reload_textures_slot );
		}

		Address ReloadMaterialsAddress( ) const noexcept {
			return method( reload_materials_slot );
		}

		Address GetRenderContextAddress( ) const noexcept {
			return method( get_render_context_slot );
		}
	};

	// the current render context for one scope, released on exit, as Source's
	// own CMatRenderContextPtr does. Null when the material system has none.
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
