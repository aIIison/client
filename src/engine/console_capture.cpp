#include "console_capture.h"

#include "console_commands.h"
#include "engine_signatures.h"

#include <new>

namespace p2sr {

	namespace {
		// more entries than the game registers (about 3500); a damaged list can't keep the walk going for ever.
		constexpr std::size_t max_commands{ 32768 };

		bool blank( char character ) noexcept {
			return character == ' ' || character == '\t';
		}

		// the game's completion function of the command named name; null for a variable, and for a command without one or
		// with a callback interface in its place.
		ConCommand::FnCommandCompletionCallback completion_of( sdk::ICvar* cvar, const char* name ) {
			if( cvar->FindVar( name ) )
				return nullptr;

			const auto* command = static_cast< const ConCommand* >( cvar->FindCommandBase( name ) );
			if( !command )
				return nullptr;

			const bool completes          = ( command->m_callback_flags & ConCommand::has_completion ) != 0;
			const bool interface_callback = ( command->m_callback_flags & ConCommand::callback_interface ) != 0;

			return completes && !interface_callback ? command->m_fnCompletionCallback : nullptr;
		}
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

		// IConsoleDisplayFunc's methods, in its VMT order.
		static void* const display_vmt[]{
		    reinterpret_cast< void* >( &ColorPrint ),
		    reinterpret_cast< void* >( &Print ),
		    reinterpret_cast< void* >( &DPrint ),
		    reinterpret_cast< void* >( &GetConsoleText ),
		};

		// from here on every printed line comes to the capture.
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

		std::uint32_t rgb{ };
		if( color )
			rgb = ( static_cast< std::uint32_t >( color[ 0 ] ) << 16 ) |
			      ( static_cast< std::uint32_t >( color[ 1 ] ) << 8 ) | color[ 2 ];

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
		if( !cvar || !cvar->valid( ) || !visit )
			return false;

		if( game::portal2_engine_signatures( ).cvar_command_list <= 0 )
			return false;

		// the list is linked. max_commands ends it if it is damaged.
		const ConCommandBase* command = cvar->m_pConCommandList( );

		for( std::size_t count = 0; command && count < max_commands; ++count, command = command->m_pNext ) {
			const char* name = command->m_pszName;
			const char* help = command->m_pszHelpString;

			if( name && name[ 0 ] )
				visit( context, name, help ? help : "", command->m_nFlags );
		}

		return true;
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

		const ConCommand::FnCommandCompletionCallback completion = completion_of( cvar, name );
		if( !completion )
			return false;

		// what it suggests; a line it filled to the end gets a terminator.
		char      lines[ ConCommand::completion_max_items ][ ConCommand::completion_item_length ]{ };
		const int count = completion( line, lines );

		for( int index = 0; index < count && index < ConCommand::completion_max_items; ++index ) {
			char( &suggested )[ ConCommand::completion_item_length ] = lines[ index ];
			suggested[ ConCommand::completion_item_length - 1 ]      = '\0';

			if( suggested[ 0 ] )
				visit( context, suggested );
		}

		return true;
	}

}
