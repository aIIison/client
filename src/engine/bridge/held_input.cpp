#include "held_input.h"

#include "client/input.h"
#include "console_commands.h"
#include "engine/keys.h"
#include "game_modules.h"
#include "inputsystem/button_code.h"
#include "inputsystem/input_system.h"
#include "opcodes.h"

#include <cstdint>
#include <cstdio>

namespace p2sr {

	bool find_button_call( Address code, std::size_t length, button_call_t& out ) noexcept {
		constexpr std::size_t push_call{ 10 };  // push imm32, call rel32
		for( std::size_t offset = 0; code && offset + push_call <= length; ++offset ) {
			const Address push = code.add( static_cast< std::ptrdiff_t >( offset ) );
			if( push.at< std::uint8_t >( ) != x86::push_imm32 )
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
			const sdk::ConCommand* const command = code_command( cvar, name );
			const Address                code    = command ? Address{ reinterpret_cast< const void* >( command->m_fnCommandCallback ) }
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

	bool HeldInput::find_buttons( sdk::ICvar* cvar ) {
		const Module client = sdk::client( );

		// KeyDown and KeyUp, from the commands every build has.
		button_call_t down{ };
		button_call_t up{ };

		if( !command_call( client, cvar, "+forward", down ) || !command_call( client, cvar, "-forward", up ) )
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

			if( !command_call( client, cvar, name, press ) )
				continue;

			name[ 0 ] = '-';

			if( !command_call( client, cvar, name, release ) )
				continue;

			// they are KeyDown and KeyUp on one kbutton_t in the client's data.
			const bool same_calls = press.m_function == down.m_function && release.m_function == up.m_function;
			if( !same_calls || press.m_button != release.m_button ||
			    !client.writable( press.m_button, sizeof( sdk::kbutton_t ) ) )
				continue;

			// two names for one button ("+grenade1" and "+zoom_in") keep it once.
			auto* const button = press.m_button.as< std::uint8_t* >( );
			bool        known  = false;
			for( std::size_t span = first; span < m_count && !known; ++span )
				known = m_spans[ span ].m_start == button;

			if( !known && !add( savestates::kept_span_t{ button, sizeof( sdk::kbutton_t ), 0, 1 } ) )
				return false;

			m_kept[ index ] = true;
		}

		return m_count > first;
	}

	bool HeldInput::find( sdk::ICvar* cvar, sdk::IInputSystem* input_system, const char*& problem ) {
		m_count = 0;
		m_kept  = { };
		problem = nullptr;

		// the input system's held-button bits, in each of its input states.
		using bits_t = sdk::held_button_bits_t;
		if( !input_system || !bits_t::code.find( ) ) {
			problem = "savestates: the input system's key state wasn't found; a load lets go of every key";
			return false;
		}

		add( savestates::kept_span_t{ input_system->held_button_bits( ), bits_t::size, bits_t::state_size,
		                              bits_t::states } );

		// the engine's key table: each key's flags byte.
		std::uint8_t* const   flags      = &sdk::first_key_flags;
		constexpr std::size_t flags_span = ( sdk::BUTTON_CODE_LAST - 1 ) * sizeof( sdk::KeyInfo_t ) + 1;
		if( !sdk::engine( ).writable( Address{ flags }, flags_span ) ) {
			m_count = 0;
			problem = "savestates: the engine's key table wasn't found; a load lets go of every key";

			return false;
		}

		add( savestates::kept_span_t{ flags, 1, sizeof( sdk::KeyInfo_t ), sdk::BUTTON_CODE_LAST } );

		// the client's buttons.
		if( !find_buttons( cvar ) ) {
			m_count = 0;
			m_kept  = { };
			problem = "savestates: the client's buttons weren't found; a load lets go of every key";

			return false;
		}

		return true;
	}

}
