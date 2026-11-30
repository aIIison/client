#pragma once

#include "interface.h"

namespace p2sr::sdk {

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
		static constexpr std::size_t world_to_screen_matrix_slot{ 37 };
		static constexpr std::size_t get_max_clients_slot{ 20 };
		static constexpr std::size_t key_binding_for_key_slot{ 22 };
		static constexpr std::size_t is_in_game_slot{ 25 };
		static constexpr std::size_t is_connected_slot{ 26 };
		static constexpr std::size_t is_drawing_loading_image_slot{ 27 };
		static constexpr std::size_t get_level_name_short_slot{ 53 };
		static constexpr std::size_t is_playing_demo_slot{ 78 };
		static constexpr std::size_t is_recording_demo_slot{ 79 };
		static constexpr std::size_t is_paused_slot{ 86 };
		static constexpr std::size_t execute_client_cmd_slot{ 104 };
		static constexpr std::size_t client_cmd_unrestricted_slot{ 108 };
		static constexpr std::size_t active_split_screen_slot{ 127 };
		static constexpr std::size_t is_split_screen_active_slot{ 132 };
		// the engine's ButtonCode_t count: Key_BindingForKey answers null for a
		// code at or past it (docs/re/engine_events.md).
		static constexpr int button_code_count{ 0x2a3 };

		bool Con_IsVisible( ) {
			using function_t = bool( P2SR_THISCALL* )( void* );
			return invoke< con_is_visible_slot, function_t >( );
		}

		// fills info (player_info_size bytes, docs/re/engine_events.md); false
		// for a player that isn't there.
		bool GetPlayerInfo( int player, void* info ) {
			using function_t = bool( P2SR_THISCALL* )( void*, int, void* );
			return invoke< get_player_info_slot, function_t >( player, info );
		}

		// the main view's world-to-screen matrix (a VMatrix, 16 floats in rows).
		const float* WorldToScreenMatrix( ) {
			using function_t = const float*(P2SR_THISCALL*)( void* );
			return invoke< world_to_screen_matrix_slot, function_t >( );
		}

		int GetLocalPlayer( ) {
			using function_t = int( P2SR_THISCALL* )( void* );
			return invoke< get_local_player_slot, function_t >( );
		}

		bool IsInGame( ) {
			using function_t = bool( P2SR_THISCALL* )( void* );
			return invoke< is_in_game_slot, function_t >( );
		}

		bool IsConnected( ) {
			using function_t = bool( P2SR_THISCALL* )( void* );
			return invoke< is_connected_slot, function_t >( );
		}

		bool IsDrawingLoadingImage( ) {
			using function_t = bool( P2SR_THISCALL* )( void* );
			return invoke< is_drawing_loading_image_slot, function_t >( );
		}

		// the map's file name without "maps/" and ".bsp"; empty when not connected.
		const char* GetLevelNameShort( ) {
			using function_t = const char*(P2SR_THISCALL*)( void* );
			return invoke< get_level_name_short_slot, function_t >( );
		}

		bool IsPlayingDemo( ) {
			using function_t = bool( P2SR_THISCALL* )( void* );
			return invoke< is_playing_demo_slot, function_t >( );
		}

		bool IsPaused( ) {
			using function_t = bool( P2SR_THISCALL* )( void* );
			return invoke< is_paused_slot, function_t >( );
		}

		bool IsSplitScreenActive( ) {
			using function_t = bool( P2SR_THISCALL* )( void* );
			return invoke< is_split_screen_active_slot, function_t >( );
		}

		void GetScreenSize( int& width, int& height ) {
			using function_t = void( P2SR_THISCALL* )( void*, int&, int& );
			invoke< get_screen_size_slot, function_t >( width, height );
		}

		// the command bound to a key code (ButtonCode_t), the engine's own
		// string; null when nothing is bound.
		const char* Key_BindingForKey( int code ) {
			using function_t = const char*(P2SR_THISCALL*)( void*, int );
			return invoke< key_binding_for_key_slot, function_t >( code );
		}

		int GetMaxClients( ) {
			using function_t = int( P2SR_THISCALL* )( void* );
			return invoke< get_max_clients_slot, function_t >( );
		}

		bool IsRecordingDemo( ) {
			using function_t = bool( P2SR_THISCALL* )( void* );
			return invoke< is_recording_demo_slot, function_t >( );
		}

		void ExecuteClientCmd( const char* command ) {
			using function_t = void( P2SR_THISCALL* )( void*, const char* );
			invoke< execute_client_cmd_slot, function_t >( command );
		}

		// queues a command line for the engine's own point in the frame, as
		// if typed into the console (docs/re/test_mode.md).
		void ClientCmd_Unrestricted( const char* command ) {
			using function_t = void( P2SR_THISCALL* )( void*, const char* );
			invoke< client_cmd_unrestricted_slot, function_t >( command );
		}

		int GetActiveSplitScreenPlayerSlot( ) {
			using function_t = int( P2SR_THISCALL* )( void* );
			return invoke< active_split_screen_slot, function_t >( );
		}

		Address GetScreenSizeAddress( ) const noexcept {
			return method( get_screen_size_slot );
		}

		Address GetMaxClientsAddress( ) const noexcept {
			return method( get_max_clients_slot );
		}
	};

	// VEngineModel016 owns model-instance transfers during ragdoll creation.
	class IVModelRender final : public Interface {
	public:
		static constexpr const char* version{ "VEngineModel016" };
		static constexpr std::size_t change_instance_slot{ 7 };

		Address ChangeInstanceAddress( ) const noexcept {
			return method( change_instance_slot );
		}

		void** ChangeInstanceSlot( ) noexcept {
			return method_slot( change_instance_slot );
		}
	};

	// VEngineVGui001 owns the final UI paint callback, the one SAR also hooks.
	class IEngineVGui final : public Interface {
	public:
		static constexpr const char* version{ "VEngineVGui001" };
		static constexpr std::size_t paint_slot{ 14 };

		Address PaintAddress( ) const noexcept {
			return method( paint_slot );
		}

		void** PaintSlot( ) noexcept {
			return method_slot( paint_slot );
		}
	};

	// VEngineServer022: the server side of the engine. the two calls the
	// coop channel needs (docs/re/coop.md, "The detection channel"); no
	// destructor in the interface, so the slots are the same on both
	// compilers.
	class IVEngineServer final : public Interface {
	public:
		static constexpr const char* version{ "VEngineServer022" };
		static constexpr std::size_t client_command_slot{ 39 };
		static constexpr std::size_t get_client_convar_value_slot{ 55 };

		// a client's userinfo setting as its last NET_SetConVar gave it, by
		// client index (1-based, the player's entity index); "" when unset.
		const char* GetClientConVarValue( int client, const char* name ) {
			using function_t = const char*(P2SR_THISCALL*)( void*, int, const char* );
			return invoke< get_client_convar_value_slot, function_t >( client, name );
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
	// virtual destructor, so GetModelIndex's slot is per compiler and lives
	// in engine_signatures_t (model_info_get_model_index_slot).
	class IVModelInfoClient final : public Interface {
	public:
		static constexpr const char* version{ "VModelInfoClient004" };
	};

}
