#pragma once

#include "abi.h"
#include "visuals/angle_decay.h"
#include "console_commands.h"
#include "coop/coop_spawn.h"
#include "visuals/crosshair_scale.h"
#include "latency/display_handover.h"
#include "stability/entity_serials.h"
#include "events.h"
#include "feature_table.h"
#include "fps/flashlight_buckets.h"
#include "latency/frame_limiter.h"
#include "frame_metrics.h"
#include "fps/frametime_uncap.h"
#include "fps/heavy_entities.h"
#include "visuals/help_text.h"
#include "coop/hide_coop_score.h"
#include "visuals/splitscreen_fullscreen.h"
#include "coop/hide_sar_chat.h"
#include "visuals/hold_fov.h"
#include "load_hooks.h"
#include "loading/load_screen_delays.h"
#include "loading/load_trace.h"
#include "loading/load_uncap.h"
#include "fps/material_cache_flush.h"
#include "latency/no_focus_sleep.h"
#include "fps/occlusion_skip.h"
#include "fps/partner_view.h"
#include "portal2_context.h"
#include "fps/projected_shadow_cache.h"
#include "fps/queued_frames.h"
#include "raw_mouse.h"
#include "sdk.h"
#include "fps/shadow_depth_reuse.h"
#include "stability/steam_logon.h"
#include "visuals/stock_crosshair_dots.h"
#include "visuals/stock_cm_timer.h"
#include "stability/ugc_download_guard.h"
#include "fps/vgui_screen_shadow_skip.h"
#include "visuals/viewmodel_restore.h"
#include "visuals/viewmodel_shadow.h"
#include "visuals/viewmodel_sway.h"
#include "assets/mixgroup_mute.h"
#include "fps/xinput_throttle.h"

#include <cstddef>
#include <memory>
#include <string>

namespace p2sr {
	class Client;

	// a row of the performance group: what p2sr_performance switches.
	inline bool performance_row( std::size_t index ) noexcept {
		return feature_table[ index ].m_group == feature_group_t::performance;
	}

	// a row Fixes owns and Fixes::apply reads: every performance row, and
	// hold_fov (#210), hold_viewmodel_fov (#248), hide_coop_score and
	// hide_sar_chat (#335), ugc_download_guard (#193, #382),
	// stock_cm_timer (#492), the viewmodel rows (#546) and
	// SourceAutoRecord's server fixes (#547), no_focus_sleep (#563),
	// frametime_uncap (#579), coop_spawn_fix (#624) and
	// ss_fullscreen_active (#772), crosshair_pixels (#773), dialogue_mute (#1060), the angle decay rows (#1285), fixes
	// that aren't about performance, so p2sr_performance leaves them alone.
	inline bool fixes_row( std::size_t index ) noexcept {
		return performance_row( index ) || index == static_cast< std::size_t >( feature_t::hold_fov ) ||
		       index == static_cast< std::size_t >( feature_t::hold_viewmodel_fov ) || index == static_cast< std::size_t >( feature_t::hide_coop_score ) ||
		       index == static_cast< std::size_t >( feature_t::hide_sar_chat ) || index == static_cast< std::size_t >( feature_t::ugc_download_guard ) ||
		       index == static_cast< std::size_t >( feature_t::stock_cm_timer ) || index == static_cast< std::size_t >( feature_t::no_weapon_sway ) ||
		       index == static_cast< std::size_t >( feature_t::no_viewmodel_shadow ) || index == static_cast< std::size_t >( feature_t::fix_viewmodel ) ||
		       index == static_cast< std::size_t >( feature_t::send_heavy_entities ) || index == static_cast< std::size_t >( feature_t::keep_steam_logon ) ||
		       index == static_cast< std::size_t >( feature_t::prevent_ehm ) || index == static_cast< std::size_t >( feature_t::custom_ehm ) ||
		       index == static_cast< std::size_t >( feature_t::no_focus_sleep ) || index == static_cast< std::size_t >( feature_t::frametime_uncap ) ||
		       index == static_cast< std::size_t >( feature_t::coop_spawn_fix ) || index == static_cast< std::size_t >( feature_t::ss_fullscreen_active ) ||
		       index == static_cast< std::size_t >( feature_t::crosshair_pixels ) || index == static_cast< std::size_t >( feature_t::dialogue_mute ) ||
		       index == static_cast< std::size_t >( feature_t::no_minor_angle_decay ) || index == static_cast< std::size_t >( feature_t::no_small_angle_decay );
	}

	// p2boost's performance fixes, owned together the way p2boost's Plugin
	// owns them: install, remove, the enabled state of every performance row,
	// and the render caches a new map leaves stale.
	//
	// p2boost installs from its server plugin's Load. the client's core loads
	// before the engine, so start( ) only listens for the first frame event;
	// that call, on the game thread, refreshes the modules, connects the
	// interfaces and installs every fix (install_game_thread). each fix fails
	// closed: what didn't install stays unavailable and its reason is listed.
	// p2boost's plugin callbacks map to events (fixes.cpp, on_* below).
	class Fixes {
	public:
		// room for every fix's reason: on an OS where most aren't ported
		// yet, each still says why.
		static constexpr std::size_t max_problems{ 40 };

		using installed_fn_t       = void ( * )( Client& client );
		using set_performance_fn_t = void ( * )( Client& client, const feature_values_t& values );
		using display_handed_fn_t  = void ( * )( Client& client, const char* problem );
		using development_fn_t     = bool ( * )( Client& client, const char* command );

		// what the client lends the fixes; every call is on the game thread.
		struct host_t {
			Client*              m_client;           // its rows, which p2sr_performance reads and sets
			installed_fn_t       m_installed;        // after install_game_thread, to read available( )
			set_performance_fn_t m_set_performance;  // every performance row to values at once (p2sr_performance)
			FrameMetrics*        m_metrics;          // the client's frame trace (p2sr_trace); the shadow cache adds its work. may be null
			LoadHooks*           m_load_hooks;       // the engine's load calls (frontend/load_hooks.h): whether a load runs. may be null
			display_handed_fn_t  m_display_handed;   // after a hand-over later than install_game_thread, to read available( ) again; problem says why partner_view_fps stays off, or null
			development_fn_t     m_development;      // asked before p2sr_coop_spawn_test turns on (#978); false refuses it. may be null
		};

		~Fixes( );
		Fixes( )                         = default;
		Fixes( const Fixes& )            = delete;
		Fixes& operator=( const Fixes& ) = delete;

		// listen for the first frame. events belong to the client and outlive
		// the fixes. false when this OS has no fix signatures.
		bool start( Events& events, const host_t& host );

		// removes every fix and command; safe to call twice. the game's own
		// client shutdown already does this while its modules are loaded.
		void remove( );

		// install_game_thread ran.
		bool installed( ) const noexcept {
			return m_installed;
		}

		// the row's fix installed on this build.
		bool available( feature_t which ) const noexcept;

		// switch every fix to its row: values holds each active row's value
		// and 0 for every inactive one (Client::apply_enabled_state).
		void apply( const feature_values_t& values ) noexcept;

		// the display adjustments' hooks (platform/display_hooks.h), which
		// partner_view_fps's picture reuse and the depth reuse's Reset drop
		// need: display once they attached to the device, null when they
		// never will. they reach the fixes when both are in (DisplayHandover);
		// a hand-over after install_game_thread tells the host.
		void attach_display( DisplayHooks* display );

		// the display adjustments come out before the fixes at quit: the
		// fixes give their hooks back first, as p2boost's Plugin::Unload does.
		void release_display( );

		// caches whose contents a new map can leave stale.
		void invalidate_render_caches( ) noexcept;

		// a savestate is about to run (#619): the multicore rendering fix
		// leaves mat_queue_mode alone until it did.
		void hold_render_threading( bool hold ) noexcept {
			m_hold_render_threading = hold;
		}

		// what one fix has done so far, for p2sr_feature; empty when nothing.
		void describe( feature_t which, char* out, std::size_t size ) const;

		// p2sr_performance and the settings' switch for every performance
		// row: off remembers each row's value and switches them off, on
		// brings back what off remembered (else the defaults). only once
		// installed( ).
		void set_performance( bool on );

		// a performance row was set by hand (p2sr_feature): p2sr_performance 1
		// brings back the defaults, not what p2sr_performance 0 remembered.
		void forget_saved_performance( ) noexcept {
			m_performance_off = false;
		}

		// what the presenting thread reports to Low latency's pacing (#1168);
		// the client hands it to the render hook.
		present_timing_t& present_timing( ) noexcept {
			return m_frame_limiter.present_timing( );
		}

		// the coop spawn fix, which the client links to the coop link (#624).
		CoopSpawn& coop_spawn( ) noexcept {
			return m_coop_spawn;
		}

		// the raw mouse read, whose count divider viewsnaps set (docs/viewsnaps-plan.md).
		RawMouse& raw_mouse( ) noexcept {
			return m_raw_mouse;
		}

		const RawMouse& raw_mouse( ) const noexcept {
			return m_raw_mouse;
		}

		// the stock crosshair's parts a custom one (#774) draws in place of:
		// its dots while a custom crosshair is on, its portal brackets while
		// a custom quickhud is; and the window height crosshair_pixels'
		// pixels are of (Scale with resolution, #1484; 0: screen pixels).
		void stock_crosshair( bool hide_dots, bool hide_brackets, int reference_height );

		// install failures, fixed strings, for p2sr_status.
		std::size_t problem_count( ) const noexcept {
			return m_problem_count;
		}

		const char* problem( std::size_t index ) const noexcept {
			return index < m_problem_count ? m_problems[ index ] : nullptr;
		}

	private:
		static Fixes* m_instance;

		static void P2SR_CDECL PerformanceCommand( const sdk::CCommand& command );

		// p2boost's plugin callbacks, from the client's events.
		static void on_frame( void* context, const frame_event_t& event );
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );
		static void on_player_spawn( void* context, const player_spawn_event_t& event );
		static void on_restart( void* context, const restart_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_cm_timer_start( void* context, const cm_timer_start_event_t& event );
		static void on_client_shutdown( void* context, const client_shutdown_event_t& event );

		static void P2SR_CDECL LoadsCommand( const sdk::CCommand& command );
		static void P2SR_CDECL CoopSpawnTestCommand( const sdk::CCommand& command );
		static void P2SR_CDECL AngleDecayTestCommand( const sdk::CCommand& command );
		static void P2SR_CDECL PacingTestCommand( const sdk::CCommand& command );
		static void P2SR_CDECL LatencyTimingsCommand( const sdk::CCommand& command );

		// fixes.cpp
		void        install_game_thread( );
		void        install_fixes( );
		const char* hand_over_display( );
		void        remove_hooks( );
		void        require( bool installed, const char* problem ) noexcept;
		void        enforce_render_threading( ) noexcept;
		void        restore_render_threading( ) noexcept;
		void        performance_command( const sdk::CCommand& command );
		void        loads_command( const sdk::CCommand& command );

		Events* m_events{ };
		host_t  m_host{ };
		bool    m_started{ };
		bool    m_installed{ };
		bool    m_hooks_removed{ };

		const char* m_problems[ max_problems ]{ };
		std::size_t m_problem_count{ };

		portal2_modules_t      m_modules;
		Portal2Interfaces      m_interfaces;
		ConsoleCommandRegistry m_commands;
		IDirect3DDevice9*      m_device{ };
		DisplayHandover        m_display;

		FrameLimiter         m_frame_limiter;
		ProjectedShadowCache m_shadow_cache;
		FlashlightBuckets    m_flashlight_buckets;
		XInputThrottle       m_xinput_throttle;
		OcclusionSkip        m_occlusion_skip;
		VguiScreenShadowSkip m_vgui_screen_shadow_skip;
		QueuedFrames         m_queued_frames;
		MaterialCacheFlush   m_material_cache_flush;
		ShadowDepthReuse     m_shadow_depth_reuse;
		PartnerView          m_partner_view;

		LoadScreenDelays m_load_screen_delays;
		LoadUncap        m_load_uncap;  // fps_max during loads (#355)

		// the game's cl_fov and cl_viewmodelfov resets on every load (#210, #248).
		HoldFov m_hold_fov;
		HoldFov m_hold_viewmodel_fov;

		// the console's help text, printed in full (#1630).
		HelpText m_help_text;

		// the coop score panel and SAR's chat sync lines (#335).
		HideCoopScore m_hide_coop_score;
		HideSarChat   m_hide_sar_chat;

		// the game's challenge mode timer panel, hidden unless its row is on (#492).
		StockCmTimer m_stock_cm_timer;

		// the portal gun's sway, its shadows and its missing view model (#546).
		ViewmodelSway    m_viewmodel_sway;
		ViewmodelShadow  m_viewmodel_shadow;
		ViewmodelRestore m_viewmodel_restore;

		// the input system's wait for input while the window isn't focused (#563).
		NoFocusSleep m_no_focus_sleep;
		RawMouse     m_raw_mouse;

		// the view's drift while the mouse is still (#1285).
		AngleDecay m_angle_decay;

		// the voice lines' mix groups, silenced at the mixer (#1060).
		MixgroupMute m_dialogue_mute;

		// the engine's 1 ms frame time floor, skipped while a level runs (#579).
		FrametimeUncap m_frametime_uncap;

		// the game's workshop downloads too big to read into memory (#193).
		UgcDownloadGuard m_ugc_download_guard;

		// SourceAutoRecord's server fixes (#547): heavy entities sent all
		// the time, a coop partner kept through a failed Steam logon check,
		// and entity slot serials kept off EHM or set on purpose.
		HeavyEntities m_heavy_entities;
		SteamLogon    m_steam_logon;
		EntitySerials m_entity_serials;

		// the coop partner's respawn and drop on the server's clock (#624).
		CoopSpawn m_coop_spawn;

		// split-screen coop shows the controlled robot on the whole screen (#772).
		SplitscreenFullscreen m_splitscreen_fullscreen;

		// the crosshair drawn a chosen number of pixels across (#773, #1484).
		CrosshairScale m_crosshair_scale;
		// the stock dots, hidden under a custom crosshair (#774).
		StockCrosshairDots m_stock_dots;

		// every load's phases, for p2sr_loads and the load benchmark.
		LoadTrace           m_load_trace;
		const game_state_t* m_state{ };  // the last frame's, for the tick at map_loaded

		// the values apply( ) set, read by the per-frame work.
		bool m_multicore{ };
		bool m_hold_render_threading{ };

		// the rows p2sr_performance 0 switched off, for p2sr_performance 1.
		feature_values_t m_performance_saved{ };
		bool             m_performance_off{ };

		// mat_queue_mode forcing, as p2boost's Plugin keeps it.
		con_var_t* m_queue_mode{ };
		int        m_last_queue_mode{ -1 };
		int        m_original_queue_mode{ -1 };
		bool       m_queue_mode_forced{ };
	};

}
