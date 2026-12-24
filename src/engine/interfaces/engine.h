#pragma once

#include "engine/engine_client.h"
#include "engine_signatures.h"
#include "function.h"
#include "game_modules.h"
#include "game_state.h"
#include "interface.h"
#include "interfaces/vgui.h"
#include "linux_build.h"
#include "tier1.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// SIGNONSTATE_FULL in the public SDK's const.h: the client has the full game state and runs.
	inline constexpr int signon_state_full{ 6 };

	// the engine's CBaseClient, the server's side of a connected player: above 0,
	// the client still waits for a full update (docs/re/coop_spawn.md).
	struct CBaseClient {
		std::uint8_t m_unknown_000[ 0x204 ];
		std::int32_t m_nForceWaitForTick;
	};

	static_assert( offsetof( CBaseClient, m_nForceWaitForTick ) == 0x204, "CBaseClient ABI changed" );

	// the engine's side of this client's connection (docs/re/coop_spawn.md).
	class CClientState final : public Interface {
	public:
		// how far into it its fields are.
		static constexpr std::int32_t command_ack_offset{ os::linux_build ? 0x49f0 : 0x4a0c };
		static constexpr std::int32_t last_command_ack_offset{ os::linux_build ? 0x49e8 : 0x4a04 };
		static constexpr std::int32_t server_tick_offset{ os::linux_build ? 0xb8 : 0xc4 };

		// the newest of the player's commands that the server has acknowledged.
		std::int32_t& command_ack( ) noexcept {
			return field< std::int32_t >( command_ack_offset );
		}

		// the same as of the snapshot before.
		std::int32_t last_command_ack( ) noexcept {
			return field< std::int32_t >( last_command_ack_offset );
		}

		std::int32_t m_nServerTick( ) noexcept {
			return field< std::int32_t >( server_tick_offset );
		}
	};

	// gives it, as CL_PreprocessEntities calls it. that reads the three fields right after: [1: ] is the offset of
	// command_ack, [2: ] of last_command_ack and [3: ] of m_nServerTick. which register holds the prediction differs
	// between builds.
	inline Function< Free< CClientState*( ) > > GetBaseLocalClient{
	    engine,
	    "[E8 ? ? ? ?] 8D B0 [1: ? ? ? ?] E8 ? ? ? ? 8B 36 2B B0 [2: ? ? ? ?] E8 ? ? ? ? 8B B8 [3: ? ? ? ?] E8 ? ? ? ? "
	    "2B B8 ? ? ? ? 8B ? ? ? ? ? 8B ? 57 E8",
	    on_linux(
	        "[E8 ? ? ? ?] 8B 98 [1: ? ? ? ?] E8 ? ? ? ? 2B 98 [2: ? ? ? ?] E8 ? ? ? ? 8B B0 [3: ? ? ? ?] E8 ? ? ? "
	        "? 8B 3D ? ? ? ? 2B B0 ? ? ? ? 8B 07 8B 68 14" ) };

	// CEngine, but only the times its Frame keeps (docs/re/latency.md), on Plat_FloatTime's clock. GCC puts a double
	// at a multiple of four bytes, MSVC at one of eight.
	struct CEngine {
		std::uint8_t m_unknown_00[ 0x10 ];
		double       m_current_time;
		float        m_accumulated_time;  // the real time since the last frame ran
		double       m_previous_time;     // when Frame last added to it
	};

	static_assert( offsetof( CEngine, m_current_time ) == 0x10, "CEngine ABI changed" );
	static_assert( offsetof( CEngine, m_accumulated_time ) == 0x18, "CEngine ABI changed" );
	static_assert( offsetof( CEngine, m_previous_time ) == ( os::linux_build ? 0x1c : 0x20 ), "CEngine ABI changed" );

	// INetChannelInfo: what a net channel measures of its connection (docs/re/coop.md, "Connection quality"). the
	// engine hands it out, never through CreateInterface. it has no destructor, so GCC's slots are the same. every
	// average is the engine's own, over its last packets.
	class INetChannelInfo final : public Interface {
	public:
		// the public SDK's FLOW_OUTGOING and FLOW_INCOMING.
		static constexpr int         flow_outgoing{ 0 };
		static constexpr int         flow_incoming{ 1 };
		static constexpr std::size_t get_avg_latency_slot{ 10 };
		static constexpr std::size_t get_avg_loss_slot{ 11 };
		static constexpr std::size_t get_avg_choke_slot{ 12 };

		// seconds from a packet going out to its answer: net_graph's ping.
		float GetAvgLatency( int flow ) {
			return call_virtual< float, int >( this, get_avg_latency_slot, flow );
		}

		// the share of packets lost, 0 to 1.
		float GetAvgLoss( int flow ) {
			return call_virtual< float, int >( this, get_avg_loss_slot, flow );
		}

		// the share of packets the sender held back (choked), 0 to 1.
		float GetAvgChoke( int flow ) {
			return call_virtual< float, int >( this, get_avg_choke_slot, flow );
		}

		// INetChannel's own: who takes the channel's messages. on the server, that is the client the channel
		// belongs to.
		CBaseClient* GetMsgHandler( ) {
			return call_virtual< CBaseClient* >( this,
			                                     game::portal2_engine_signatures( ).net_channel_get_msg_handler_slot );
		}
	};

	class IClientRenderable;
	class IMaterial;

	// VEngineModel016: passes a model's instance on when a ragdoll takes its place, and sets the material every
	// model drawn next is drawn with.
	class IVModelRender final : public Interface {
	public:
		static constexpr const char* version{ "VEngineModel016" };

		union {
			// every model is drawn in material, whatever its own are, until this is called again with null. type 0 is
			// the plain override. it hands both to the studio renderer (docs/re/ghost.md).
			Virtual< void( IMaterial* material, int type ), 1 > ForcedMaterialOverride;

			// gives a model's instance to another renderable. false when it couldn't.
			Virtual< bool( std::uint16_t handle, IClientRenderable* renderable ), 7 > ChangeInstance;
		};
	};
	static_assert( sizeof( IVModelRender ) == 1, "nothing may stand before a Virtual" );

	// VEngineVGui001: the last UI paint of a frame, which SAR hooks too, the GameUI (the stock menus) and the
	// loading screen. GCC gives its virtual destructor two slots, so the slots below are in engine_signatures_t
	// (docs/re/frontend.md).
	class IEngineVGui final : public Interface {
	public:
		static constexpr const char* version{ "VEngineVGui001" };
		static constexpr std::size_t paint_slot{ 14 };

		// the public SDK's VGuiPanel_t: the panel every other one is below.
		static constexpr int panel_root{ 0 };

		VPANEL GetPanel( int type ) {
			return call_virtual< VPANEL, int >( this, game::portal2_engine_signatures( ).engine_vgui_get_panel_slot,
			                                    type );
		}

		// the GameUI is up, with the game paused for it, until gameui_hide or Esc hides it again.
		bool IsGameUIVisible( ) {
			return call_virtual< bool >( this, game::portal2_engine_signatures( ).engine_vgui_is_game_ui_visible_slot );
		}

		// shows the GameUI and has the game's UI pause a level (setpause nomsg), then open its menu. it is the
		// first thing ShowConsole( ) does (docs/re/console.md).
		void ActivateGameUI( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).engine_vgui_activate_game_ui_slot );
		}

		// what gameui_hide runs: in a paused level it queues unpause, then hides the GameUI
		// (docs/re/frontend.md). toggleconsole calls it right after HideConsole( ) when it closes the console.
		void HideGameUI( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).engine_vgui_hide_game_ui_slot );
		}

		// ShowConsole( ) activates the GameUI, which pauses a level, and then the console panel. showconsole
		// and toggleconsole run it.
		void** ShowConsoleSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_show_console_slot );
		}

		// toggleconsole asks IsConsoleVisible( ) first; when it is true, it runs HideConsole( ) and HideGameUI(
		// ) (docs/re/console.md).
		void** HideConsoleSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_hide_console_slot );
		}

		void** IsConsoleVisibleSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_is_console_visible_slot );
		}

		// the loading screen's methods, which the engine calls on the main thread for every load.
		//
		// OnLevelLoadingStarted( const char* level, bool local_server ), from the start of the loading plaque.
		void** OnLevelLoadingStartedSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_load_started_slot );
		}

		// OnLevelLoadingFinished( ), from the plaque's end.
		void** OnLevelLoadingFinishedSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_load_finished_slot );
		}

		// UpdateProgressBar( int stage ), as the load moves on.
		void** UpdateProgressBarSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_update_progress_slot );
		}
	};

	// GameConsole004 (client): the stock console panel. the engine's start-up path for -console activates it
	// directly. its slots are in engine_signatures_t too (docs/re/console.md).
	class IGameConsole final : public Interface {
	public:
		static constexpr const char* version{ "GameConsole004" };

		void** ActivateSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).game_console_activate_slot );
		}

		void Hide( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).game_console_hide_slot );
		}

		bool IsConsoleVisible( ) {
			return call_virtual< bool >( this, game::portal2_engine_signatures( ).game_console_is_visible_slot );
		}
	};

	// VEngineServer022: the server side of the engine, the calls the coop channel needs (docs/re/coop.md, "The
	// detection channel") and the guest's connection. it has no destructor, so the slots are the same on both
	// compilers.
	class IVEngineServer final : public Interface {
	public:
		static constexpr const char* version{ "VEngineServer022" };
		static constexpr std::size_t get_player_net_info_slot{ 21 };
		static constexpr std::size_t client_command_slot{ 39 };
		static constexpr std::size_t get_client_convar_value_slot{ 55 };
		static constexpr std::size_t is_paused_slot{ 81 };
		static constexpr std::size_t server_pause_slot{ 121 };

		// the server's channel to a client, by client index (1-based, the player's entity index). null for one
		// that isn't connected.
		INetChannelInfo* GetPlayerNetInfo( int client ) {
			return call_virtual< INetChannelInfo*, int >( this, get_player_net_info_slot, client );
		}

		// a client's userinfo setting as its last NET_SetConVar gave it, by client index (1-based, the player's
		// entity index). "" when unset.
		const char* GetClientConVarValue( int client, const char* name ) {
			return call_virtual< const char*, int, const char* >( this, get_client_convar_value_slot, client, name );
		}

		bool IsPaused( ) {
			return call_virtual< bool >( this, is_paused_slot );
		}

		// pauses or resumes the server; with force, whatever sv_pausable says.
		void ServerPause( bool pause, bool force ) {
			call_virtual< void, bool, bool >( this, server_pause_slot, pause, force );
		}

		// reads the gel on model's paintable surfaces inside the ball around position, where they face normal, one
		// paint power per texel into colors: 0 bounce, 2 speed, 3 portal, 4 none. colors is emptied first and grows
		// with the engine's allocator; a map without a paint map gives nothing (docs/re/paint.md).
		void SphereTracePaintSurface( const void* model, const vector_t& position, const vector_t& normal, float radius,
		                              CUtlVector< std::uint8_t >& colors ) {
			call_virtual< void, const void*, const vector_t&, const vector_t&, float, CUtlVector< std::uint8_t >& >(
			    this, game::portal2_engine_signatures( ).engine_server_sphere_trace_paint_surface_slot, model, position,
			    normal, radius, colors );
		}

		// sends the client a console command line through its reliable stream. a varargs member, so it is cdecl
		// with this first on both compilers, and the line always goes through "%s".
		void ClientCommand( void* edict, const char* line ) {
			using function_t  = void( P2SR_CDECL* )( void*, void*, const char*, ... );
			const auto target = method( client_command_slot ).as< function_t >( );
			target( this, edict, "%s", line );
		}
	};

	// VModelInfoClient004: models by precache index. the interface has a virtual destructor, so its slots are
	// per compiler and live in engine_signatures_t.
	class IVModelInfoClient final : public Interface {
	public:
		static constexpr const char* version{ "VModelInfoClient004" };

		// the slot before GetModelIndex (docs/re/ghost.md).
		const void* GetModel( int index ) {
			return call_virtual< const void*, int >(
			    this, game::portal2_engine_signatures( ).model_info_get_model_index_slot - 1, index );
		}

		// 0 or less for a model the map didn't precache.
		int GetModelIndex( const char* name ) {
			return call_virtual< int, const char* >(
			    this, game::portal2_engine_signatures( ).model_info_get_model_index_slot, name );
		}

		// the model's file name, models/... .mdl.
		const char* GetModelName( const void* model ) {
			return call_virtual< const char*, const void* >(
			    this, game::portal2_engine_signatures( ).model_info_get_model_name_slot, model );
		}
	};

}
