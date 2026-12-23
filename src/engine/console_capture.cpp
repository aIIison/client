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

	void P2SR_THISCALL_HOOK ConsoleCapture::ColorPrint( display_t* self P2SR_EDX, const std::uint8_t* color,
	                                                    const char* text ) {
		if( !self || !self->m_owner->m_log )
			return;

		const std::uint32_t rgb = color ? ( static_cast< std::uint32_t >( color[ 0 ] ) << 16 ) |
		                                      ( static_cast< std::uint32_t >( color[ 1 ] ) << 8 ) | color[ 2 ]
		                                : 0;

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
		if( !cvar || !cvar->valid( ) || !visit || game::portal2_engine_signatures( ).cvar_command_list <= 0 )
			return false;

		std::size_t count{ };
		for( const ConCommandBase* command = cvar->m_pConCommandList( ); command && count < max_commands;
		     command                       = command->m_pNext, ++count ) {
			if( command->m_pszName && command->m_pszName[ 0 ] )
				visit( context, command->m_pszName, command->m_pszHelpString ? command->m_pszHelpString : "",
				       command->m_nFlags );
		}

		return true;
	}

	bool visit_command_arguments( sdk::ICvar* cvar, const char* line, console_argument_visit_fn_t visit,
	                              void* context ) {
		if( !cvar || !cvar->valid( ) || !line || !visit )
			return false;

		while( *line == ' ' || *line == '\t' )
			++line;

		char        name[ 64 ];
		std::size_t length{ };
		while( line[ length ] && line[ length ] != ' ' && line[ length ] != '\t' && length + 1 < sizeof( name ) ) {
			name[ length ] = line[ length ];
			++length;
		}

		name[ length ] = '\0';

		if( length == 0 || ( line[ length ] != ' ' && line[ length ] != '\t' ) )
			return false;

		// a variable has no completion; what's left is a ConCommand.
		if( cvar->FindVar( name ) )
			return false;

		const auto* command = static_cast< const ConCommand* >( cvar->FindCommandBase( name ) );
		if( !command || ( command->m_callback_flags & ConCommand::has_completion ) == 0 ||
		    ( command->m_callback_flags & ConCommand::callback_interface ) != 0 || !command->m_fnCompletionCallback )
			return false;

		char      lines[ ConCommand::completion_max_items ][ ConCommand::completion_item_length ]{ };
		const int count = command->m_fnCompletionCallback( line, lines );
		for( int index = 0; index < count && index < ConCommand::completion_max_items; ++index ) {
			lines[ index ][ ConCommand::completion_item_length - 1 ] = '\0';

			if( lines[ index ][ 0 ] )
				visit( context, lines[ index ] );
		}

		return true;
	}

}
