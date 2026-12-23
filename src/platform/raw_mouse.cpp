#include "raw_mouse.h"

#include "address.h"
#include "console_commands.h"
#include "interface_factory.h"
#include "interfaces/cvar.h"
#include "interfaces/engine.h"
#include "interfaces/input_system.h"
#include "pattern.h"
#include "platform_signatures.h"
#include "snapshot_memory.h"

namespace p2sr {
	namespace {
		// the reads before a reclaim may be asked for again: the game's own sums stay non-zero
		// only between its registering the mouse again and the thread taking it back.
		constexpr std::uint64_t reclaim_interval{ 100 };

		// the reads between two lookups of m_rawinput while it isn't there.
		constexpr std::uint32_t lookup_interval{ 1000 };

		// where the call inside a dropped read's signature returns to.
		constexpr std::ptrdiff_t dropped_read_return{ 24 };

		// the slot's function starts with code.
		bool slot_code( void** vtable, std::size_t slot, const char* code, const Module& module ) noexcept {
			void** entry = vtable + slot;
			if( !code || !module.contains( Address{ entry }, sizeof( void* ) ) ||
			    !module.contains( Address{ *entry }, 1 ) )
				return false;

			const pattern::bytes_t bytes = pattern::parse( code );
			if( bytes.empty( ) || !module.contains( Address{ *entry }, bytes.size( ) ) )
				return false;

			return pattern::find( Address{ *entry }, bytes.size( ), bytes ) == Address{ *entry };
		}

		// the fields InputSystemMouse names are the ones this build's code
		// reads and writes (docs/re/raw_mouse.md).
		bool mouse_fields_match( void** vtable, const Module& module, const game::platform_signatures_t& game ) {
			struct check_t {
				std::size_t m_slot;
				const char* m_code;
			};

			const check_t checks[]{
			    { sdk::IInputSystem::attached_window_slot, game.attached_window_code },
			    { sdk::IInputSystem::set_cursor_icon_slot, game.set_cursor_icon_code },
			    { sdk::IInputSystem::set_mouse_capture_slot, game.set_mouse_capture_code },
			    { sdk::IInputSystem::raw_mouse_accumulators_slot, game.raw_mouse_accumulators_code },
			};
			for( const check_t& check : checks )
				if( !slot_code( vtable, check.m_slot, check.m_code, module ) )
					return false;

			return true;
		}

		const void* dropped_read( const Module& client, const char* signature ) {
			const Address read = client.find( signature );
			return read ? read.add( dropped_read_return ).as< const void* >( ) : nullptr;
		}
	}

	RawMouse* RawMouse::m_instance{ };

	RawMouse::~RawMouse( ) {
		remove( );
	}

	bool RawMouse::install( const portal2_modules_t& modules, sdk::ICvar* cvar ) {
		const game::platform_signatures_t& game = game::portal2_platform_signatures( );
		if( m_instance || installed( ) || !modules.m_input_system || !cvar || !game.raw_mouse_accumulators_code )
			return false;

		auto* input_system =
		    static_cast< void*** >( sdk::InterfaceFactory{ modules.m_input_system }.get( sdk::IInputSystem::version ) );
		if( !input_system || !*input_system )
			return false;

		void** vtable = *input_system;
		if( !mouse_fields_match( vtable, modules.m_input_system, game ) )
			return false;

		// KeyReleases hooks PollInputState first, so the slot may point into
		// the client already; VmtHook chains to whatever it points to.
		void** poll = vtable + sdk::IInputSystem::poll_input_state_slot;
		if( !modules.m_input_system.contains( Address{ poll }, sizeof( void* ) ) || !*poll )
			return false;

		// m_rawinput is the client's, registered when client.dll starts: it
		// may come after this, so it is looked up again until it is there.
		m_cvar         = cvar;
		m_raw_input    = static_cast< const ConVar* >( cvar->FindVar( "m_rawinput" ) );
		m_input        = reinterpret_cast< sdk::InputSystemMouse* >( input_system );
		m_instance     = this;
		m_start_failed = false;
		if( !m_poll.install( poll, reinterpret_cast< void* >( &PollInputState ) ) ||
		    !m_accumulators.install( vtable + sdk::IInputSystem::raw_mouse_accumulators_slot,
		                             reinterpret_cast< void* >( &GetRawMouseAccumulators ) ) ) {
			remove( );
			return false;
		}

		m_taken_return   = dropped_read( modules.m_client, game.mouse_taken_read );
		m_cleared_return = dropped_read( modules.m_client, game.mouse_cleared_read );

		return true;
	}

	bool RawMouse::install_mouse_delta( const portal2_modules_t& modules, sdk::IVEngineClient* engine_client ) {
		const char* const code = game::portal2_platform_signatures( ).mouse_delta_code;
		if( m_instance || divider_installed( ) || !modules.m_engine || !engine_client || !code )
			return false;

		void** vtable = *reinterpret_cast< void*** >( engine_client );
		if( !vtable || !slot_code( vtable, sdk::IVEngineClient::get_mouse_delta_slot, code, modules.m_engine ) )
			return false;

		m_instance = this;
		if( !m_mouse_delta.install( vtable + sdk::IVEngineClient::get_mouse_delta_slot,
		                            reinterpret_cast< void* >( &GetMouseDelta ) ) ) {
			remove( );
			return false;
		}

		return true;
	}

	void RawMouse::remove( ) {
		stop( );
		m_wanted = false;
		m_poll.remove( );
		m_accumulators.remove( );
		m_mouse_delta.remove( );
		m_input          = nullptr;
		m_cvar           = nullptr;
		m_raw_input      = nullptr;
		m_taken_return   = nullptr;
		m_cleared_return = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void RawMouse::set_enabled( bool enabled ) {
		m_wanted = enabled;

		if( !enabled ) {
			stop( );
			m_start_failed = false;

			return;
		}

		if( installed( ) && !m_running && !m_start_failed )
			start( );
	}

	void RawMouse::start( ) {
		// the game attaches its window before the first frame; until then the next read tries
		// again.
		if( !m_input || !m_input->m_hAttachedWnd )
			return;

		m_capture      = false;
		m_running      = m_thread.start( m_input->m_hAttachedWnd, &m_pending );
		m_start_failed = !m_running;
	}

	void RawMouse::stop( ) {
		if( !m_running )
			return;

		m_thread.stop( );
		m_running = false;
		m_capture = false;

		// what the thread read last is handed to the game at its next read.
		m_latch.latch( m_pending );
	}

	void P2SR_THISCALL_HOOK RawMouse::PollInputState( void* self P2SR_EDX ) {
		RawMouse*  mouse    = m_instance;
		const auto original = mouse ? mouse->m_poll.previous< poll_fn_t >( ) : nullptr;
		if( !original )
			return;

		original( self );

		if( !mouse->m_running ) {
			if( mouse->m_wanted && !mouse->m_start_failed )
				mouse->start( );

			return;
		}

		// the reports summed by now count in this read, as the game's own
		// message pump, which just ran, would have counted their WM_INPUT.
		mouse->m_latch.latch( mouse->m_pending );

		mouse->follow_capture( );
	}

	// tells the thread when the game takes or gives back the mouse.
	void RawMouse::follow_capture( ) noexcept {
		// until m_rawinput is found, the game counts as not holding the
		// mouse: Windows' legacy messages stay on.
		if( !m_raw_input && ++m_lookup_polls % lookup_interval == 0 )
			m_raw_input = static_cast< const ConVar* >( m_cvar->FindVar( "m_rawinput" ) );

		const bool capture = m_raw_input &&
		                     raw_mouse_game_capture( m_input->m_hCaptureWnd != nullptr, m_input->m_hCursor == nullptr,
		                                             m_raw_input->GetInt( ) );
		if( capture == m_capture )
			return;

		m_capture = capture;
		m_thread.set_game_capture( capture );
	}

	void P2SR_THISCALL_HOOK RawMouse::GetRawMouseAccumulators( void* self P2SR_EDX, int* x, int* y ) {
		const void* const caller   = P2SR_RETURN_ADDRESS( );
		RawMouse*         mouse    = m_instance;
		const auto        original = mouse ? mouse->m_accumulators.previous< accumulators_fn_t >( ) : nullptr;
		if( !original )
			return;

		// the game's own sums: reports its window got before the thread took
		// the mouse, or after the game registered it again.
		original( self, x, y );

		const bool dropped = caller == mouse->m_taken_return || caller == mouse->m_cleared_return;
		if( !dropped )
			++mouse->m_reads;

		if( mouse->m_running && ( *x || *y ) && mouse->m_reads - mouse->m_reclaim_read >= reclaim_interval ) {
			mouse->m_reclaim_read = mouse->m_reads;
			mouse->m_thread.reclaim( );
		}

		hand_out_mouse_read( mouse->m_latch, mouse->m_divider, *x, *y, dropped );
	}

	void P2SR_THISCALL_HOOK RawMouse::GetMouseDelta( void* self P2SR_EDX, int* x, int* y, bool ignore_next ) {
		RawMouse*  mouse    = m_instance;
		const auto original = mouse ? mouse->m_mouse_delta.previous< mouse_delta_fn_t >( ) : nullptr;
		if( !original )
			return;

		original( self, x, y, ignore_next );

		// the game takes the mouse and throws away what it did before that:
		// the view doesn't turn by it, so the divider mustn't see it.
		if( ignore_next )
			return;

		++mouse->m_reads;
		mouse->m_divider.apply( *x, *y );
	}
}
