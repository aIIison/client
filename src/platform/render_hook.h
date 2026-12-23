#pragma once

#include "abi.h"
#include "render/d3d9_api.h"
#include "display_adjustments.h"
#include "hook.h"
#include "present_timing.h"
#include "present_path.h"

#include <atomic>
#include <cstdint>
#include <mutex>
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

	// the UI's way onto the screen: finds the game's D3D9 device on DXVK
	// (docs/re/renderer.md) and draws the UI from IDirect3DDevice9::Present.
	// the core loads before the engine, so install( ) starts a watcher thread
	// that waits for the renderer modules and the device, checks the module
	// chain, and hooks Present and Reset on the device's vtable. everything
	// fails closed: a wrong chain or a missing device leaves the game as is.
	class RenderHook {
	public:
		// how long the watcher waits between looks, and how long in all.
		static constexpr std::uint32_t poll_interval_ms{ 50 };
		static constexpr std::uint32_t give_up_after_ms{ 10 * 60 * 1000 };

		~RenderHook( );
		RenderHook( )                              = default;
		RenderHook( const RenderHook& )            = delete;
		RenderHook& operator=( const RenderHook& ) = delete;

		// ui_folder holds the documents and the theme; log_file (may be
		// empty) receives one line per state change.
		bool install( const char* ui_folder, const char* log_file );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		render_state_t state( ) const noexcept {
			return m_state.load( std::memory_order_acquire );
		}

		// the state as p2sr_status prints it; null while nothing is wrong.
		const char* problem( ) const noexcept;

		// the device Present and Reset are hooked on; null until drawing( ).
		IDirect3DDevice9* device( ) const noexcept {
			return m_device.load( std::memory_order_acquire );
		}

		// the display adjustments' passes run from this hook's Present and
		// Reset: their scaled-view expansion before the UI, the gamma
		// pass after it. null takes them out; the object outlives the hook's
		// use of it until it is set to null.
		void set_display( DisplayAdjustments* display ) noexcept {
			m_display.store( display, std::memory_order_release );
		}

		// the present path the game asked for at the device's creation or
		// its last Reset; not known before drawing( ).
		present_path_t present_path( ) const noexcept {
			return unpack_present_path( m_present_path.load( std::memory_order_relaxed ) );
		}

		// the frame trace: each Present of the game's device is timed
		// for it, when called and when DXVK returns. null takes it out; it
		// belongs to the client and outlives the hook's use of it.
		void set_frame_trace( FrameMetrics* metrics ) noexcept {
			m_metrics.store( metrics, std::memory_order_release );
		}

		// Low latency's pacing: each Present of the game's device is
		// timed for it while it asks, and the presenting thread's priority
		// follows it. null takes it out; it belongs to the fixes and outlives
		// the hook's use of it.
		void set_present_timing( present_timing_t* timing ) noexcept {
			m_timing.store( timing, std::memory_order_release );
		}

		// --- presents during a load ---
		// while a load runs the engine presents only when its progress bar
		// moves, sometimes a second apart. between set_load_presents( true )
		// and ( false ), present_ui( ) draws the UI on the back buffer and
		// presents it, at most once per min_interval_us since the last
		// present (the engine's or its own). it must be called only where
		// the engine itself may present during a load: on the game thread,
		// from IEngineVGui::UpdateProgressBar (docs/re/loading_thread.md).
		// false when it didn't present: too soon, no device, UI not
		// attached, or a present failed during this load.
		void set_load_presents( bool enabled ) noexcept;
		bool present_ui( std::int64_t min_interval_us );

		// the engine runs frames, so its own window handlers are in place:
		// the UI takes the window's input at the next Present. until
		// then it draws (the boot screen) without it. any thread.
		void attach_input( ) noexcept;

		// since the last set_load_presents( true ): how many times
		// present_ui( ) presented and the time it spent doing so, which is
		// what it adds to the load. game thread.
		std::uint32_t load_presents( ) const noexcept {
			return m_ui_presents;
		}

		std::int64_t load_present_us( ) const noexcept {
			return m_ui_present_us;
		}

	private:
		using present_fn_t = HRESULT( P2SR_STDCALL* )( IDirect3DDevice9* device, const RECT* source,
		                                               const RECT* destination, HWND window, const RGNDATA* dirty );
		using reset_fn_t   = HRESULT( P2SR_STDCALL* )( IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters );

		static RenderHook*                 m_instance;
		static std::atomic< present_fn_t > m_original_present;
		static std::atomic< reset_fn_t >   m_original_reset;

		static HRESULT P2SR_STDCALL Present( IDirect3DDevice9* device, const RECT* source, const RECT* destination,
		                                     HWND window, const RGNDATA* dirty );
		static HRESULT P2SR_STDCALL Reset( IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters );

		// render_hook.cpp
		void watch( );
		bool hook_device( IDirect3DDevice9* device );
		void read_back_buffer( IDirect3DDevice9* device ) noexcept;
		void draw_ui( DisplayAdjustments* display );
		bool attach( UiBackend& backend, bool with_input );
		void set_state( render_state_t state );

		// appends a printf-style line to the log file, if there is one.
		void log( const char* format, ... );

		VmtHook                            m_present;
		VmtHook                            m_reset;
		std::thread                        m_watcher;
		std::atomic_bool                   m_stop{ };
		std::atomic< render_state_t >      m_state{ render_state_t::off };
		std::atomic< std::uint64_t >       m_present_path{ };  // pack_present_path( )
		std::atomic< std::int32_t >        m_width{ };
		std::atomic< std::int32_t >        m_height{ };
		std::atomic< IDirect3DDevice9* >   m_device{ };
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
		std::string                        m_log_file;
		std::mutex                         m_log_mutex;
		bool                               m_installed{ };
	};
}
