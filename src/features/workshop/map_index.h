#pragma once

#include <cstdint>
#include <map>
#include <string>

// what the client keeps of the workshop maps it saw on this PC, so that their names are there without Steam and each
// map's entities are read once: <user data>/workshop/index.json. A lost file only means asking and reading again.
namespace p2sr::workshop {
	struct index_entry_t {
		std::uint64_t m_item{ };  // its page on the Workshop; 0 while unknown
		std::uint64_t m_author_id{ };
		std::string   m_name;  // these three from Steam; empty until it told them
		std::string   m_author;
		std::string   m_picture;  // an address
		bool          m_coop{ };
	};

	// by the file's number: a new version of a map is another one.
	using index_t = std::map< std::uint64_t, index_entry_t >;

	std::string write_index( const index_t& index );

	// what can be read of it; empty for a broken text.
	index_t read_index( const std::string& text );
}
