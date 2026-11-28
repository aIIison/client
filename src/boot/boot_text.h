#pragma once

#include <string>

// text conversion at the Windows API boundary for the boot step; strings are
// UTF-8 everywhere else. this moves to os/ once task 0.6 (#17) provides it.
namespace p2sr::boot {
	// UTF-8 to UTF-16; invalid input gives an empty string.
	std::wstring to_wide( const std::string& text );

	// UTF-16 to UTF-8.
	std::string to_utf8( const std::wstring& text );

	// UTF-16 to the code page the ...A functions use.
	std::string to_ansi( const std::wstring& text );

	// the system's text for an error code, as UTF-8 without a trailing newline.
	std::string system_error_text( unsigned long code );
}
