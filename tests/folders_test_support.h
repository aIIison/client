#pragma once

// files and folders a listing can't name or open, and a disk without room.

#include "linux_build.h"

#include <algorithm>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <locale>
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

	// a file that a listing shows and nobody can read, by the same means; name is its name's start. true when it is so.
	inline bool make_closed_file( const std::filesystem::path& folder, const std::string& name, const char* extension,
	                              std::filesystem::path& closed ) {
		const std::string rest = os::linux_build ? std::string{ } : std::string( 240 - name.size( ), 'n' );

		closed = os::linux_build ? std::filesystem::path{ } : std::filesystem::path{ "\\\\?\\" };
		closed += std::filesystem::path{ folder / ( name + rest + extension ) }.make_preferred( );

		std::error_code error;
		std::filesystem::create_directories( folder, error );
		std::ofstream{ closed } << "x";
		if( os::linux_build )
			std::filesystem::permissions( closed, std::filesystem::perms::none, error );

		return !std::ifstream{ folder / closed.filename( ) };
	}

	// so that the test's folder can be deleted.
	inline void delete_closed_folder( const std::filesystem::path& closed ) {
		std::error_code error;
		if( os::linux_build )
			std::filesystem::permissions( closed, std::filesystem::perms::owner_all, error );

		std::filesystem::remove_all( closed, error );
	}

	// when a full disk turns a file down: as soon as bytes are written, or not before it is closed.
	enum class disk_full_t {
		on_write,
		on_close,
	};

	// every file stream sends its bytes through one of these. this one finds the disk full.
	class FullDiskCodec : public std::codecvt< char, char, std::mbstate_t > {
	public:
		explicit FullDiskCodec( disk_full_t noticed ) : m_noticed{ noticed } {
		}

	protected:
		// else a stream wouldn't use it.
		bool do_always_noconv( ) const noexcept override {
			return false;
		}

		result do_out( std::mbstate_t&, const char* from, const char* from_end, const char*& from_next, char* to,
		               char*, char*& to_next ) const override {
			from_next = from;
			to_next   = to;

			// none of them fits. a stream fails to write them on Windows, and to close its file on Linux, where an error
			// would be an exception.
			if( m_noticed == disk_full_t::on_write )
				return partial;

			// the bytes as they are.
			from_next = from_end;
			to_next   = std::copy( from, from_end, to );

			return ok;
		}

		// what a stream still has to write when it is closed.
		result do_unshift( std::mbstate_t&, char* to, char*, char*& to_next ) const override {
			to_next = to;
			return error;
		}

	private:
		disk_full_t m_noticed;
	};

	// while it lives, the disk is full for every file stream that is made, on any thread.
	class FullDisk {
	public:
		~FullDisk( ) {
			std::locale::global( m_before );
		}

		// the locale deletes its codec.
		explicit FullDisk( disk_full_t noticed )
		    : m_before{ std::locale::global( { std::locale{ }, new FullDiskCodec{ noticed } } ) } {
		}

		FullDisk( const FullDisk& )            = delete;
		FullDisk& operator=( const FullDisk& ) = delete;

	private:
		std::locale m_before;
	};
}
