#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// whole-file reads and writes for the client's own files. paths are UTF-8 on both OSes (a user name may have any
// letter in it), so these are the way to open one: the C library's fopen and the char* streams read a Windows
// path in the ANSI code page.
namespace p2sr {
	// more than any file the client reads whole: settings, trigger sets,
	// manifests, Steam's library files.
	inline constexpr std::size_t max_read_size{ 16 * 1024 * 1024 };

	// the whole file into out; false, with out empty, when it can't be opened or read, or holds more than max bytes.
	// the file can be renamed or deleted meanwhile, so a worker that reads one is never in another's way.
	bool read_file( const std::string& path, std::string& out, std::size_t max = max_read_size );

	// up to size bytes of the file from offset on into out: fewer when it ends before that. false, with out empty, when
	// it can't be opened or read.
	bool read_file_part( const std::string& path, std::size_t offset, std::size_t size, std::string& out );

	// whether there is a file at path; a folder isn't one.
	bool file_exists( const std::string& path );

	// deletes the file, or a folder with nothing in it. false when it is still there.
	bool remove_file( const std::string& path );

	// one of the client's own files as it starts. an antivirus, or a game still closing after a restart, may hold it
	// for a moment, so a file that is there but doesn't open is tried again for half a second. locked: it still
	// doesn't, and must not be written over.
	enum class own_file_t : std::uint8_t {
		missing,
		read,
		locked
	};

	own_file_t read_own_file( const std::string& path, std::string& out );

	// replaces the file through a temporary and a rename, so a crash mid-write
	// leaves the old file whole.
	bool write_file( const std::string& path, const std::string& text );

	// write_file that also flushes the temporary to disk before the rename and the folder after it, so a power
	// cut leaves the old file or the new one, never an empty one. it waits on the disk, so not per frame.
	bool write_file_durable( const std::string& path, const std::string& text );

	// write_file for a secret: on Linux only the player's own account can read the file, from its first byte on. on
	// Windows the user data folder is already theirs alone.
	bool write_private_file( const std::string& path, const std::string& text );

	// hands a file's first size bytes (all of them when size is larger) to take, piece by piece. false when it can't be
	// opened or read.
	using take_piece_fn_t = void ( * )( void* context, const void* data, std::size_t size );
	bool read_pieces( const std::string& path, take_piece_fn_t take, void* context, std::uint64_t size = UINT64_MAX );

	// the CRC-32 of zlib, VPK entries and SourceAutoRecord's demo checksums;
	// continue a running one by passing it back as crc.
	std::uint32_t crc32( const void* data, std::size_t size, std::uint32_t crc = 0 ) noexcept;

	// the CRC-32 of a file's first size bytes (all of it when size is larger),
	// read in pieces; false when it can't be opened or read.
	bool file_crc32( const std::string& path, std::uint32_t& crc, std::uint64_t size = UINT64_MAX );

	// renames a file the client can't use to <path>.corrupt-<unix time>[-n],
	// so the user keeps it while a fresh one starts. the new path, or empty
	// when it couldn't be moved.
	std::string move_aside( const std::string& path );
}
