#include "console_capture.h"

#include "console_commands.h"

#include <new>
#include <utility>

namespace p2sr {

	namespace {
		// more entries than the game registers (about 3500); a damaged list can't keep the walk going for ever.
		constexpr std::size_t max_commands{ 32768 };

		// the game's completion function of the command named name; null for a variable, and for a command without one
		// or with a callback interface in its place.
		sdk::ConCommand::FnCommandCompletionCallback completion_of( sdk::ICvar* cvar, const char* name ) {
			if( cvar->FindVar( name ) )
				return nullptr;

			const auto* command = static_cast< const sdk::ConCommand* >( cvar->FindCommandBase( name ) );
			if( !command )
				return nullptr;

			const bool completes          = command->m_bHasCompletionCallback;
			const bool interface_callback = command->m_bUsingCommandCallbackInterface;

			return completes && !interface_callback ? command->m_fnCompletionCallback : nullptr;
		}
	}

	ConsoleCapture::~ConsoleCapture( ) {
		remove( );
	}

	bool ConsoleCapture::make_log( ) {
		if( !m_log )
			m_log.reset( new( std::nothrow ) ConsoleLog{ } );

		return m_log != nullptr;
	}

	bool ConsoleCapture::install( sdk::ICvar* cvar ) {
		if( m_cvar )
			return true;

		if( !cvar || !cvar->valid( ) )
			return false;

		if( !make_log( ) )
			return false;

		// from here on every printed line comes to the capture.
		m_cvar = cvar;
		m_cvar->InstallConsoleDisplayFunc( &m_display );

		return true;
	}

	void ConsoleCapture::set_filter( std::vector< console_rule_t > rules ) {
		if( make_log( ) )
			m_log->set_filter( std::move( rules ) );
	}

	void ConsoleCapture::remove( ) {
		if( m_cvar )
			m_cvar->RemoveConsoleDisplayFunc( &m_display );

		m_cvar = nullptr;
	}

	void ConsoleCapture::Display::ColorPrint( const std::uint8_t* color, const char* text ) {
		if( !m_owner.m_log )
			return;

		std::uint32_t rgb{ };
		if( color )
			rgb = ( static_cast< std::uint32_t >( color[ 0 ] ) << 16 ) |
			      ( static_cast< std::uint32_t >( color[ 1 ] ) << 8 ) | color[ 2 ];

		// a missing or fully transparent colour is the console's own.
		const bool colored = color && color[ 3 ] != 0;
		m_owner.m_log->append( colored ? console_kind_t::colored : console_kind_t::normal, rgb, text );
	}

	void ConsoleCapture::Display::Print( const char* text ) {
		if( m_owner.m_log )
			m_owner.m_log->append( console_kind_t::normal, 0, text );
	}

	void ConsoleCapture::Display::DPrint( const char* text ) {
		if( m_owner.m_log )
			m_owner.m_log->append( console_kind_t::developer, 0, text );
	}

	void ConsoleCapture::Display::GetConsoleText( char* text, std::size_t size ) const {
		if( text && size > 0 )
			text[ 0 ] = '\0';
	}

	bool visit_console_commands( sdk::ICvar* cvar, console_command_visit_fn_t visit, void* context ) {
		if( !cvar || !cvar->valid( ) || !visit )
			return false;

		const sdk::ConCommandBase* command = cvar->m_pConCommandList( );
		if( !command )
			return false;

		// the list is linked. max_commands ends it if it is damaged.
		for( std::size_t count = 0; command && count < max_commands; ++count, command = command->m_pNext ) {
			const char* name = command->m_pszName;
			const char* help = command->m_pszHelpString;

			if( name && name[ 0 ] )
				visit( context, name, help ? help : "", command->m_nFlags );
		}

		return !command;
	}

	bool visit_command_arguments( sdk::ICvar* cvar, const char* line, console_argument_visit_fn_t visit,
	                              void* context ) {
		if( !cvar || !cvar->valid( ) )
			return false;

		if( !line || !visit )
			return false;

		while( blank( *line ) )
			++line;

		// the command's name: the first word, with a blank after it.
		char        name[ 64 ];
		std::size_t length{ };

		while( line[ length ] && !blank( line[ length ] ) && length + 1 < sizeof( name ) ) {
			name[ length ] = line[ length ];
			++length;
		}

		name[ length ] = '\0';

		if( length == 0 || !blank( line[ length ] ) )
			return false;

		const sdk::ConCommand::FnCommandCompletionCallback completion = completion_of( cvar, name );
		if( !completion )
			return false;

		// what it suggests; a line it filled to the end gets a terminator.
		char      lines[ sdk::COMMAND_COMPLETION_MAXITEMS ][ sdk::COMMAND_COMPLETION_ITEM_LENGTH ]{ };
		const int count = completion( line, lines );

		for( int index = 0; index < count && index < sdk::COMMAND_COMPLETION_MAXITEMS; ++index ) {
			char( &suggested )[ sdk::COMMAND_COMPLETION_ITEM_LENGTH ] = lines[ index ];
			suggested[ sdk::COMMAND_COMPLETION_ITEM_LENGTH - 1 ]      = '\0';

			if( suggested[ 0 ] )
				visit( context, suggested );
		}

		return true;
	}

}
