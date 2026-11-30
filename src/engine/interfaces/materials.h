#pragma once

#include "interface.h"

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
			using function_t = const char*(P2SR_THISCALL*)( void* );
			return invoke< get_texture_group_name_slot, function_t >( );
		}

		// queues itself onto the render thread when the material system is threaded.
		void SetMaterialVarFlag( int flag, bool on ) {
			using function_t = void( P2SR_THISCALL* )( void*, int, bool );
			invoke< set_material_var_flag_slot, function_t >( flag, on );
		}

		bool GetMaterialVarFlag( int flag ) {
			using function_t = bool( P2SR_THISCALL* )( void*, int );
			return invoke< get_material_var_flag_slot, function_t >( flag );
		}

		// returns null when the material has no such parameter.
		IMaterialVar* FindVarFast( const char* name, material_var_token_t* token ) {
			using function_t = IMaterialVar*(P2SR_THISCALL*)( void*, const char*, material_var_token_t* );
			return invoke< find_var_fast_slot, function_t >( name, token );
		}

		const char* GetShaderName( ) {
			using function_t = const char*(P2SR_THISCALL*)( void* );
			return invoke< get_shader_name_slot, function_t >( );
		}

		void IncrementReferenceCount( ) {
			using function_t = void( P2SR_THISCALL* )( void* );
			invoke< increment_reference_count_slot, function_t >( );
		}

		void DecrementReferenceCount( ) {
			using function_t = void( P2SR_THISCALL* )( void* );
			invoke< decrement_reference_count_slot, function_t >( );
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
			using function_t = int( P2SR_THISCALL* )( void* );
			return invoke< get_actual_width_slot, function_t >( );
		}

		int GetActualHeight( ) {
			using function_t = int( P2SR_THISCALL* )( void* );
			return invoke< get_actual_height_slot, function_t >( );
		}

		void IncrementReferenceCount( ) {
			using function_t = void( P2SR_THISCALL* )( void* );
			invoke< increment_reference_count_slot, function_t >( );
		}

		// Download( rect, additional creation flags ): create or refresh the GPU surface.
		void Download( ) {
			using function_t = void( P2SR_THISCALL* )( void*, void*, int );
			invoke< download_slot, function_t >( nullptr, 0 );
		}
	};

	// ICallQueue runs a CFunctor (engine/functor.h) in render-thread order.
	class ICallQueue final : public Interface {
	public:
		static constexpr std::size_t queue_functor_slot{ 0 };

		void QueueFunctor( void* functor ) {
			using function_t = void( P2SR_THISCALL* )( void*, void* );
			invoke< queue_functor_slot, function_t >( functor );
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
		// CMatQueuedRenderContext returns &m_CallQueueExternal (lea eax,[ecx+X];
		// ret); the immediate context returns null (xor eax,eax; ret).
		static constexpr std::size_t get_call_queue_slot{ 142 };

		int Release( ) {
			using function_t = int( P2SR_THISCALL* )( void* );
			return invoke< release_slot, function_t >( );
		}

		void BeginRender( ) {
			using function_t = void( P2SR_THISCALL* )( void* );
			invoke< begin_render_slot, function_t >( );
		}

		void EndRender( ) {
			using function_t = void( P2SR_THISCALL* )( void* );
			invoke< end_render_slot, function_t >( );
		}

		void ClearBuffers( bool color, bool depth, bool stencil ) {
			using function_t = void( P2SR_THISCALL* )( void*, bool, bool, bool );
			invoke< clear_buffers_slot, function_t >( color, depth, stencil );
		}

		void ClearColor3ub( unsigned char red, unsigned char green, unsigned char blue ) {
			using function_t = void( P2SR_THISCALL* )( void*, unsigned char, unsigned char, unsigned char );
			invoke< clear_color3_slot, function_t >( red, green, blue );
		}

		void ClearColor4ub( unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha ) {
			using function_t = void( P2SR_THISCALL* )( void*, unsigned char, unsigned char, unsigned char, unsigned char );
			invoke< clear_color4_slot, function_t >( red, green, blue, alpha );
		}

		void OverrideDepthEnable( bool enable, bool depth_enable, bool depth_test ) {
			using function_t = void( P2SR_THISCALL* )( void*, bool, bool, bool );
			invoke< override_depth_enable_slot, function_t >( enable, depth_enable, depth_test );
		}

		void PushRenderTargetAndViewport( ITexture* texture, int x, int y, int width, int height ) {
			using function_t = void( P2SR_THISCALL* )( void*, void*, int, int, int, int );
			invoke< push_render_target_slot, function_t >( texture, x, y, width, height );
		}

		void PopRenderTargetAndViewport( ) {
			using function_t = void( P2SR_THISCALL* )( void* );
			invoke< pop_render_target_slot, function_t >( );
		}

		ICallQueue* GetCallQueue( ) {
			using function_t = ICallQueue*(P2SR_THISCALL*)( void* );
			return invoke< get_call_queue_slot, function_t >( );
		}

		Address GetCallQueueAddress( ) const noexcept {
			return method( get_call_queue_slot );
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

	// VMaterialSystem080 owns material reloads, render contexts and the
	// video config.
	class IMaterialSystem final : public Interface {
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
			using function_t = const MaterialSystemConfig*(P2SR_THISCALL*)( void* );
			return invoke< get_current_config_slot, function_t >( );
		}

		IMaterial* FindMaterial( const char* name, const char* group, bool complain, const char* filter ) {
			using function_t = IMaterial*(P2SR_THISCALL*)( void*, const char*, const char*, bool, const char* );
			return invoke< find_material_slot, function_t >( name, group, complain, filter );
		}

		ITexture* CreateNamedRenderTargetTextureEx2( const char* name, int width, int height, int size_mode, int format, int depth, unsigned int texture_flags, unsigned int target_flags ) {
			using function_t = ITexture*(P2SR_THISCALL*)( void*, const char*, int, int, int, int, int, unsigned int, unsigned int );
			return invoke< create_named_render_target_slot, function_t >( name, width, height, size_mode, format, depth, texture_flags, target_flags );
		}

		Address FindMaterialAddress( ) const noexcept {
			return method( find_material_slot );
		}

		Address CreateNamedRenderTargetAddress( ) const noexcept {
			return method( create_named_render_target_slot );
		}

		void ReloadTextures( ) {
			using function_t = void( P2SR_THISCALL* )( void* );
			invoke< reload_textures_slot, function_t >( );
		}

		void ReloadMaterials( const char* filter = nullptr ) {
			using function_t = void( P2SR_THISCALL* )( void*, const char* );
			invoke< reload_materials_slot, function_t >( filter );
		}

		IMatRenderContext* GetRenderContext( ) {
			using function_t = IMatRenderContext*(P2SR_THISCALL*)( void* );
			return invoke< get_render_context_slot, function_t >( );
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
