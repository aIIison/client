#pragma once

#include "client/client_dll.h"
#include "client/entity_list.h"
#include "engine/engine.h"
#include "engine/engine_client.h"
#include "engine/engine_server.h"
#include "engine/models.h"
#include "engine/render_view.h"
#include "engine/sound.h"
#include "engine/trace.h"
#include "materialsystem/material_system.h"
#include "module.h"
#include "tier1/convar.h"
#include "vstdlib/cvar.h"

#include <cstdint>

// only the device pointer is passed around here, so the type stays incomplete and engine/ needs neither the Windows
// SDK's nor DXVK-native's <d3d9.h>.
struct IDirect3DDevice9;

namespace p2sr {

	// how long a thread that waits for the game's modules sleeps between looks, and how long it waits in all.
	inline constexpr std::uint32_t module_poll_ms{ 50 };
	inline constexpr std::uint32_t module_give_up_ms{ 10 * 60 * 1000 };

	// the game's modules (its loaded .dll or .so files), as they were at the last refresh( ). a Module only refers to
	// one; it doesn't keep it loaded.
	struct portal2_modules_t {
		void refresh( ) noexcept;

		Module m_engine;
		Module m_input_system;
		Module m_client;
		Module m_server;
		Module m_material_system;
		Module m_shader_api;
		Module m_dxvk_d3d9;
		Module m_vulkan;
		Module m_vstdlib;
		Module m_tier0;
		Module m_core;
	};

	// the Source interfaces the client uses, looked up once at startup. the engine owns them; one that isn't there is
	// null.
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

		sdk::IVRenderView* render_view( ) const noexcept {
			return m_render_view;
		}

		sdk::IBaseClientDLL* base_client( ) const noexcept {
			return m_base_client;
		}

		sdk::IMaterialSystem* material_system( ) const noexcept {
			return m_material_system;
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
		sdk::IVRenderView*      m_render_view{ };
		sdk::IBaseClientDLL*    m_base_client{ };
		sdk::IMaterialSystem*   m_material_system{ };
		sdk::IVEngineServer*    m_engine_server{ };
		sdk::IVModelInfoClient* m_model_info{ };
		sdk::IClientEntityList* m_entity_list{ };
		sdk::IEngineSound*      m_engine_sound{ };
		sdk::IEngineTrace*      m_engine_trace{ };
	};

	// the D3D9 device the game's Vulkan shader API renders with; null when it isn't found.
	IDirect3DDevice9* find_dxvk_device( const portal2_modules_t& modules ) noexcept;

}
