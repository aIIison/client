#include "portal2_context.h"

#include "game_modules.h"
#include "interface_factory.h"
#include "shaderapi/shader_device.h"

namespace p2sr {

	void portal2_modules_t::refresh( ) noexcept {
		m_engine          = Module{ sdk::module_files::engine };
		m_input_system    = Module{ sdk::module_files::input_system };
		m_client          = Module{ sdk::module_files::client };
		m_server          = Module{ sdk::module_files::server };
		m_material_system = Module{ sdk::module_files::material_system };
		m_shader_api      = Module{ sdk::module_files::shader_api };
		m_dxvk_d3d9       = Module{ sdk::module_files::dxvk };
		m_vulkan          = Module{ sdk::module_files::vulkan };
		m_vstdlib         = Module{ sdk::module_files::vstdlib };
		m_tier0           = Module{ sdk::module_files::tier0 };

		// the client's own module.
		m_core = Module::containing( reinterpret_cast< const void* >( &find_dxvk_device ) );
	}

	void Portal2Interfaces::connect( const portal2_modules_t& modules ) noexcept {
		disconnect( );

		const sdk::InterfaceFactory engine{ modules.m_engine };
		const sdk::InterfaceFactory client{ modules.m_client };
		const sdk::InterfaceFactory materials{ modules.m_material_system };

		// one that isn't there stays null.
		m_cvar            = engine.get< sdk::ICvar >( );
		m_engine_client   = engine.get< sdk::IVEngineClient >( );
		m_model_render    = engine.get< sdk::IVModelRender >( );
		m_base_client     = client.get< sdk::IBaseClientDLL >( );
		m_material_system = materials.get< sdk::IMaterialSystem >( );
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
		m_engine_server   = nullptr;
		m_model_info      = nullptr;
		m_entity_list     = nullptr;
		m_engine_sound    = nullptr;
		m_engine_trace    = nullptr;
	}

	IDirect3DDevice9* find_dxvk_device( const portal2_modules_t& modules ) noexcept {
		// the device is there long before the client module that identifies the game, so this gives the module itself.
		// the global holds the device.
		const found_signature_t global = sdk::d3d_device.signature( ).find( modules.m_shader_api );
		return global ? global.m_address.to< IDirect3DDevice9* >( ) : nullptr;
	}

}
