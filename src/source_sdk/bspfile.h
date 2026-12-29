#pragma once

#include "game_state.h"

#include <cstddef>
#include <cstdint>

// a map's file (the public SDK's bspfile.h; docs/re/demo_entity_rules.md).
namespace p2sr::sdk {

	inline constexpr std::uint32_t IDBSPHEADER{ 0x50534256 };  // "VBSP"

	// the versions of a map the engine loads (docs/re/steam_ugc.md). the last is Portal 2's own.
	inline constexpr std::int32_t MINBSPVERSION{ 19 };
	inline constexpr std::int32_t BSPVERSION{ 21 };

	// the parts of the file: how many there are, and the ones we read.
	inline constexpr std::size_t HEADER_LUMPS{ 64 };
	inline constexpr std::size_t LUMP_ENTITIES{ 0 };
	inline constexpr std::size_t LUMP_MODELS{ 14 };

	struct lump_t {
		std::uint32_t fileofs;
		std::uint32_t filelen;
		std::int32_t  version;
		std::uint32_t uncompressedSize;  // 0 for a part that isn't compressed
	};

	struct BSPHeader_t {
		std::uint32_t ident;
		std::int32_t  m_nVersion;
		lump_t        lumps[ HEADER_LUMPS ];
		std::int32_t  mapRevision;
	};
	static_assert( sizeof( BSPHeader_t ) == 1036, "BSPHeader_t ABI changed" );

	// one of LUMP_MODELS: a brush model.
	struct dmodel_t {
		vector_t     mins;
		vector_t     maxs;
		vector_t     origin;
		std::int32_t headnode;
		std::int32_t firstface;
		std::int32_t numfaces;
	};
	static_assert( sizeof( dmodel_t ) == 48, "dmodel_t ABI changed" );

}
