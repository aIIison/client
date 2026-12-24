#pragma once

#include "address.h"
#include "linux_build.h"
#include "module.h"
#include "on_linux.h"
#include "x86.h"

#include <cstddef>
#include <cstdint>
#include <string>

// a signature as it stands in a declaration: IDA's style, with two marks.
//     55 8B EC 51 53 | 8B 5D 08    the bytes before | are the ones a hook moves
//     8B CE [E8 ? ? ? ?] 84 C0     it leads to the function this call goes to
//     C7 06 [? ? ? ?] 89 5E 04     it leads to the address stored there
namespace p2sr {

	// one of the game's modules. a function, as the declarations are there before the game's modules are.
	using find_module_fn_t = Module ( * )( );

	// a signature with its marks taken out.
	struct marked_signature_t {
		std::string m_bytes;
		std::size_t m_prologue{ };   // how many bytes stand before |; 0 without one
		std::size_t m_lead{ };       // where [ ] starts
		std::size_t m_lead_size{ };  // how many bytes are in it; 0 without one
	};

	inline marked_signature_t parse_marks( const char* text ) {
		marked_signature_t out;
		std::size_t        bytes{ };
		bool               in_byte{ };

		for( const char* at = text; at && *at; ++at ) {
			const bool mark = *at == '|' || *at == '[' || *at == ']';

			// where a mark stands says what it is about.
			if( *at == '|' )
				out.m_prologue = bytes;
			else if( *at == '[' )
				out.m_lead = bytes;
			else if( *at == ']' )
				out.m_lead_size = bytes - out.m_lead;

			// a byte starts after a blank or a mark.
			const char letter = mark ? ' ' : *at;
			if( letter != ' ' && !in_byte )
				++bytes;

			in_byte = letter != ' ';
			out.m_bytes.push_back( letter );
		}

		return out;
	}

	// where marked bytes lead: the target of a direct call or jump, or the address they are. null for anything else.
	inline Address follow_lead( Address bytes, std::size_t size ) noexcept {
		if( size == sizeof( std::uintptr_t ) )
			return bytes.operand( 0 );

		if( size != x86::branch_size )
			return { };

		const Address called = bytes.call_target( );
		return called ? called : bytes.jump_target( );
	}

	// what a signature leads to, and how many of its first bytes a hook moves.
	struct found_signature_t {
		Address     m_address;
		std::size_t m_prologue{ };
	};

	// one signature, for both OSes, in one of the game's modules.
	class Signature {
	public:
		constexpr Signature( find_module_fn_t module, const char* text ) noexcept : m_module{ module }, m_text{ text } {
		}

		constexpr Signature( find_module_fn_t module, const char* text, linux_signature_t linux_signature ) noexcept
		    : m_module{ module }, m_text{ os::linux_build ? linux_signature.m_text : text } {
		}

		// this OS's.
		const char* text( ) const noexcept {
			return m_text;
		}

		// goes through the whole module each time. null when the signature fits nowhere, or in more than one place.
		found_signature_t find( ) const {
			const marked_signature_t signature = parse_marks( m_text );
			const Address            found     = m_module( ).find( signature.m_bytes.c_str( ) );

			if( !signature.m_lead_size )
				return { found, signature.m_prologue };

			// the marked bytes in front of | aren't those of the function they lead to.
			return { follow_lead( found.add( signature.m_lead ), signature.m_lead_size ), 0 };
		}

	private:
		find_module_fn_t m_module;
		const char*      m_text;
	};

}
