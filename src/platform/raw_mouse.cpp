#include "raw_mouse.h"

#include "console_commands.h"
#include "engine/engine_client.h"
#include "game_modules.h"
#include "interface_factory.h"
#include "interfaces/cvar.h"
#include "launcher/sdl_manager.h"

namespace p2sr {
	namespace {
		// the reads before a reclaim may be asked for again: the game's own sums stay non-zero
		// only between its registering the mouse again and the thread taking it back.
		constexpr std::uint64_t reclaim_interval{ 100 };

		// the reads between two lookups of m_rawinput while it isn't there.
		constexpr std::uint32_t lookup_interval{ 1000 };

		// the client's two calls of the input system's GetRawMouseAccumulators that drop what they read, up to their
		// return: the game takes the mouse, and clears it while it leaves a level. a call returns to [1: ].
		constexpr Signature mouse_taken{ sdk::client,
		                                 "8B 0D ? ? ? ? 8B 11 8B 92 C8 00 00 00 8D 45 FC 50 8D 45 F8 50 FF D2 "
		                                 "[1: 5E 5F 8B E5 5D C3]",
		                                 on_linux( nullptr ) };
		constexpr Signature mouse_cleared{ sdk::client,
		                                   "8B 0D ? ? ? ? 8B 01 8B 80 C8 00 00 00 8D 55 FC 52 8D 55 F8 52 FF D0 "
		                                   "[1: 5E 5F 8B E5 5D C3]",
		                                   on_linux( nullptr ) };

		// whether InputSystemMouse's fields are the ones this build's code reads and writes (docs/re/raw_mouse.md).
		bool mouse_fields_match( const sdk::IInputSystem& input, const Module& module ) {
			using mouse_t = sdk::InputSystemMouse;

			return ( &input.GetAttachedWindow ).starts_with( mouse_t::get_attached_window_code, module ) &&
			       ( &input.SetCursorIcon ).starts_with( mouse_t::set_cursor_icon_code, module ) &&
			       ( &input.SetMouseCapture ).starts_with( mouse_t::set_mouse_capture_code, module ) &&
			       ( &input.GetRawMouseAccumulators ).starts_with( mouse_t::get_raw_mouse_accumulators_code, module );
		}
	}

	RawMouse* RawMouse::m_instance{ };

	RawMouse::~RawMouse( ) {
		remove( );
	}

	bool RawMouse::install_mouse_delta( const portal2_modules_t& modules, sdk::IVEngineClient* engine_client ) {
		if( m_instance || divider_installed( ) || !engine_client )
			return false;

		const auto entry = &engine_client->GetMouseDelta;
		if( !entry.starts_with( sdk::IVEngineClient::get_mouse_delta_code, modules.m_engine ) )
			return false;

		// its first instruction loads the launcher's object, whose sums it hands out.
		m_launcher_place = Address{ *entry.m_slot }.operand< sdk::CSDLMgr** >( 1 );
		m_instance       = this;

		if( m_GetMouseDelta.install< &GetMouseDelta >( entry, modules.m_engine ) )
			return true;

		remove( );
		return false;
	}

	bool RawMouse::install( const portal2_modules_t& modules, sdk::ICvar* cvar ) {
		const bool other = m_instance && m_instance != this;
		if( other || installed( ) || !cvar )
			return false;

		auto* const input = sdk::InterfaceFactory{ modules.m_input_system }.get< sdk::IInputSystem >( );
		if( !input )
			return false;

		// the counts go to the engine client's read (Linux) or to the input system's (Windows).
		if( m_GetMouseDelta.installed( ) )
			return find_launcher( ) && install_poll( modules, input );

		m_instance = this;
		if( install_accumulators( modules, cvar, input ) && install_poll( modules, input ) )
			return true;

		remove( );
		return false;
	}

	// KeyReleases hooks this read first, and ours calls on to it.
	bool RawMouse::install_poll( const portal2_modules_t& modules, sdk::IInputSystem* input ) {
		return m_PollInputState.install_on_top< &PollInputState >( &input->PollInputState, modules.m_input_system );
	}

	bool RawMouse::find_launcher( ) {
		sdk::CSDLMgr* const launcher = m_launcher_place ? *m_launcher_place : nullptr;
		if( !launcher )
			return false;

		// the sums are where the launcher's own code has them.
		const auto   entry  = &launcher->GetMouseDelta;
		const Module module = Module::containing( entry.m_slot );
		if( !entry.starts_with( sdk::CSDLMgr::get_mouse_delta_code, module ) )
			return false;

		m_launcher = launcher;
		return true;
	}

	bool RawMouse::install_accumulators( const portal2_modules_t& modules, sdk::ICvar* cvar,
	                                     sdk::IInputSystem* input ) {
		if( !mouse_fields_match( *input, modules.m_input_system ) )
			return false;

		// m_rawinput is the client's, registered when client.dll starts: it
		// may come after this, so it is looked up again until it is there.
		m_cvar      = cvar;
		m_raw_input = static_cast< const ConVar* >( cvar->FindVar( "m_rawinput" ) );
		m_input     = reinterpret_cast< sdk::InputSystemMouse* >( input );

		m_taken_return   = mouse_taken.find( ).mark( 1 ).m_start.as< const void* >( );
		m_cleared_return = mouse_cleared.find( ).mark( 1 ).m_start.as< const void* >( );

		return m_GetRawMouseAccumulators.install_with_caller< &GetRawMouseAccumulators >(
		    &input->GetRawMouseAccumulators, modules.m_input_system );
	}

	void RawMouse::remove( ) {
		stop( );
		m_wanted         = false;
		m_start_failed   = false;
		m_input          = nullptr;
		m_launcher       = nullptr;
		m_launcher_place = nullptr;
		m_cvar           = nullptr;
		m_raw_input      = nullptr;
		m_taken_return   = nullptr;
		m_cleared_return = nullptr;

		if( m_instance != this )
			return;

		m_PollInputState.remove( );
		m_GetRawMouseAccumulators.remove( );
		m_GetMouseDelta.remove( );
		m_instance = nullptr;
	}

	// the game's next read of the input starts the thread.
	void RawMouse::set_enabled( bool enabled ) {
		m_wanted = enabled;
		if( enabled )
			return;

		stop( );
		m_start_failed = false;
	}

	void RawMouse::start( void* window ) {
		m_running      = m_thread.start( window, &m_pending );
		m_start_failed = !m_running;
	}

	void RawMouse::stop( ) {
		if( !m_running )
			return;

		m_thread.stop( );
		m_running = false;

		// what the thread read last is handed to the game at its next read.
		latch( );
	}

	// hands the game what the thread has read by now.
	void RawMouse::latch( ) noexcept {
		m_latch.latch( m_pending );

		// on Linux it joins the launcher's own sums, as the launcher's pump adds SDL's reports to them.
		if( m_launcher )
			m_latch.read( m_launcher->m_nMouseX, m_launcher->m_nMouseY );
	}

	void RawMouse::PollInputState( sdk::IInputSystem* input ) {
		m_PollInputState.original( input );

		if( m_instance )
			m_instance->after_poll( );
	}

	void RawMouse::after_poll( ) {
		if( !m_wanted || m_start_failed )
			return;

		bool        holds_mouse{ };
		void* const window = game_window( holds_mouse );

		// the game attaches its window before the first frame, and SDL's has the focus once it shows.
		if( !m_running ) {
			if( window )
				start( window );

			return;
		}

		// the reports summed by now count in this read, as the game's own
		// message pump, which just ran, would have counted them.
		latch( );

		m_thread.set_game_capture( holds_mouse );
	}

	// the game's window, and whether the game holds the mouse for mouse look.
	void* RawMouse::game_window( bool& holds_mouse ) noexcept {
		if( !m_input )
			return os::focused_sdl_window( holds_mouse );

		// until m_rawinput is found, the game counts as not holding the
		// mouse: Windows' legacy messages stay on.
		if( !m_raw_input && ++m_lookup_polls % lookup_interval == 0 )
			m_raw_input = static_cast< const ConVar* >( m_cvar->FindVar( "m_rawinput" ) );

		holds_mouse = m_raw_input && raw_mouse_game_capture( m_input->m_hCaptureWnd != nullptr,
		                                                     m_input->m_hCursor == nullptr, m_raw_input->GetInt( ) );

		return m_input->m_hAttachedWnd;
	}

	void RawMouse::GetRawMouseAccumulators( const void* caller, sdk::IInputSystem* input, int* x, int* y ) {
		// the game's own sums: reports its window got before the thread took
		// the mouse, or after the game registered it again.
		m_GetRawMouseAccumulators.original( input, x, y );

		RawMouse* const mouse = m_instance;
		if( !mouse )
			return;

		const bool dropped = caller == mouse->m_taken_return || caller == mouse->m_cleared_return;
		if( !dropped )
			++mouse->m_reads;

		if( mouse->m_running && ( *x || *y ) && mouse->m_reads - mouse->m_reclaim_read >= reclaim_interval ) {
			mouse->m_reclaim_read = mouse->m_reads;
			mouse->m_thread.reclaim( );
		}

		hand_out_mouse_read( mouse->m_latch, mouse->m_divider, *x, *y, dropped );
	}

	void RawMouse::GetMouseDelta( sdk::IVEngineClient* engine_client, int* x, int* y, bool ignore_next ) {
		m_GetMouseDelta.original( engine_client, x, y, ignore_next );

		// the game takes the mouse and throws away what it did before that:
		// the view doesn't turn by it, so the divider mustn't see it.
		RawMouse* const mouse = m_instance;
		if( !mouse || ignore_next )
			return;

		++mouse->m_reads;
		mouse->m_divider.apply( *x, *y );
	}
}
