#pragma once

#include "console.h"

#include <cstdarg>
#include <cstdio>
#include <string>

namespace p2sr::tests {
	// what the client prints to the console while this is there, its details too. only one at a time.
	class Printed {
	public:
		~Printed( ) {
			console_connect( nullptr );
			set_console_details( false );
		}

		Printed( ) {
			// what a worker of an earlier test left waiting isn't part of it.
			console_flush( );
			m_text.clear( );
			set_console_details( true );
			console_connect( &keep );
		}

		Printed( const Printed& )            = delete;
		Printed& operator=( const Printed& ) = delete;

		// all of it, each line with its end.
		const std::string& text( ) const {
			// a worker's lines wait for this thread.
			console_flush( );
			return m_text;
		}

		bool has( const char* part ) const {
			return text( ).find( part ) != std::string::npos;
		}

	private:
		static void keep( const char* format, ... ) {
			char    text[ 4096 ];
			va_list arguments;
			va_start( arguments, format );
			std::vsnprintf( text, sizeof( text ), format, arguments );
			va_end( arguments );
			m_text += text;
		}

		static inline std::string m_text;
	};
}
