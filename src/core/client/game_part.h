#pragma once

#include "bridge/engine_bridge.h"
#include "client.h"
#include "display_adjustments.h"
#include "fixes.h"
#include "frame_metrics.h"
#include "hide_cm_popup.h"
#include "hide_stock_menu.h"
#include "latency_rows.h"
#include "map_from_challenge.h"
#include "menu_cursor.h"
#include "mouse_message_count.h"
#include "render_hook.h"
#include "screen_lines.h"
#include "stability/plugin_block.h"

#include <cstdint>
#include <memory>
#include <string>

namespace p2sr {

	// the game: the render hook, the engine bridge, the performance fixes and the front-end trims.
	struct GamePart {
		explicit GamePart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_latency_rows( );
		// the newer DXVK from the client folder, before the engine loads the game's own.
		void install_bundled_dxvk( );
		// the client's Vulkan layer, in the loader's environment before the renderer starts.
		void install_vulkan_layer( );
		void install_plugin_block( );
		void install_display( );
		void install_bridge( game_state_t& state );
		void install_fixes( );
		void install_stock_menu( );
		void install_front_end( );

		// the first frame, with the engine up: the engine bridge's save
		// redirect for the run saves goes in.
		void install_save_redirect( );
		void add_commands( );

		// the display adjustments: their console part on the first frame, their
		// device hooks once the render hook draws; out at the game's client
		// shutdown, while its modules are loaded.
		static void attach_display( void* client, const frame_event_t& event );
		static void attach_input( void* client, const frame_event_t& event );
		static void remove_display( void* client, const client_shutdown_event_t& event );

		// a window's vsync through the Vulkan layer, from mat_vsync every frame.
		static void follow_window_vsync( void* client, const frame_event_t& event );

		// the Video page's NVIDIA Reflex and AMD Anti-Lag 2 rows, which show
		// once the game's device says which path it has.
		void        choose_latency_path( ) noexcept;
		static void follow_latency_rows( void* client, setting_id_t setting );
		static void offer_latency_rows( void* client, const frame_event_t& event );

		// the performance fixes installed on the game thread, and
		// p2sr_performance's switch of their rows.
		void fixes_installed( );
		void set_performance( const feature_values_t& values );

		// p2sr_trace 0|1, served by the engine bridge: 1 records frame times, 0
		// writes them to <user data>/logs/frame_metrics.csv.
		void trace( bool enabled );

		// a game cvar's value; false when it isn't found.
		bool variable_value( const char* name, float& value ) const;
		// a cvar's text as the engine keeps it; false for none.
		bool variable_text( const char* name, std::string& text ) const;

		Client* m_client{ };

		// Video > NVIDIA Reflex and AMD Anti-Lag 2. their lists are read live by the settings screen.
		LatencyRows      m_latency_rows;
		bool             m_latency_offered{ };
		std::uint32_t    m_latency_frames{ };
		const con_var_t* m_mat_vsync{ };  // follow_window_vsync's, once the engine has it

		RenderHook m_render;
		// mat_monitorgamma, mat_viewportscale and r_intensity under Vulkan;
		// its passes run from the render hook's Present.
		DisplayAdjustments             m_display;
		EngineBridge                   m_engine;
		std::unique_ptr< ScreenLines > m_screen_lines;  // world drawing's lines, engine to UI
		Fixes                          m_fixes;

		std::unique_ptr< FrameMetrics > m_frame_metrics;   // the frame trace
		MouseMessageCount               m_mouse_messages;  // counts into the frame trace while it runs

		HideStockMenu m_hide_stock_menu;
		MenuCursor    m_menu_cursor;
		HideCmPopup   m_hide_cm_popup;  // the game's own challenge mode stats popups
		// a `map` typed or scripted in challenge mode leaves the map first.
		MapFromChallenge m_map_from_challenge;
		// other server plugins (addons/*.vdf), kept out from the engine's
		// start; what it kept out is told once the game is up.
		PluginBlock m_plugin_block;
	};

}
