#include "console_capture.h"

#include "console_commands.h"
#include "engine_signatures.h"

#include <new>

namespace p2sr {

	namespace {
		// more entries than the game registers (about 3500); a damaged list
		// can't keep the walk going for ever.
		constexpr std::size_t max_commands{ 32768 };
	}

	ConsoleCapture::~ConsoleCapture( ) {
		remove( );
	}

	bool ConsoleCapture::install( sdk::ICvar* cvar ) {
		if( m_cvar )
			return true;
		if( !cvar || !cvar->valid( ) )
			return false;

		if( !m_log ) {
			m_log.reset( new( std::nothrow ) ConsoleLog{ } );
			if( !m_log )
				return false;
		}

		// IConsoleDisplayFunc's methods, in its VMT order; the function
		// pointers are cast once, at first use.
		static void* const display_vmt[]{
		    reinterpret_cast< void* >( &ColorPrint ),
		    reinterpret_cast< void* >( &Print ),
		    reinterpret_cast< void* >( &DPrint ),
		    reinterpret_cast< void* >( &GetConsoleText ),
		};
		m_display = { display_vmt, this };
		m_cvar    = cvar;
		m_cvar->InstallConsoleDisplayFunc( &m_display );
		return true;
	}

	void ConsoleCapture::remove( ) {
		if( m_cvar )
			m_cvar->RemoveConsoleDisplayFunc( &m_display );
		m_cvar = nullptr;
	}

	void P2SR_THISCALL_HOOK ConsoleCapture::ColorPrint( display_t* self P2SR_EDX, const std::uint8_t* color, const char* text ) {
		if( !self || !self->m_owner->m_log )
			return;

		const std::uint32_t rgb = color ? ( static_cast< std::uint32_t >( color[ 0 ] ) << 16 ) | ( static_cast< std::uint32_t >( color[ 1 ] ) << 8 ) | color[ 2 ] : 0;
		// a missing or fully transparent colour is the console's own.
		const bool colored = color && color[ 3 ] != 0;
		self->m_owner->m_log->append( colored ? console_kind_t::colored : console_kind_t::normal, rgb, text );
	}

	void P2SR_THISCALL_HOOK ConsoleCapture::Print( display_t* self P2SR_EDX, const char* text ) {
		if( self && self->m_owner->m_log )
			self->m_owner->m_log->append( console_kind_t::normal, 0, text );
	}

	void P2SR_THISCALL_HOOK ConsoleCapture::DPrint( display_t* self P2SR_EDX, const char* text ) {
		if( self && self->m_owner->m_log )
			self->m_owner->m_log->append( console_kind_t::developer, 0, text );
	}

	void P2SR_THISCALL_HOOK ConsoleCapture::GetConsoleText( display_t* P2SR_EDX, char* text, std::size_t size ) {
		if( text && size > 0 )
			text[ 0 ] = '\0';
	}

	bool visit_console_commands( sdk::ICvar* cvar, console_command_visit_fn_t visit, void* context ) {
		const std::ptrdiff_t offset = game::portal2_engine_signatures( ).cvar_command_list;
		if( !cvar || !cvar->valid( ) || !visit || offset <= 0 )
			return false;

		const auto* head = *reinterpret_cast< con_command_base_t* const* >( reinterpret_cast< const std::uint8_t* >( cvar ) + offset );
		std::size_t count{ };
		for( const con_command_base_t* command = head; command && count < max_commands; command = command->m_next, ++count ) {
			if( command->m_name && command->m_name[ 0 ] )
				visit( context, command->m_name, command->m_help ? command->m_help : "", command->m_flags );
		}

		return true;
	}

}
