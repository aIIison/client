#pragma once

#include <cstddef>
#include <string>

// text conversion at the Windows API boundary: strings are UTF-8 everywhere
// else, the W functions take UTF-16. Windows-only, for the *_windows.cpp
// files (os/, the boot step, the core's entry); not part of os.h.
namespace p2sr::os {
	// UTF-8 to UTF-16; invalid UTF-8 gives an empty string.
	std::wstring to_wide( const std::string& text );

	// UTF-16 to UTF-8.
	std::string to_utf8( const wchar_t* text, std::size_t length );
	std::string to_utf8( const std::wstring& text );

	// UTF-16 to the code page the A functions use.
	std::string to_ansi( const std::wstring& text );

	// a UTF-8 path with '/' separators to UTF-16 with '\', which the loader
	// functions require; and back.
	std::wstring to_wide_path( const std::string& path );
	std::string  to_utf8_path( const wchar_t* path, std::size_t length );

	// the system's text for an error code (GetLastError), as UTF-8 without a
	// trailing newline: "Access is denied (error 5)".
	std::string system_error_text( unsigned long code );
}
