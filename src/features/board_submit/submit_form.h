#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// a multipart/form-data body, which the boards take a run and its demo in.
namespace p2sr::board_submit {
	// one part: a field, or a file when it has a file name. what it points to is borrowed.
	struct form_part_t {
		const char* m_name;
		const char* m_file_name;  // null for a field
		const char* m_data;
		std::size_t m_size;
	};

	inline form_part_t form_field( const char* name, const std::string& value ) noexcept {
		return { name, nullptr, value.data( ), value.size( ) };
	}

	// the line between the parts, made from seed. none of their data holds it.
	std::string form_boundary( std::uint64_t seed, const std::vector< form_part_t >& parts );

	std::string form_content_type( const std::string& boundary );
	std::string form_body( const std::string& boundary, const std::vector< form_part_t >& parts );
}
