#pragma once

#include "console_log.h"

#include <string>

// what the console's test files share.
namespace p2sr::tests {
	// log visitor: adds one line and a '|' to the string.
	inline bool join_line( void* context, const console_line_t& line ) {
		auto& text = *static_cast< std::string* >( context );
		text += std::string{ line.m_text, line.m_length } + "|";

		return true;
	}

	// the lines from the newest back, joined with '|'.
	inline std::string newest_lines( const ConsoleLog& log ) {
		std::string out;
		log.visit( &join_line, &out );

		return out;
	}
}
