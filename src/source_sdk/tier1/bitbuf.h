#pragma once

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// bf_read, under the public SDK's field names (bitbuf.h). the engine hands DispatchUserMessage one that has
	// just started on the message's own bytes (docs/re/coop.md).
	struct bf_read {
		const char*          m_pDebugName;
		bool                 m_bOverflow;
		std::int32_t         m_nDataBits;
		std::uint32_t        m_nDataBytes;
		std::uint32_t        m_nInBufWord;  // the unread bits are at its bottom
		std::int32_t         m_nBitsAvail;
		const std::uint32_t* m_pDataIn;
		const std::uint32_t* m_pBufferEnd;
		const std::uint8_t*  m_pData;
	};

	static_assert( offsetof( bf_read, m_nDataBytes ) == 0x0c, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_nInBufWord ) == 0x10, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_nBitsAvail ) == 0x14, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_pDataIn ) == 0x18, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_pBufferEnd ) == 0x1c, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_pData ) == 0x20, "bf_read ABI changed" );

}
