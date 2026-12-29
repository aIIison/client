#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2sr {

	// what a fix writes its replacement over, in a signature's match: original gets the signature's bytes from offset on,
	// its marks aside, as many as the replacement has. false, with none, when the replacement is empty, runs past the
	// signature's end or meets a wildcard.
	bool signature_patch( const char* signature, std::size_t offset, const std::vector< std::uint8_t >& replacement,
	                      std::vector< std::uint8_t >& original );

}
