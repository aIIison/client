#pragma once

#include <filesystem>
#include <string>
#include <system_error>

// what a listing of a folder has to look out for: any program can put a file or folder there that the client can't name
// or open.
namespace p2sr {
	// a path as text, with '/'. empty when it has none: Windows takes names UTF-8 can't hold, with half of a UTF-16
	// pair, and path::u8string( ) throws for them. a listing passes over such a file and goes on.
	std::string path_text( const std::filesystem::path& path );

	// the name of a file or folder for a message. one that isn't text keeps its ASCII characters, with '?' for the others.
	std::string shown_name( const std::filesystem::path& path );

	// why a folder's files can't be listed, or no error. a recursive walk ends at the first such folder, so it asks
	// before it goes in, and passes over it with disable_recursion_pending( ).
	std::error_code listing_error( const std::filesystem::path& folder );
}
