#include "submit_form.h"

#include <algorithm>
#include <cstdio>

// writing a form as RFC 7578 has it.
namespace p2sr::board_submit {
	namespace {
		bool holds( const form_part_t& part, const std::string& text ) {
			const char* end = part.m_data + part.m_size;
			return std::search( part.m_data, end, text.begin( ), text.end( ) ) != end;
		}
	}

	std::string form_boundary( std::uint64_t seed, const std::vector< form_part_t >& parts ) {
		// another number until no part has it in its data.
		for( ;; ++seed ) {
			char text[ 32 ];
			std::snprintf( text, sizeof( text ), "----p2sr%016llx", static_cast< unsigned long long >( seed ) );

			const std::string boundary{ text };
			bool              taken{ };

			for( const form_part_t& part : parts )
				taken = taken || holds( part, boundary );

			if( !taken )
				return boundary;
		}
	}

	std::string form_content_type( const std::string& boundary ) {
		return "multipart/form-data; boundary=" + boundary;
	}

	std::string form_body( const std::string& boundary, const std::vector< form_part_t >& parts ) {
		std::string body;

		for( const form_part_t& part : parts ) {
			body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + part.m_name + "\"";

			if( part.m_file_name )
				body += std::string{ "; filename=\"" } + part.m_file_name + "\"\r\nContent-Type: application/octet-stream";

			body += "\r\n\r\n";
			body.append( part.m_data, part.m_size );
			body += "\r\n";
		}

		return body + "--" + boundary + "--\r\n";
	}
}
