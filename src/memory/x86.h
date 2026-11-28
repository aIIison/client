#pragma once

#include "abi.h"
#include "address.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace p2sr::x86 {

	// encode one x86 rel32 branch and pad the displaced span.
	P2SR_FORCEINLINE std::vector< std::uint8_t > relative_branch( Address instruction, Address target, std::uint8_t opcode, size_t size = 5 ) {
		if( !instruction || !target )
			return { };
		if( size < 5 )
			return { };

		// the processor adds a rel32 displacement modulo 2^32, so in a 32-bit
		// process every target is in range and the wrapped difference is the
		// displacement. Linux maps libraries near the top of the address space
		// and the executable low, further apart than a signed 32-bit distance.
		static_assert( sizeof( std::uintptr_t ) == sizeof( std::uint32_t ), "rel32 reaches every address only in a 32-bit process" );
		const std::uint32_t relative = static_cast< std::uint32_t >( static_cast< std::uintptr_t >( target ) -
		                                                             static_cast< std::uintptr_t >( instruction.add( 5 ) ) );

		std::vector< std::uint8_t > bytes( size, 0x90 );
		bytes[ 0 ] = opcode;

		std::memcpy( bytes.data( ) + 1, &relative, sizeof( relative ) );
		return bytes;
	}

	// encode one x86 near call.
	P2SR_FORCEINLINE std::vector< std::uint8_t > relative_call( Address instruction, Address target, size_t size = 5 ) {
		return relative_branch( instruction, target, 0xe8, size );
	}

	// encode one x86 near jump.
	P2SR_FORCEINLINE std::vector< std::uint8_t > relative_jump( Address instruction, Address target, size_t size = 5 ) {
		return relative_branch( instruction, target, 0xe9, size );
	}

}
