#pragma once

#include <cstddef>
#include <cstring>
#include <string>

// handing things to the desktop: a web page to the system browser, a folder to the
// file manager, a text file to the editor, text to and from the clipboard; and where the
// browser saves a download. a program is started and never waited for.
namespace p2sr::os {
	// whether text is a URL open_url accepts: http:// or https://, a host,
	// and nothing the shell could read as more than one argument (no space,
	// quote or control character).
	inline bool web_url( const char* url ) noexcept {
		if( !url )
			return false;

		std::size_t scheme = 0;

		if( std::strncmp( url, "https://", 8 ) == 0 )
			scheme = 8;
		else if( std::strncmp( url, "http://", 7 ) == 0 )
			scheme = 7;

		// a host has to follow.
		if( scheme == 0 || url[ scheme ] == '\0' || url[ scheme ] == '/' )
			return false;

		for( const char* at = url; *at; ++at ) {
			const auto character = static_cast< unsigned char >( *at );
			if( character <= ' ' || character == 0x7F || std::strchr( "\"'\\`", *at ) )
				return false;
		}

		return true;
	}

	// opens a web page in the system browser. false for anything web_url
	// refuses, or when the request couldn't be handed to the desktop.
	bool open_url( const char* url );

	// shows a folder (UTF-8, '/' separators) in the system's file manager.
	// false for a path that isn't an existing folder, or when the request
	// couldn't be handed to the desktop.
	bool open_folder( const char* path );

	// opens a text file (UTF-8 path, '/' separators) in the player's editor. false for a path that isn't an
	// existing file, or when the request couldn't be handed to the desktop.
	bool open_text_file( const char* path );

	// puts UTF-8 text on the system clipboard, in place of what was there.
	// on the game's main thread (SDL's clipboard on Linux asks for it).
	// false when the clipboard couldn't be taken.
	bool copy_text( const char* text );

	// the system clipboard's text as UTF-8, into out. on the game's main
	// thread, like copy_text. false, out emptied, when the clipboard holds no
	// text or couldn't be read.
	bool paste_text( std::string& out );

	// the player's Downloads folder, UTF-8 with '/' separators; empty when the system doesn't say.
	std::string downloads_folder( );
}
