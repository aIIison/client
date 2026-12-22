#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// .zip archives read in memory: the update check's packages and a
// speedrun.com run's demos.
namespace p2sr::zip {
	// one file of an archive, handed to an entry_fn_t as it is read.
	struct entry_t {
		std::string m_path;  // '/' separated, never absolute or with ..
		std::string m_data;
	};

	// false stops the read.
	using entry_fn_t = bool ( * )( void* context, const entry_t& entry );

	// reads a .zip (stored or deflated entries) one file at a time, checking
	// each entry's CRC-32 and refusing a path that leaves the archive or an
	// entry over max_entry bytes. want, when given, says which paths to
	// unpack; the rest are skipped without inflating them. false with the
	// reason on anything it can't read.
	using want_fn_t = bool ( * )( void* context, const std::string& path );
	bool read( const std::string& archive, entry_fn_t visit, void* context, std::string& problem,
	           std::uint32_t max_entry, want_fn_t want = nullptr );

	// whether bytes start like a zip (a local file header).
	bool looks_like_zip( const void* bytes, std::size_t size ) noexcept;

	// a path inside an archive made safe to join to a folder: '/'
	// separators, no leading ./, nothing absolute, no . or .. parts, no drive
	// letter or stream. false for anything that would leave it.
	bool safe_path( std::string path, std::string& out );

	// raw deflate data into exactly size bytes; false unless it fills them.
	bool inflate_raw( const char* data, std::size_t length, std::string& out, std::uint32_t size );

	// little-endian reads; the caller checks at + 2 or at + 4 fits.
	std::uint32_t u16_at( const std::string& data, std::size_t at ) noexcept;
	std::uint32_t u32_at( const std::string& data, std::size_t at ) noexcept;
}
