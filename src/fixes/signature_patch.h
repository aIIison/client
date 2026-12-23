#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2sr {

	// the bytes a fix rewrites inside a signature's match, from the
	// signatures' text: original is the signature's bytes from offset on, as
	// many as the replacement has, patched the replacement. false, leaving
	// both empty, when the replacement is empty, runs past the signature's
	// end or meets a wildcard on either side.
	bool signature_patch( const char* signature, std::size_t offset, const char* replacement,
	                      std::vector< std::uint8_t >& original, std::vector< std::uint8_t >& patched );

}
