#pragma once

#include "engine_signatures.h"
#include "interface.h"
#include "interfaces/vgui.h"
#include "game_state.h"
#include "tier1.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// SIGNONSTATE_FULL in the public SDK's const.h: the client has the
	// full game state and runs.
	inline constexpr int signon_state_full{ 6 };

	// the engine's CBaseClient, the server's side of a connected player: above 0,
	// the client still waits for a full update (docs/re/coop_spawn.md).
	struct CBaseClient {
		std::uint8_t m_unknown_000[ 0x204 ];
		std::int32_t m_nForceWaitForTick;
	};

	static_assert( offsetof( CBaseClient, m_nForceWaitForTick ) == 0x204, "CBaseClient ABI changed" );

	// the engine's CClientState, through GetBaseLocalClient. its fields differ
	// per OS, so their offsets are in engine_signatures_t.
	class CClientState final : public Interface {
	public:
		std::int32_t& command_ack( ) noexcept {
			return field< std::int32_t >( game::portal2_engine_signatures( ).client_state_command_ack );
		}

		std::int32_t last_command_ack( ) noexcept {
			return field< std::int32_t >( game::portal2_engine_signatures( ).client_state_last_command_ack );
		}

		std::int32_t m_nServerTick( ) noexcept {
			return field< std::int32_t >( game::portal2_engine_signatures( ).client_state_server_tick );
		}
	};

	// CEngine, only the time its Frame has added up since the last frame ran
	// (docs/re/fixes.md, frame_complete).
	struct CEngine {
		std::uint8_t m_unknown_00[ 0x18 ];
		float        m_accumulated_time;
	};

	static_assert( offsetof( CEngine, m_accumulated_time ) == 0x18, "CEngine ABI changed" );

	// INetChannelInfo: what a net channel measures of its connection
	// (docs/re/coop.md, "Connection quality"). the engine hands it
	// out, never through CreateInterface. no destructor in the interface, so
	// the slots are the same with GCC. a flow is the public SDK's
	// FLOW_OUTGOING (0) or FLOW_INCOMING (1); every average is the engine's
	// own, over its last packets.
	class INetChannelInfo final : public Interface {
	public:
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

		// INetChannel's: who takes the channel's messages. on the server, the
		// client the channel belongs to.
		CBaseClient* GetMsgHandler( ) {
			return call_virtual< CBaseClient* >( this,
			                                     game::portal2_engine_signatures( ).net_channel_get_msg_handler_slot );
		}
	};

	// VEngineClient015: screen size, client count, key bindings, level and
	// demo state, and console commands. Portal 2 has one slot more than the Alien Swarm SDK
	// between IsDrawingLoadingImage and GetLevelName, and one fewer again
	// before ExecuteClientCmd (docs/re/engine_events.md).
	class IVEngineClient final : public Interface {
	public:
		static constexpr const char* version{ "VEngineClient015" };
		static constexpr std::size_t get_screen_size_slot{ 5 };
		static constexpr std::size_t get_player_info_slot{ 8 };
		static constexpr std::size_t con_is_visible_slot{ 11 };
		static constexpr std::size_t get_local_player_slot{ 12 };
		static constexpr std::size_t get_view_angles_slot{ 18 };
		static constexpr std::size_t set_view_angles_slot{ 19 };
		static constexpr std::size_t world_to_screen_matrix_slot{ 37 };
		static constexpr std::size_t get_max_clients_slot{ 20 };
		static constexpr std::size_t key_binding_for_key_slot{ 22 };
		static constexpr std::size_t is_in_game_slot{ 25 };
		static constexpr std::size_t is_connected_slot{ 26 };
		static constexpr std::size_t is_drawing_loading_image_slot{ 27 };
		static constexpr std::size_t get_game_directory_slot{ 35 };
		static constexpr std::size_t get_level_name_short_slot{ 53 };
		static constexpr std::size_t get_net_channel_info_slot{ 74 };
		static constexpr std::size_t is_playing_demo_slot{ 78 };
		static constexpr std::size_t is_recording_demo_slot{ 79 };
		static constexpr std::size_t get_demo_playback_tick_slot{ 82 };
		static constexpr std::size_t is_paused_slot{ 86 };
		static constexpr std::size_t execute_client_cmd_slot{ 104 };
		static constexpr std::size_t client_cmd_unrestricted_slot{ 108 };
		static constexpr std::size_t active_split_screen_slot{ 127 };
		static constexpr std::size_t set_active_split_screen_slot{ 128 };
		static constexpr std::size_t is_split_screen_active_slot{ 132 };

		// Linux: the mouse's counts since the last read (docs/re/raw_mouse.md).
		static constexpr std::size_t get_mouse_delta_slot{ 161 };

		// the engine's ButtonCode_t count: Key_BindingForKey answers null for a
		// code at or past it (docs/re/engine_events.md).
		static constexpr int button_code_count{ 0x2a3 };

		bool Con_IsVisible( ) {
			return call_virtual< bool >( this, con_is_visible_slot );
		}

		// fills info (player_info_size bytes, docs/re/engine_events.md); false
		// for a player that isn't there.
		bool GetPlayerInfo( int player, void* info ) {
			return call_virtual< bool, int, void* >( this, get_player_info_slot, player, info );
		}

		// the main view's world-to-screen matrix (a VMatrix, 16 floats in rows).
		const float* WorldToScreenMatrix( ) {
			return call_virtual< const float* >( this, world_to_screen_matrix_slot );
		}

		int GetLocalPlayer( ) {
			return call_virtual< int >( this, get_local_player_slot );
		}

		// the active splitscreen slot's view angles (pitch, yaw, roll) into
		// three floats (docs/re/engine_events.md).
		void GetViewAngles( float* angles ) {
			call_virtual< void, float* >( this, get_view_angles_slot, angles );
		}

		// sets the active splitscreen slot's view angles, each normalised to
		// -180..180; NaNs are refused (docs/re/engine_events.md).
		void SetViewAngles( const float* angles ) {
			call_virtual< void, const float* >( this, set_view_angles_slot, angles );
		}

		bool IsInGame( ) {
			return call_virtual< bool >( this, is_in_game_slot );
		}

		bool IsConnected( ) {
			return call_virtual< bool >( this, is_connected_slot );
		}

		bool IsDrawingLoadingImage( ) {
			return call_virtual< bool >( this, is_drawing_loading_image_slot );
		}

		// the game folder the engine runs (com_gamedir: <Portal 2>/portal2, or
		// what -game named), where a relative demo name is recorded to
		// (docs/re/engine_events.md).
		const char* GetGameDirectory( ) {
			return call_virtual< const char* >( this, get_game_directory_slot );
		}

		// the map's file name without "maps/" and ".bsp"; empty when not connected.
		const char* GetLevelNameShort( ) {
			return call_virtual< const char* >( this, get_level_name_short_slot );
		}

		// the channel to the server; null while not connected. a host's own
		// is the loopback (docs/re/coop.md, "Connection quality").
		INetChannelInfo* GetNetChannelInfo( ) {
			return call_virtual< INetChannelInfo* >( this, get_net_channel_info_slot );
		}

		bool IsPlayingDemo( ) {
			return call_virtual< bool >( this, is_playing_demo_slot );
		}

		// the playing demo's tick, counted as its file counts them: the
		// engine's tick since playback started (docs/re/demo_playback.md,
		// "Starting a demo aligned").
		int GetDemoPlaybackTick( ) {
			return call_virtual< int >( this, get_demo_playback_tick_slot );
		}

		bool IsPaused( ) {
			return call_virtual< bool >( this, is_paused_slot );
		}

		bool IsSplitScreenActive( ) {
			return call_virtual< bool >( this, is_split_screen_active_slot );
		}

		void GetScreenSize( int& width, int& height ) {
			call_virtual< void, int&, int& >( this, get_screen_size_slot, width, height );
		}

		// the command bound to a key code (ButtonCode_t), the engine's own
		// string; null when nothing is bound.
		const char* Key_BindingForKey( int code ) {
			return call_virtual< const char*, int >( this, key_binding_for_key_slot, code );
		}

		int GetMaxClients( ) {
			return call_virtual< int >( this, get_max_clients_slot );
		}

		bool IsRecordingDemo( ) {
			return call_virtual< bool >( this, is_recording_demo_slot );
		}

		void ExecuteClientCmd( const char* command ) {
			call_virtual< void, const char* >( this, execute_client_cmd_slot, command );
		}

		// queues a command line for the engine's own point in the frame, as
		// if typed into the console (docs/re/test_mode.md).
		void ClientCmd_Unrestricted( const char* command ) {
			call_virtual< void, const char* >( this, client_cmd_unrestricted_slot, command );
		}

		int GetActiveSplitScreenPlayerSlot( ) {
			return call_virtual< int >( this, active_split_screen_slot );
		}

		// the engine acts for another split-screen player on this thread
		// (clamped to the players there are); returns the one before
		// (docs/re/engine_events.md).
		int SetActiveSplitScreenPlayerSlot( int slot ) {
			return call_virtual< int, int >( this, set_active_split_screen_slot, slot );
		}
	};

	class IMaterial;

	// VEngineModel016 owns model-instance transfers during ragdoll creation,
	// and the material every model drawn next is drawn with.
	class IVModelRender final : public Interface {
	public:
		static constexpr const char* version{ "VEngineModel016" };
		static constexpr std::size_t forced_material_override_slot{ 1 };
		static constexpr std::size_t change_instance_slot{ 7 };

		// every model drawn until it is called again with null is drawn in
		// material, whatever its own are; type 0 is the plain override. it
		// hands both to the studio renderer (docs/re/ghost.md).
		void ForcedMaterialOverride( IMaterial* material, int type ) {
			call_virtual< void, IMaterial*, int >( this, forced_material_override_slot, material, type );
		}

		Address ChangeInstanceAddress( ) const noexcept {
			return method( change_instance_slot );
		}

		void** ChangeInstanceSlot( ) noexcept {
			return method_slot( change_instance_slot );
		}
	};

	// VEngineVGui001 owns the final UI paint callback, the one SAR also hooks, the GameUI (the
	// stock menus) and the loading screen. GCC gives its virtual destructor two slots, so the slots
	// below are in engine_signatures_t (docs/re/frontend.md).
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

		// the GameUI is up (the game paused for it) until gameui_hide or Esc
		// hides it again.
		bool IsGameUIVisible( ) {
			return call_virtual< bool >( this, game::portal2_engine_signatures( ).engine_vgui_is_game_ui_visible_slot );
		}

		// the GameUI's activation, the first thing ShowConsole( ) does: it shows
		// the GameUI and has the game's UI pause a level (setpause nomsg),
		// then open its menu (docs/re/console.md).
		void ActivateGameUI( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).engine_vgui_activate_game_ui_slot );
		}

		// what gameui_hide runs: in a paused level it queues unpause, then
		// hides the GameUI (docs/re/frontend.md). toggleconsole calls it
		// right after HideConsole( ) when it closes the console.
		void HideGameUI( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).engine_vgui_hide_game_ui_slot );
		}

		// ShowConsole( ) activates the GameUI (which pauses a level) and then
		// the console panel; showconsole and toggleconsole run it.
		void** ShowConsoleSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_show_console_slot );
		}

		// toggleconsole asks IsConsoleVisible( ) first: true, it runs
		// HideConsole( ) and HideGameUI( ) (docs/re/console.md).
		void** HideConsoleSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_hide_console_slot );
		}

		void** IsConsoleVisibleSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_is_console_visible_slot );
		}

		// the loading screen's methods, which the engine calls on the main
		// thread for every load: OnLevelLoadingStarted( const char* level,
		// bool local_server ) from the start of the loading plaque,
		// OnLevelLoadingFinished( ) from its end, and UpdateProgressBar( int
		// stage ) as the load moves on.
		void** OnLevelLoadingStartedSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_load_started_slot );
		}

		void** OnLevelLoadingFinishedSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_load_finished_slot );
		}

		void** UpdateProgressBarSlot( ) noexcept {
			return method_slot( game::portal2_engine_signatures( ).engine_vgui_update_progress_slot );
		}
	};

	// GameConsole004 (client): the stock console panel. The engine's start-up -console path
	// activates it directly. Its slots are in engine_signatures_t too (docs/re/console.md).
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

	// VEngineServer022: the server side of the engine. the calls the coop
	// channel needs (docs/re/coop.md, "The detection channel") and the
	// guest's connection; no destructor in the interface, so the
	// slots are the same on both compilers.
	class IVEngineServer final : public Interface {
	public:
		static constexpr const char* version{ "VEngineServer022" };
		static constexpr std::size_t get_player_net_info_slot{ 21 };
		static constexpr std::size_t client_command_slot{ 39 };
		static constexpr std::size_t get_client_convar_value_slot{ 55 };
		static constexpr std::size_t is_paused_slot{ 81 };
		static constexpr std::size_t server_pause_slot{ 121 };

		// the server's channel to a client, by client index (1-based, the
		// player's entity index); null for one that isn't connected.
		INetChannelInfo* GetPlayerNetInfo( int client ) {
			return call_virtual< INetChannelInfo*, int >( this, get_player_net_info_slot, client );
		}

		// a client's userinfo setting as its last NET_SetConVar gave it, by
		// client index (1-based, the player's entity index); "" when unset.
		const char* GetClientConVarValue( int client, const char* name ) {
			return call_virtual< const char*, int, const char* >( this, get_client_convar_value_slot, client, name );
		}

		bool IsPaused( ) {
			return call_virtual< bool >( this, is_paused_slot );
		}

		// pauses or resumes the server; forced, whatever sv_pausable says.
		void ServerPause( bool pause, bool force ) {
			call_virtual< void, bool, bool >( this, server_pause_slot, pause, force );
		}

		// the gel of model's paintable surfaces that face normal (0.9 or
		// more along it) inside the ball of radius around position, one
		// paint power per texel (0 bounce, 2 speed, 3 portal, 4 none) into
		// colors, which it empties first and grows with the engine's
		// allocator (docs/re/paint.md). nothing without a paint map.
		void SphereTracePaintSurface( const void* model, const vector_t& position, const vector_t& normal, float radius,
		                              utl_vector_t< std::uint8_t >& colors ) {
			call_virtual< void, const void*, const vector_t&, const vector_t&, float, utl_vector_t< std::uint8_t >& >(
			    this, game::portal2_engine_signatures( ).engine_server_sphere_trace_paint_surface_slot, model, position,
			    normal, radius, colors );
		}

		// sends the client a console command line through its reliable
		// stream. a varargs member, so cdecl with this first on both
		// compilers; the line always goes through "%s".
		void ClientCommand( void* edict, const char* line ) {
			using function_t  = void( P2SR_CDECL* )( void*, void*, const char*, ... );
			const auto target = method( client_command_slot ).as< function_t >( );
			target( this, edict, "%s", line );
		}
	};

	// VModelInfoClient004: models by precache index. the interface has a
	// virtual destructor, so its slots are per compiler and live in
	// engine_signatures_t.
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
