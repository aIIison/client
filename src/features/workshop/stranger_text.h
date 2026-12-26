#pragma once

#include <string>

// texts that strangers wrote on the Workshop, made safe to show: no control characters, nothing that turns the direction
// of what follows, no broken bytes.
namespace p2sr::workshop {
	// the text as one line. instead when nothing is left.
	std::string clean_line( const std::string& text, const char* instead );

	// a description or a comment without Steam's formatting tags: a bullet before each entry of a list, only the words of a
	// link, and no picture. brackets that are no tag stay. its line breaks stay too, with at most one empty line in a row,
	// which holds a no-break space, else RmlUi gives it no height.
	std::string plain_text( const std::string& text );
}
