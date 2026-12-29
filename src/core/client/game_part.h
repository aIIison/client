#pragma once

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "demo_from_map.h"
#include "display_adjustments.h"
#include "frame_metrics.h"
#include "hide_cm_popup.h"
#include "hide_stock_menu.h"
#include "latency/display_handover.h"
#include "latency_rows.h"
#include "map_from_challenge.h"
#include "noclip_guard.h"
#include "menu_cursor.h"
#include "mouse_message_count.h"
#include "render_hook.h"
#include "screen_lines.h"
#include "stability/plugin_block.h"

#include <cstdint>
#include <memory>
#include <string>

namespace p2sr {

	// the game: the render hook, the engine bridge, when the fixes go in and out, and the front-end trims.
	struct GamePart {
		explicit GamePart( Client* client ) : m_client( client ) {
		}

		// -- the install steps, in the order Client runs them --

		void install_latency_rows( );

		// the client's DXVK, before the engine loads the game's own.
		void install_bundled_dxvk( );

		// the client's Vulkan layer, in the loader's environment before the renderer starts.
		void install_vulkan_layer( );

		void install_plugin_block( );
		void install_display( );
		void install_bridge( game_state_t& state );
		void install_fixes( );
		void install_stock_menu( );
		void install_front_end( );

		// the first frame, with the engine up: the engine bridge's save redirect for the run saves goes in.
		void install_save_redirect( );
		void add_commands( );

		// what p2sr_ui_probe may do on a screen: the action asked for in a game test, else none.
		static const char* probe_action( const char* asked, bool test_mode ) noexcept;

		// -- the display --

		// the UI takes the window's input from the first frame on.
		void attach_input( const frame_event_t& event );

		// the display adjustments: their console part on the first frame, their device hooks once the render hook
		// draws.
		void attach_display( const frame_event_t& event );
		void stop_attaching_display( );
		void display_failed( const char* why );

		// they are on the device (display), or never will be (null).
		void display_known( DisplayHooks* display );

		// the game's client shuts down: what the client has on the device and in the game goes while both are still there.
		void game_quits( const client_shutdown_event_t& event );

		// every frame: the window's place, and a window's vsync through the Vulkan layer, from mat_vsync.
		void follow_window( const frame_event_t& event );

		// the Video page's NVIDIA Reflex and AMD Anti-Lag 2 rows, which show once the game's device says which
		// path it has.
		void choose_latency_path( ) noexcept;
		void follow_latency_rows( setting_id_t setting );
		void offer_latency_rows( const frame_event_t& event );

		// -- the fixes and the front end --

		// the first frame, once, on the game thread: the fixes go in, and what waited for them follows.
		void put_fixes_in( const frame_event_t& event );
		void offer_viewsnaps( );

		// a hook reports what it couldn't do; p2sr_status lists it.
		void popup_problem( const char* why );
		void map_command_failed( const char* why );
		void playdemo_failed( const char* why );
		bool may_noclip( );
		void noclip_guard_failed( const char* why );

		// whether the OS cursor should show.
		bool cursor_wanted( ) const;

		// p2sr_trace 0|1, served by the engine bridge: 1 records frame times, 0 writes them to
		// <user data>/logs/frame_metrics.csv.
		void trace( bool enabled );
		void print_trace_summary( ) const;

		// -- what the other parts read --

		// a game cvar's value; false when it isn't found.
		bool variable_value( const char* name, float& value ) const;

		// a cvar's text as the engine keeps it; false for none.
		bool variable_text( const char* name, std::string& text ) const;

		Client* m_client{ };

		// Video > NVIDIA Reflex and AMD Anti-Lag 2. their lists are read live by the settings screen.
		LatencyRows        m_latency_rows;
		bool               m_latency_offered{ };
		std::uint32_t      m_latency_frames{ };
		const sdk::ConVar* m_mat_vsync{ };  // follow_window's, once the engine has it

		// the display adjustments are mat_monitorgamma, mat_viewportscale and p2sr_intensity under Vulkan; their
		// passes run from the render hook's Present.
		RenderHook                     m_render;
		DisplayAdjustments             m_display;
		EngineBridge                   m_engine;
		std::unique_ptr< ScreenLines > m_screen_lines;  // world drawing's lines, engine to UI

		// says when the components that work with the display adjustments go in (stage_t::display), and hands those over.
		DisplayHandover m_display_handover;

		// p2sr_trace.
		std::unique_ptr< FrameMetrics > m_frame_metrics;   // the frame trace
		os::MouseMessageCount           m_mouse_messages;  // counts into the frame trace while it runs

		// the front-end trims.
		HideStockMenu    m_hide_stock_menu;
		MenuCursor       m_menu_cursor;
		HideCmPopup      m_hide_cm_popup;       // the game's own challenge mode stats popups
		MapFromChallenge m_map_from_challenge;  // a `map` typed or scripted in challenge mode leaves the map first
		DemoFromMap      m_demo_from_map;       // and a `playdemo` on any map
		NoclipGuard      m_noclip_guard;        // the game's own noclip, refused in Run mode

		// other server plugins (addons/*.vdf), kept out from the engine's start; what it kept out is told once the
		// game is up.
		PluginBlock m_plugin_block;
	};

	// a callback that calls the game's part: game_callback< &GamePart::m_render, &RenderHook::set_load_presents >.
	template < auto... path >
	inline constexpr auto game_callback = member_callback< &Client::game, path... >;

}
