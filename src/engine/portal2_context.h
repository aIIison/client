#pragma once

#include "interfaces.h"
#include "module.h"
#include "sdk.h"

// only the device pointer is passed around here, so the type stays incomplete
// and engine/ needs neither the Windows SDK's nor DXVK-native's <d3d9.h>.
struct IDirect3DDevice9;

namespace p2sr {

	// one snapshot of the Portal 2 images used by production code.
	// every Module is borrowed from the OS loader and owns no lifetime.
	struct portal2_modules_t {
		void refresh( ) noexcept;

		Module m_engine;
		Module m_input_system;
		Module m_client;
		Module m_server;
		Module m_material_system;
		Module m_surface;
		Module m_shader_api;
		Module m_dxvk_d3d9;
		Module m_vulkan;
		Module m_vstdlib;
		Module m_tier0;
		Module m_core;
	};

	// acquire every named Source interface once during startup.
	// features receive these non-owning pointers and retain their own hooks.
	class Portal2Interfaces {
	public:
		void connect( const portal2_modules_t& modules ) noexcept;
		void disconnect( ) noexcept;

		sdk::ICvar* cvar( ) const noexcept {
			return m_cvar;
		}

		sdk::IVEngineClient* engine_client( ) const noexcept {
			return m_engine_client;
		}

		sdk::IVModelRender* model_render( ) const noexcept {
			return m_model_render;
		}

		sdk::IBaseClientDLL* base_client( ) const noexcept {
			return m_base_client;
		}

		sdk::IMaterialSystem* material_system( ) const noexcept {
			return m_material_system;
		}

		sdk::ISurface* surface( ) const noexcept {
			return m_surface;
		}

		sdk::IVEngineServer* engine_server( ) const noexcept {
			return m_engine_server;
		}

		sdk::IVModelInfoClient* model_info( ) const noexcept {
			return m_model_info;
		}

		sdk::IClientEntityList* entity_list( ) const noexcept {
			return m_entity_list;
		}

		sdk::IEngineSound* engine_sound( ) const noexcept {
			return m_engine_sound;
		}

		sdk::IEngineTrace* engine_trace( ) const noexcept {
			return m_engine_trace;
		}

	private:
		sdk::ICvar*             m_cvar{ };
		sdk::IVEngineClient*    m_engine_client{ };
		sdk::IVModelRender*     m_model_render{ };
		sdk::IBaseClientDLL*    m_base_client{ };
		sdk::IMaterialSystem*   m_material_system{ };
		sdk::ISurface*          m_surface{ };
		sdk::IVEngineServer*    m_engine_server{ };
		sdk::IVModelInfoClient* m_model_info{ };
		sdk::IClientEntityList* m_entity_list{ };
		sdk::IEngineSound*      m_engine_sound{ };
		sdk::IEngineTrace*      m_engine_trace{ };
	};

	// resolve the one live D3D9 device stored by Portal 2's Vulkan shader API.
	IDirect3DDevice9* find_dxvk_device( const portal2_modules_t& modules ) noexcept;

}
