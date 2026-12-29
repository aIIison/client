#pragma once

#include "blake3.h"
#include "stamp_format.h"
#include "stamp_messages.h"

#include <cstdint>
#include <string>
#include <vector>

// a demo's messages about the game's files, VPKs and scripts (docs/verification.md): built here from what the client found,
// and read back.
namespace p2sr::demos::stamp {
	// -- the game's files --

	// something the client can say nothing of, or that the game looks in. a plain enum, as its values are the file's bytes.
	enum content_kind_t : std::uint8_t {
		content_file    = 0,
		content_folder  = 1,
		content_root    = 2,  // one of the folders the client starts at
		content_archive = 3,
		content_mounts  = 4,  // the whole list of what the game looks in
	};

	// "file", "folder", "root folder", "archive" or "mounts".
	const char* content_kind_name( std::uint8_t kind ) noexcept;

	struct mount_t {
		content_kind_t m_kind;
		std::string    m_name;
	};

	std::vector< MessageWriter > mounts( const std::vector< mount_t >& items );

	MessageWriter unread( content_kind_t kind, const std::string& name, const char* reason );

	// an entry of a VPK's directory. the CRC-32 is the one the directory gives: the client doesn't check the file against it.
	struct archive_file_t {
		std::string   m_path;
		std::uint32_t m_crc;
	};

	// a VPK, by its directory file.
	struct archive_t {
		std::string                   m_name;
		std::uint32_t                 m_count{ };  // its entries, however many are listed
		blake3_digest_t               m_hash{ };   // of the directory file; zeros when it couldn't be read
		std::string                   m_result;    // which stock one it is, or how much of it is listed
		bool                          m_whole{ };  // a stock one, or every entry is listed
		std::vector< archive_file_t > m_files;     // in the directory's order; none of a stock one's
	};

	// the archive, then its entries.
	std::vector< MessageWriter > archive( const archive_t& archive );

	// what became of the client's look at the files.
	struct file_counts_t {
		std::uint32_t m_files{ };
		std::uint32_t m_files_unread{ };
		std::uint32_t m_folders_unread{ };
		std::uint32_t m_archives{ };
		std::uint32_t m_archives_unread{ };  // without a whole list
	};

	// "complete", "incomplete" (it is through, but some couldn't be read) or "unfinished" (the demo closed before it was).
	MessageWriter files_result( const char* result, const file_counts_t& counts ) noexcept;

	// -- the scripts --

	// a text the game gave a script machine to compile. it may still have been refused.
	struct script_t {
		std::string     m_machine;     // "server 3": who made it, and the client's count of machines
		std::uint32_t   m_number{ };   // in its machine, from 1. one that is missing was the same as one before
		const char*     m_phase{ };    // "loading" or "in the level"
		std::string     m_name;        // the game's name for it; empty for none
		std::uint32_t   m_size{ };
		blake3_digest_t m_hash{ };
		const char*     m_problem{ };  // why it has no hash; empty for one that has
	};

	MessageWriter script( const script_t& script );

	// whether the client hears of the texts; problem: why not, null when it does.
	MessageWriter script_watch( const char* problem ) noexcept;

	// -- reading --

	// one of the messages above, after its type byte. false for another type, or one that doesn't read. a list's items are a
	// line each in the entry's value.
	bool game_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry );

	// what the demo says of the client's look at the files, and of the scripts.
	std::string files_text( const report_t& report );
	std::string scripts_text( const report_t& report );
}
