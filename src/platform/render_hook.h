#pragma once

#include "d3d9/d3d9_methods.h"
#include "abi.h"
#include "render/d3d9_api.h"
#include "display_adjustments.h"
#include "hook.h"
#include "log_file.h"
#include "present_timing.h"
#include "present_path.h"
#include "scene_backdrop.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

namespace p2sr {
	class FrameMetrics;
	class UiBackend;

	// where the render hook is; status( ) reports it for p2sr_status.
	enum class render_state_t : std::uint8_t {
		off,                  // not installed
		waiting_for_modules,  // shaderapivk and DXVK aren't loaded yet
		waiting_for_device,   // the chain is right; the device doesn't exist yet
		drawing,              // Present and Reset are hooked
		wrong_renderer,       // not the -vulkan chain: UI stays off
		no_device,            // the device signature isn't available on this OS or didn't match
		hook_failed,          // the device's vtable couldn't be patched
	};

	const char* render_state_text( render_state_t state ) noexcept;

	// draws the UI from the Present of the game's D3D9 device on DXVK (docs/re/renderer.md). the
	// core loads before the engine, so a watcher thread waits for the renderer and hooks the
	// device. a wrong module chain or no device leaves the game as it is.
	class RenderHook {
	public:
		~RenderHook( );
		RenderHook( )                              = default;
		RenderHook( const RenderHook& )            = delete;
		RenderHook& operator=( const RenderHook& ) = delete;

		// ui_folder holds the documents and the theme; log_file (may be empty) receives one
		// line per state change.
		bool install( const char* ui_folder, const char* log_file );
		void remove( );

		// the game quits: the UI lets go of its device, and nothing is drawn any more. the game thread, once the engine
		// has stopped its render thread (client_shutdown).
		void release_device( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		render_state_t state( ) const noexcept {
			return m_state.load( std::memory_order_acquire );
		}

		// the state as p2sr_status prints it; null while nothing is wrong.
		const char* problem( ) const noexcept;

		// the device Present and Reset are hooked on; null until drawing( ), and again once the game quits.
		IDirect3DDevice9* device( ) const noexcept {
			return m_device.load( std::memory_order_acquire );
		}

		// the game's pictures shown so far. any thread.
		std::uint32_t pictures( ) const noexcept {
			return m_pictures.load( std::memory_order_relaxed );
		}

		// has one shown since there were so many? the next one may have begun before that, so it takes two. true where
		// nobody counts them.
		bool shown_since( std::uint32_t before ) const noexcept {
			return state( ) != render_state_t::drawing || pictures( ) - before >= 2;
		}

		// draws models partly see-through on that device. it outlives the hook.
		SceneBackdrop& scene_backdrop( ) noexcept {
			return m_scene_backdrop;
		}

		// the present path the game asked for at the device's creation or its last Reset; not
		// known before drawing( ).
		present_path_t present_path( ) const noexcept {
			return unpack_present_path( m_present_path.load( std::memory_order_relaxed ) );
		}

		// null takes any of these three out; until then the object outlives the hook's use.

		// the display adjustments' passes run from this hook's Present and Reset: their
		// scaled-view expansion before the UI, the gamma pass after it.
		void set_display( DisplayAdjustments* display ) noexcept {
			m_display.store( display, std::memory_order_release );
		}

		// the frame trace: each Present of the game's device is timed for it, when called and
		// when DXVK returns.
		void set_frame_trace( FrameMetrics* metrics ) noexcept {
			m_metrics.store( metrics, std::memory_order_release );
		}

		// Low latency's pacing: each Present is timed for it while it asks, and the presenting
		// thread's priority follows it.
		void set_present_timing( present_timing_t* timing ) noexcept {
			m_timing.store( timing, std::memory_order_release );
		}

		// any thread, once the engine runs frames and its own window handlers are in place:
		// the UI takes the window's input at the next Present. until then it only draws.
		void attach_input( ) noexcept;

		// ---- presents during a load ------------------------------------------

		// while a load runs the engine presents only when its progress bar moves, sometimes
		// a second apart. between set_load_presents( true ) and ( false ), present_ui( )
		// presents the UI itself.
		void set_load_presents( bool enabled ) noexcept;

		// at most once per min_interval_us since the last present, the engine's or its own.
		// only where the engine itself may present: on the game thread, from
		// IEngineVGui::UpdateProgressBar (docs/re/loading_thread.md). false when it didn't.
		bool present_ui( std::int64_t min_interval_us );

		// since the last set_load_presents( true ): how many times present_ui( ) presented, and
		// the time that added to the load. game thread.
		std::uint32_t load_presents( ) const noexcept {
			return m_ui_presents;
		}

		std::int64_t load_present_us( ) const noexcept {
			return m_ui_present_us;
		}

	private:
		using present_fn_t = decltype( sdk::d3d9::Present )::function_fn_t;
		using reset_fn_t   = decltype( sdk::d3d9::Reset )::function_fn_t;

		static RenderHook*                 m_instance;
		static std::atomic< present_fn_t > m_original_present;
		static std::atomic< reset_fn_t >   m_original_reset;

		static HRESULT __stdcall Present( IDirect3DDevice9* device, const RECT* source, const RECT* destination,
		                                  HWND window, const RGNDATA* dirty );
		static HRESULT __stdcall Reset( IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters );

		void           watch( );
		render_state_t look( const portal2_modules_t& modules );
		bool           hook_device( IDirect3DDevice9* device );
		void           read_back_buffer( IDirect3DDevice9* device ) noexcept;
		void           set_present_path( const D3DPRESENT_PARAMETERS& parameters ) noexcept;
		void           reset_done( HRESULT result, const D3DPRESENT_PARAMETERS* parameters );
		void           draw_ui( DisplayAdjustments* display );
		bool           draw_over_frame( IDirect3DDevice9* device, DisplayAdjustments* display );
		bool           attach( UiBackend& backend, bool with_input );
		void           set_state( render_state_t state );

		// appends a printf-style line to the log file, if there is one.
		void log( const char* format, ... );

		VmtHook                            m_Present;
		VmtHook                            m_Reset;
		std::thread                        m_watcher;
		std::atomic_bool                   m_stop{ };
		std::atomic< render_state_t >      m_state{ render_state_t::off };
		std::atomic< std::uint64_t >       m_present_path{ };  // pack_present_path( )
		std::atomic< std::uint32_t >       m_pictures{ };
		std::atomic< std::int32_t >        m_width{ };
		std::atomic< std::int32_t >        m_height{ };
		std::atomic< IDirect3DDevice9* >   m_device{ };
		SceneBackdrop                      m_scene_backdrop;
		std::atomic< DisplayAdjustments* > m_display{ };
		std::atomic< FrameMetrics* >       m_metrics{ };
		std::atomic< present_timing_t* >   m_timing{ };
		std::atomic_bool                   m_attached{ };
		std::atomic_bool                   m_attach_failed{ };
		std::atomic_bool                   m_input_ready{ };
		bool                               m_input_attached{ };   // presenting thread only
		std::atomic_bool                   m_load_presents{ };    // a load runs; Present stamps its time
		std::atomic< std::int64_t >        m_last_present_us{ };  // only while m_load_presents
		bool                               m_present_failed{ };   // present_ui's thread only
		std::uint32_t                      m_ui_presents{ };      // present_ui's thread only
		std::int64_t                       m_ui_present_us{ };    // present_ui's thread only
		void*                              m_window{ };
		std::string                        m_ui_folder;
		os::LogFile                        m_log;
		bool                               m_installed{ };
	};
}
