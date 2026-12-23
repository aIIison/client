#include "portal2_context.h"

#include "engine_signatures.h"
#include "game_profile.h"
#include "interface_factory.h"

namespace p2sr {

	void portal2_modules_t::refresh( ) noexcept {
		// the file names differ per OS; they come from the signature files.
		const game::engine_signatures_t& names = game::portal2_engine_signatures( );
		m_engine                               = Module{ names.engine_module };
		m_input_system                         = Module{ names.input_system_module };
		m_client                               = Module{ names.client_module };
		m_server                               = Module{ names.server_module };
		m_material_system                      = Module{ names.material_system_module };
		m_surface                              = Module{ names.surface_module };
		m_shader_api                           = Module{ names.shader_api_module };
		m_dxvk_d3d9                            = Module{ names.dxvk_d3d9_module };
		m_vulkan                               = Module{ names.vulkan_module };
		m_vstdlib                              = Module{ names.vstdlib_module };
		m_tier0                                = Module{ names.tier0_module };

		// the client's own module.
		m_core = Module::containing( reinterpret_cast< const void* >( &find_dxvk_device ) );
	}

	void Portal2Interfaces::connect( const portal2_modules_t& modules ) noexcept {
		disconnect( );

		const sdk::InterfaceFactory engine{ modules.m_engine };
		const sdk::InterfaceFactory client{ modules.m_client };
		const sdk::InterfaceFactory materials{ modules.m_material_system };
		const sdk::InterfaceFactory surface{ modules.m_surface };

		// one that isn't there stays null.
		m_cvar            = engine.get< sdk::ICvar >( );
		m_engine_client   = engine.get< sdk::IVEngineClient >( );
		m_model_render    = engine.get< sdk::IVModelRender >( );
		m_base_client     = client.get< sdk::IBaseClientDLL >( );
		m_material_system = materials.get< sdk::IMaterialSystem >( );
		m_surface         = surface.get< sdk::ISurface >( );
		m_engine_server   = engine.get< sdk::IVEngineServer >( );
		m_model_info      = engine.get< sdk::IVModelInfoClient >( );
		m_entity_list     = client.get< sdk::IClientEntityList >( );
		m_engine_sound    = engine.get< sdk::IEngineSound >( );
		m_engine_trace    = engine.get< sdk::IEngineTrace >( );

		if( m_cvar )
			return;

		// older Source branches also expose ICvar through a vstdlib factory getter.
		using get_factory_fn_t = sdk::create_interface_fn_t( P2SR_CDECL* )( );
		const auto get_factory = modules.m_vstdlib.export_function< get_factory_fn_t >( "VStdLib_GetICVarFactory" );
		if( get_factory )
			m_cvar = sdk::InterfaceFactory{ get_factory( ) }.get< sdk::ICvar >( );
	}

	void Portal2Interfaces::disconnect( ) noexcept {
		m_cvar            = nullptr;
		m_engine_client   = nullptr;
		m_model_render    = nullptr;
		m_base_client     = nullptr;
		m_material_system = nullptr;
		m_surface         = nullptr;
		m_engine_server   = nullptr;
		m_model_info      = nullptr;
		m_entity_list     = nullptr;
		m_engine_sound    = nullptr;
		m_engine_trace    = nullptr;
	}

	IDirect3DDevice9* find_dxvk_device( const portal2_modules_t& modules ) noexcept {
		// the device is there long before the client module that identifies the game: until then Portal 2's own values are
		// the ones.
		const game::profile_t*           profile = game::active( );
		const game::engine_signatures_t& engine  = profile ? *profile->engine : game::portal2_engine_signatures( );
		if( !engine.dxvk_device )
			return nullptr;

		const Address device_xref = modules.m_shader_api.find( engine.dxvk_device );
		if( !device_xref )
			return nullptr;

		// the instruction's operand is the address of the device global, and that global holds the device: two
		// dereferences, never one.
		const Address device_global = device_xref.operand( engine.xref_dxvk_device_global );
		return device_global.to< IDirect3DDevice9* >( );
	}

}
