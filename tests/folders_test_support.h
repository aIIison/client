#pragma once

// files and folders a listing can't name or open.

#include "linux_build.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace p2sr::tests {
	// a file with a name no text can hold, which only Windows takes: name has half of a UTF-16 pair, L"\xD800". on
	// Linux, where every name is text, it writes nothing.
	inline bool write_unnamed( const std::filesystem::path& folder, const wchar_t* name ) {
		if( os::linux_build )
			return true;

		const std::filesystem::path file = folder / name;
		std::error_code             error;
		std::filesystem::create_directories( file.parent_path( ), error );
		std::ofstream{ file } << "x";

		return std::filesystem::exists( file, error );
	}

	// a folder with one file, which nobody can open. on Windows its path has to be longer than the 260 characters it
	// takes, which only this prefix gets around; on Linux it is without permission. false when it opens all the same,
	// as it does for the root user.
	inline bool make_closed_folder( const std::filesystem::path& path, const char* file,
	                                std::filesystem::path& closed ) {
		closed = os::linux_build ? std::filesystem::path{ } : std::filesystem::path{ "\\\\?\\" };
		closed += std::filesystem::path{ path }.make_preferred( );

		std::error_code error;
		std::filesystem::create_directories( closed, error );
		std::ofstream{ closed / file } << "x";
		if( os::linux_build )
			std::filesystem::permissions( closed, std::filesystem::perms::none, error );

		const std::filesystem::directory_iterator first{ path, error };
		return static_cast< bool >( error );
	}

	// so that the test's folder can be deleted.
	inline void delete_closed_folder( const std::filesystem::path& closed ) {
		std::error_code error;
		if( os::linux_build )
			std::filesystem::permissions( closed, std::filesystem::perms::owner_all, error );

		std::filesystem::remove_all( closed, error );
	}
}
