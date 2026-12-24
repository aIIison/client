#include "held_input.h"

#include "console_commands.h"
#include "engine_signatures.h"
#include "inputsystem/input_system.h"
#include "portal2_context.h"

#include <cstdio>
#include <cstdint>

namespace p2sr {

	bool find_button_call( Address code, std::size_t length, button_call_t& out ) noexcept {
		constexpr std::size_t push_call{ 10 };  // push imm32 (68), call rel32 (E8)
		for( std::size_t offset = 0; code && offset + push_call <= length; ++offset ) {
			const Address push = code.add( static_cast< std::ptrdiff_t >( offset ) );
			if( push.at< std::uint8_t >( ) != 0x68 )
				continue;

			const Address function = push.add( 5 ).call_target( );
			if( !function )
				continue;

			out = button_call_t{ push.operand< Address >( 1 ), function };
			return true;
		}

		return false;
	}

	namespace {

		// a command's button call, from code of the module that owns it.
		bool command_call( const Module& client, sdk::ICvar* cvar, const char* name, button_call_t& out ) {
			const ConCommand* const command = code_command( cvar, name );
			const Address code = command ? Address{ reinterpret_cast< const void* >( command->m_fnCommandCallback ) }
			                             : Address{ };

			return code && client.contains( code, button_scan_bytes ) &&
			       find_button_call( code, button_scan_bytes, out );
		}

	}

	bool HeldInput::add( const savestates::kept_span_t& span ) noexcept {
		if( m_count == m_spans.size( ) )
			return false;

		m_spans[ m_count++ ] = span;
		return true;
	}

	bool HeldInput::find_buttons( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
	                              sdk::ICvar* cvar ) {
		// KeyDown and KeyUp, from the commands every build has.
		button_call_t down{ };
		button_call_t up{ };

		if( !command_call( modules.m_client, cvar, "+forward", down ) ||
		    !command_call( modules.m_client, cvar, "-forward", up ) )
			return false;

		if( down.m_function == up.m_function || down.m_button != up.m_button )
			return false;

		const std::size_t first = m_count;

		for( std::size_t index = 0; index < held_button_count; ++index ) {
			// the button's own two commands.
			char          name[ 32 ];
			button_call_t press{ };
			button_call_t release{ };
			std::snprintf( name, sizeof( name ), "+%s", held_buttons[ index ] );

			if( !command_call( modules.m_client, cvar, name, press ) )
				continue;

			name[ 0 ] = '-';

			if( !command_call( modules.m_client, cvar, name, release ) )
				continue;

			// they are KeyDown and KeyUp on one kbutton_t in the client's data.
			const bool same_calls = press.m_function == down.m_function && release.m_function == up.m_function;
			if( !same_calls || press.m_button != release.m_button ||
			    !modules.m_client.writable( press.m_button, signatures.kbutton_size ) )
				continue;

			// two names for one button ("+grenade1" and "+zoom_in") keep it once.
			auto* const button = press.m_button.as< std::uint8_t* >( );
			bool        known  = false;
			for( std::size_t span = first; span < m_count && !known; ++span )
				known = m_spans[ span ].m_start == button;

			if( !known && !add( savestates::kept_span_t{ button, signatures.kbutton_size, 0, 1 } ) )
				return false;

			m_kept[ index ] = true;
		}

		return m_count > first;
	}

	bool HeldInput::find( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
	                      sdk::ICvar* cvar, sdk::IInputSystem* input_system, const char*& problem ) {
		m_count = 0;
		m_kept  = { };
		problem = nullptr;

		if( !signatures.input_state_check || !signatures.key_states || !signatures.kbutton_size ) {
			problem =
			    "savestates: keeping the held keys through a load isn't known on this OS; a load lets go of every key";

			return false;
		}

		// the input system's held-button bits, in each of its input states.
		if( !input_system || !modules.m_input_system.find( signatures.input_state_check ) ) {
			problem = "savestates: the input system's key state wasn't found; a load lets go of every key";
			return false;
		}

		auto* const object = reinterpret_cast< std::uint8_t* >( input_system ) + signatures.input_state_buttons;
		add( savestates::kept_span_t{ object, signatures.input_state_button_bytes, signatures.input_state_stride,
		                              signatures.input_state_count } );

		// the engine's key table: each key's flags byte.
		const Address site  = modules.m_engine.find( signatures.key_states );
		const Address flags = site ? site.operand< Address >( signatures.xref_key_states ) : Address{ };
		if( !flags || !modules.m_engine.writable(
		                  flags, ( signatures.key_state_count - 1 ) * signatures.key_state_stride + 1 ) ) {
			m_count = 0;
			problem = "savestates: the engine's key table wasn't found; a load lets go of every key";

			return false;
		}

		add( savestates::kept_span_t{ flags.as< std::uint8_t* >( ), 1, signatures.key_state_stride,
		                              signatures.key_state_count } );

		// the client's buttons.
		if( !find_buttons( modules, signatures, cvar ) ) {
			m_count = 0;
			m_kept  = { };
			problem = "savestates: the client's buttons weren't found; a load lets go of every key";

			return false;
		}

		return true;
	}

}
