#pragma once

#include "abi.h"
#include "address.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace p2sr::x86 {

	// encode one x86 rel32 branch and pad the displaced span.
	P2SR_FORCEINLINE std::vector< std::uint8_t > relative_branch( Address instruction, Address target,
	                                                              std::uint8_t opcode, size_t size = 5 ) {
		if( !instruction || !target )
			return { };

		if( size < 5 )
			return { };

		// the processor adds a rel32 displacement modulo 2^32, so in a 32-bit
		// process every target is in range and the wrapped difference is the
		// displacement. Linux maps libraries near the top of the address space
		// and the executable low, further apart than a signed 32-bit distance.
		static_assert( sizeof( std::uintptr_t ) == sizeof( std::uint32_t ),
		               "rel32 reaches every address only in a 32-bit process" );
		const std::uint32_t relative = static_cast< std::uint32_t >(
		    static_cast< std::uintptr_t >( target ) - static_cast< std::uintptr_t >( instruction.add( 5 ) ) );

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

	// the bytes of stack arguments a callee pops: the imm16 of the function's
	// first `ret imm16`, which tells overloads of a __thiscall or __stdcall
	// vtable slot apart. -1 when the int3 padding after the function comes
	// first (a cdecl function, or no such ret in its first 0x600 bytes).
	inline int popped_bytes( const void* function ) noexcept {
		const auto* code = static_cast< const std::uint8_t* >( function );
		for( int index = 0; code && index < 0x600; ++index ) {
			if( code[ index ] == 0xc2 && code[ index + 2 ] == 0x00 )
				return code[ index + 1 ];

			if( code[ index ] == 0xcc && code[ index + 1 ] == 0xcc && code[ index + 2 ] == 0xcc )
				break;
		}

		return -1;
	}

	namespace detail {

		// the bytes a ModRM operand takes (ModRM, SIB, displacement). 32-bit
		// addressing has no EIP-relative form, so such an operand means the
		// same wherever the instruction runs.
		inline int modrm_length( const std::uint8_t* modrm ) noexcept {
			const int mod    = modrm[ 0 ] >> 6;
			const int rm     = modrm[ 0 ] & 7;
			int       length = 1;

			if( mod == 3 )
				return length;

			if( rm == 4 ) {
				++length;

				if( mod == 0 && ( modrm[ 1 ] & 7 ) == 5 )
					length += 4;
			}

			if( mod == 1 )
				length += 1;
			else if( mod == 2 || ( mod == 0 && rm == 5 ) )
				length += 4;

			return length;
		}

		// the length of the instruction at code when it runs unchanged
		// anywhere: the usual prologue forms (push/pop, mov/lea/arithmetic on
		// registers and memory, push imm, mov eax <-> [abs]); 0 for branches,
		// returns and anything else.
		inline int movable_instruction( const std::uint8_t* code ) noexcept {
			const std::uint8_t opcode = code[ 0 ];
			if( opcode == 0x64 || opcode == 0x65 ) {
				const int length = movable_instruction( code + 1 );
				return length ? length + 1 : 0;
			}

			if( ( opcode >= 0x40 && opcode <= 0x5f ) || opcode == 0x90 )
				return 1;

			if( opcode >= 0xb0 && opcode <= 0xb7 )
				return 2;

			if( opcode >= 0xb8 && opcode <= 0xbf )
				return 5;

			if( opcode == 0x6a )
				return 2;

			if( opcode == 0x68 || opcode == 0xa1 || opcode == 0xa3 )
				return 5;

			// op r/m, r without an immediate.
			constexpr std::uint8_t register_forms[]{ 0x01, 0x03, 0x09, 0x0b, 0x21, 0x23, 0x29, 0x2b,
			                                         0x31, 0x33, 0x39, 0x3b, 0x85, 0x89, 0x8b, 0x8d };

			for( const std::uint8_t form : register_forms )
				if( opcode == form )
					return 1 + modrm_length( code + 1 );

			// op r/m, imm8 and op r/m, imm32.
			if( opcode == 0x80 || opcode == 0x83 || opcode == 0xc6 )
				return 2 + modrm_length( code + 1 );

			if( opcode == 0x81 || opcode == 0xc7 )
				return 5 + modrm_length( code + 1 );

			// push r/m only.
			if( opcode == 0xff && ( ( code[ 1 ] >> 3 ) & 7 ) == 6 )
				return 1 + modrm_length( code + 1 );

			return 0;
		}

	}

	// how many of a function's first bytes a detour can move: whole
	// instructions that run unchanged anywhere and cover at least minimum
	// bytes, at most maximum. 0 when the function starts otherwise, e.g. with
	// a branch or someone else's hook. for functions no signature covers,
	// such as an OS or third-party export.
	inline std::size_t movable_prologue( const void* function, std::size_t minimum, std::size_t maximum ) noexcept {
		const auto* code   = static_cast< const std::uint8_t* >( function );
		std::size_t length = 0;
		while( code && length < minimum ) {
			const int instruction = detail::movable_instruction( code + length );
			if( !instruction || length + static_cast< std::size_t >( instruction ) > maximum )
				return 0;

			length += static_cast< std::size_t >( instruction );
		}

		return length;
	}

}
