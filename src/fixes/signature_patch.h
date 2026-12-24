#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2sr {

	// what a fix writes over a part of a signature's match. original gets the signature's bytes from offset on, its
	// marks aside, and patched the replacement's, which has as many. false, with both empty, when the replacement is
	// empty, runs past the signature's end or meets a wildcard on either side.
	bool signature_patch( const char* signature, std::size_t offset, const char* replacement,
	                      std::vector< std::uint8_t >& original, std::vector< std::uint8_t >& patched );

}
