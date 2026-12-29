#pragma once

#include "bridge/rush.h"
#include "console_commands.h"
#include "events.h"
#include "feature_table.h"
#include "frame_metrics.h"
#include "load_hooks.h"
#include "portal2_context.h"
#include "raw_mouse.h"
#include "tier1/convar.h"

#include "coop/coop_spawn.h"
#include "coop/hide_coop_score.h"
#include "coop/hide_sar_chat.h"

#include "fps/flashlight_buckets.h"
#include "fps/frametime_uncap.h"
#include "fps/heavy_entities.h"
#include "fps/material_cache_flush.h"
#include "fps/occlusion_skip.h"
#include "fps/partner_view.h"
#include "fps/projected_shadow_cache.h"
#include "fps/queued_frames.h"
#include "fps/shadow_depth_reuse.h"
#include "fps/vgui_screen_shadow_skip.h"
#include "fps/xinput_throttle.h"

#include "latency/display_handover.h"
#include "latency/frame_limiter.h"
#include "latency/no_focus_sleep.h"

#include "loading/load_screen_delays.h"
#include "loading/load_trace.h"
#include "loading/load_uncap.h"
#include "loading/wake_workers.h"

#include "stability/entity_serials.h"
#include "stability/steam_logon.h"
#include "stability/ugc_download_guard.h"

#include "visuals/angle_decay.h"
#include "visuals/crosshair_scale.h"
#include "visuals/help_text.h"
#include "visuals/hold_fov.h"
#include "visuals/splitscreen_fullscreen.h"
#include "visuals/stock_cm_timer.h"
#include "visuals/stock_crosshair_dots.h"
#include "visuals/viewmodel_restore.h"
#include "visuals/viewmodel_shadow.h"
#include "visuals/viewmodel_sway.h"

#include <cstddef>
#include <memory>
#include <string>

namespace p2sr {
	class Client;

	// a row of the performance group, which p2sr_performance switches.
	inline bool performance_row( std::size_t index ) noexcept {
		return feature_table[ index ].m_group == feature_group_t::performance;
	}

	// a row Fixes::apply reads: every performance row, and the fixes that aren't about performance, which
	// p2sr_performance leaves alone.
	inline bool fixes_row( std::size_t index ) noexcept {
		switch( static_cast< feature_t >( index ) ) {
		case feature_t::hold_fov:
		case feature_t::hold_viewmodel_fov:
		case feature_t::hide_coop_score:
		case feature_t::hide_sar_chat:
		case feature_t::ugc_download_guard:
		case feature_t::stock_cm_timer:
		case feature_t::no_weapon_sway:
		case feature_t::no_viewmodel_shadow:
		case feature_t::fix_viewmodel:
		case feature_t::send_heavy_entities:
		case feature_t::keep_steam_logon:
		case feature_t::prevent_ehm:
		case feature_t::custom_ehm:
		case feature_t::no_focus_sleep:
		case feature_t::frametime_uncap:
		case feature_t::coop_spawn_fix:
		case feature_t::ss_fullscreen_active:
		case feature_t::crosshair_pixels:
		case feature_t::dialogue_mute:
		case feature_t::no_minor_angle_decay:
		case feature_t::no_small_angle_decay:
			return true;
		default:
			return performance_row( index );
		}
	}

	// every fix, owned together: installing and removing them, switching each to its row, and clearing the render
	// caches a new map makes stale. the client loads before the engine, so start( ) only waits for the first frame,
	// and installs everything then, on the game thread. what can't install stays off, and its reason is listed.
	class Fixes {
	public:
		// room for a reason for every fix: on Linux most of them say they aren't ported yet.
		static constexpr std::size_t max_problems{ 40 };

		using installed_fn_t       = void ( * )( Client& client );
		using set_performance_fn_t = void ( * )( Client& client, const feature_values_t& values );
		using display_handed_fn_t  = void ( * )( Client& client, const char* problem );
		using development_fn_t     = bool ( * )( Client& client, const char* command );

		// what the client lends the fixes; every call is on the game thread.
		struct host_t {
			// whose rows p2sr_performance reads and sets.
			Client* m_client;

			// called once everything installed, to read available( ).
			installed_fn_t m_installed;

			// sets every performance row at once, for p2sr_performance.
			set_performance_fn_t m_set_performance;

			// the client's frame trace (p2sr_trace), which the shadow cache adds its work to. may be null.
			FrameMetrics* m_metrics;

			// the bridge's: its mute of the engine's mixer is dialogue_mute's too. may be null.
			Rush* m_rush;

			// says whether a load runs. may be null.
			LoadHooks* m_load_hooks;

			// called when the display came after everything installed, to read available( ) again. problem says why
			// partner_view_fps stays off, or is null.
			display_handed_fn_t m_display_handed;

			// asked before a development command acts: false refuses it. may be null.
			development_fn_t m_development;
		};

		~Fixes( );
		Fixes( )                         = default;
		Fixes( const Fixes& )            = delete;
		Fixes& operator=( const Fixes& ) = delete;

		// waits for the first frame. events belong to the client and outlive the fixes. false while other
		// fixes run.
		bool start( Events& events, const host_t& host );

		// takes out every fix and command. safe to call twice: the game's own shutdown does it first, while
		// the modules are still loaded.
		void remove( );

		// the first frame came, and everything that can install did.
		bool installed( ) const noexcept {
			return m_installed;
		}

		// the row's fix installed on this build.
		bool available( feature_t which ) const noexcept;

		// switches every fix to its row. values holds 0 for every row that isn't active
		// (Client::apply_enabled_state).
		void apply( const feature_values_t& values ) noexcept;

		// hands over the display adjustments' hooks (platform/display_hooks.h) once they are on the device,
		// or null when they never will be. partner_view_fps and the depth reuse need them. when everything
		// has installed already, the host is told too.
		void attach_display( DisplayHooks* display );

		// gives the display adjustments' hooks back, as they come out before the fixes at quit.
		void release_display( );

		// drops what the render caches hold, after a new map or a display change.
		void invalidate_render_caches( ) noexcept;

		// after a savestate's load: the split screen as the row wants it now.
		void lay_out_splitscreen( );

		// while a savestate is on its way, the multicore fix leaves mat_queue_mode alone.
		void hold_render_threading( bool hold ) noexcept {
			m_hold_render_threading = hold;
		}

		// what one fix has done so far, for p2sr_feature; empty when nothing.
		void describe( feature_t which, char* out, std::size_t size ) const;

		// switches every performance row, for p2sr_performance and the settings. off remembers each row's
		// value, and on brings those back, or the defaults without any. only once installed( ).
		void set_performance( bool on );

		// a performance row was set by hand (p2sr_feature), so switching them on again brings back the
		// defaults instead of the remembered values.
		void forget_saved_performance( ) noexcept {
			m_performance_off = false;
		}

		// what the thread that presents tells Low latency's pacing. the client hands it to the render hook.
		present_timing_t& present_timing( ) noexcept {
			return m_frame_limiter.present_timing( );
		}

		// the coop spawn fix, which the client links to the coop link.
		CoopSpawn& coop_spawn( ) noexcept {
			return m_coop_spawn;
		}

		// Low latency's pacing, which p2sr_pacing_test forces.
		FrameLimiter& frame_limiter( ) noexcept {
			return m_frame_limiter;
		}

		// the raw mouse read, whose count divider viewsnaps set (docs/viewsnaps-plan.md).
		RawMouse& raw_mouse( ) noexcept {
			return m_raw_mouse;
		}

		// whether load_uncap holds fps_max at 0 for a load.
		bool load_uncapped( ) const noexcept {
			return m_load_uncap.lifted( );
		}

		// what decides a frame's length, for the demos' timing messages.
		const LoadUncap& load_uncap( ) const noexcept {
			return m_load_uncap;
		}

		const FrametimeUncap& frametime_uncap( ) const noexcept {
			return m_frametime_uncap;
		}

		const RawMouse& raw_mouse( ) const noexcept {
			return m_raw_mouse;
		}

		// hides the parts of the stock crosshair that a custom one replaces: its dots, and its portal
		// brackets under a custom quickhud. reference_height is the window height crosshair_pixels counts
		// in, or 0 for screen pixels.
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

		// the client's events.
		void on_frame( const frame_event_t& event );
		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_player_spawn( const player_spawn_event_t& event );
		void on_restart( const restart_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_cm_timer_start( const cm_timer_start_event_t& event );
		void on_client_shutdown( const client_shutdown_event_t& event );

		// the fixes are in the game right now.
		bool in_game( ) const noexcept {
			return m_installed && !m_hooks_removed;
		}

		// the console commands (fixes_commands.cpp).
		static void performance_command( const sdk::CCommand& command );
		static void loads_command( const sdk::CCommand& command );
		static void coop_spawn_test_command( const sdk::CCommand& command );
		static void angle_decay_test_command( const sdk::CCommand& command );
		static void pacing_test_command( const sdk::CCommand& command );
		static void latency_timings_command( const sdk::CCommand& command );
		static void slot_serial_command( const sdk::CCommand& command );

		// whether any performance row does something now.
		bool any_performance( ) const;

		// the instance while its fixes are in the game, else null.
		static Fixes* running( ) noexcept;

		// whether the host lets this development command act.
		bool development_allowed( const char* command ) const;

		// installing, in this order (fixes_install.cpp).
		void        install_game_thread( );
		void        add_commands( );
		void        install_fixes( );
		void        install_load_fixes( );
		void        install_hud_fixes( );
		void        install_viewmodel_fixes( );
		void        install_input_fixes( );
		void        install_engine_fixes( );
		void        install_server_fixes( );
		void        install_screen_fixes( );
		void        install_frame_limiter( );
		void        install_render_fixes( );
		const char* hand_over_display( );
		void        remove_hooks( );
		void        require( bool installed, const char* problem ) noexcept;

		// the steps of the public functions above (fixes.cpp).
		void enforce_render_threading( ) noexcept;
		void restore_render_threading( ) noexcept;
		void describe_low_latency( char* out, std::size_t size ) const;
		void describe_raw_mouse( char* out, std::size_t size ) const;
		void set_dialogue_mute( bool enabled );
		void set_viewmodel_shadow( bool hidden );
		void set_splitscreen_fullscreen( bool enabled );

		// how far along it is.
		Events* m_events{ };
		host_t  m_host{ };
		bool    m_started{ };
		bool    m_installed{ };
		bool    m_hooks_removed{ };

		// why each fix that isn't in stays off.
		const char* m_problems[ max_problems ]{ };
		std::size_t m_problem_count{ };

		// the game.
		portal2_modules_t      m_modules;
		Portal2Interfaces      m_interfaces;
		ConsoleCommandRegistry m_commands;
		IDirect3DDevice9*      m_device{ };
		DisplayHandover        m_display;

		// the performance fixes.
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

		// loads: the loading screen's own waits, fps_max, and the pauses of the game's worker threads.
		LoadScreenDelays m_load_screen_delays;
		LoadUncap        m_load_uncap;
		WakeWorkers      m_wake_workers;

		// the game's cl_fov and cl_viewmodelfov resets on every load.
		HoldFov m_hold_fov;
		HoldFov m_hold_viewmodel_fov;

		// the console's help text, printed in full.
		HelpText m_help_text;

		// the coop score panel and SAR's chat sync lines.
		HideCoopScore m_hide_coop_score;
		HideSarChat   m_hide_sar_chat;

		// the game's challenge mode timer panel, hidden unless its row is on.
		StockCmTimer m_stock_cm_timer;

		// the portal gun's sway, its shadows and its missing view model.
		ViewmodelSway    m_viewmodel_sway;
		ViewmodelShadow  m_viewmodel_shadow;
		ViewmodelRestore m_viewmodel_restore;

		// the input system's wait while the window isn't focused, and the mouse read on a thread of its
		// own.
		NoFocusSleep m_no_focus_sleep;
		RawMouse     m_raw_mouse;

		// the view's drift while the mouse is still.
		AngleDecay m_angle_decay;

		// the voice lines' mix groups, silenced at the mixer.

		// the engine's 1 ms frame time floor, skipped while a level runs.
		FrametimeUncap m_frametime_uncap;

		// the game's workshop downloads too big to read into memory.
		UgcDownloadGuard m_ugc_download_guard;

		// SourceAutoRecord's server fixes: heavy entities always sent, a coop partner kept through a failed
		// Steam logon check, and entity slots' serials kept off EHM, or set on purpose.
		HeavyEntities m_heavy_entities;
		SteamLogon    m_steam_logon;
		EntitySerials m_entity_serials;

		// the coop partner's respawn and drop on the server's clock.
		CoopSpawn m_coop_spawn;

		// split-screen coop shows the controlled robot on the whole screen.
		SplitscreenFullscreen m_splitscreen_fullscreen;

		// the crosshair drawn a chosen number of pixels across.
		CrosshairScale m_crosshair_scale;

		// the stock dots, hidden under a custom crosshair.
		StockCrosshairDots m_stock_dots;

		// every load's phases, for p2sr_loads and the load benchmark.
		LoadTrace           m_load_trace;
		const game_state_t* m_state{ };  // the last frame's, for the tick at map_loaded

		// the multicore row, and whether a savestate holds it back.
		bool m_multicore{ };
		bool m_hold_render_threading{ };

		// the rows p2sr_performance 0 switched off, for p2sr_performance 1.
		feature_values_t m_performance_saved{ };
		bool             m_performance_off{ };

		// the forced mat_queue_mode: the last one seen, and the game's own to put back.
		sdk::ConVar* m_queue_mode{ };
		int          m_last_queue_mode{ -1 };
		int          m_original_queue_mode{ -1 };
		bool         m_queue_mode_forced{ };
	};

}
