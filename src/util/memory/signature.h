#pragma once

#include "address.h"
#include "linux_build.h"
#include "module.h"
#include "x86.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// a signature as it stands in a declaration: IDA's style, with marks (docs/style.md, "The game's functions in one
// place"). the bytes before | are the ones a hook moves, [ ] is around what it leads to, and [1: ] to [4: ] are around
// other parts of the code that a feature reads.
namespace p2sr {

	// one of the game's modules. a function, as the declarations are there before the game's modules are.
	using find_module_fn_t = Module ( * )( );

	inline constexpr std::size_t max_numbered_marks{ 4 };

	// the bytes in a pair of brackets, as an offset into the signature. none without that mark.
	struct marked_bytes_t {
		std::size_t m_offset{ };
		std::size_t m_size{ };
	};

	// a signature with its marks taken out.
	struct marked_signature_t {
		std::string    m_bytes;
		std::size_t    m_prologue{ };  // how many bytes stand before |; 0 without one
		marked_bytes_t m_lead;         // [ ]

		std::array< marked_bytes_t, max_numbered_marks > m_numbered;  // [1: ] and on
	};

	// the number of the mark that opens here, as in [1: ; 0 for a plain [.
	inline std::size_t mark_number( const char* bracket ) noexcept {
		const char digit = bracket[ 1 ];
		if( digit < '1' || digit >= static_cast< char >( '1' + max_numbered_marks ) || bracket[ 2 ] != ':' )
			return 0;

		return static_cast< std::size_t >( digit - '0' );
	}

	inline marked_signature_t parse_marks( const char* text ) {
		marked_signature_t out;
		marked_bytes_t*    open{ };
		std::size_t        bytes{ };
		bool               in_byte{ };

		for( const char* at = text; at && *at; ++at ) {
			char letter = *at;

			// where a mark stands says what it is about.
			if( letter == '|' )
				out.m_prologue = bytes;
			else if( letter == '[' ) {
				const std::size_t number = mark_number( at );
				open                     = number ? &out.m_numbered[ number - 1 ] : &out.m_lead;
				open->m_offset           = bytes;
				at += number ? 2 : 0;
			}
			else if( letter == ']' && open )
				open->m_size = bytes - open->m_offset;

			// a byte starts after a blank or a mark.
			if( letter == '|' || letter == '[' || letter == ']' )
				letter = ' ';

			if( letter != ' ' && !in_byte )
				++bytes;

			in_byte = letter != ' ';
			out.m_bytes.push_back( letter );
		}

		return out;
	}

	// a marked part of the code a signature found. null when the signature doesn't have that mark.
	struct marked_code_t {
		Address     m_start;
		std::size_t m_size{ };

		// where it leads: the target of a direct call or jump, or the address it is. null for anything else.
		Address lead( ) const noexcept {
			if( m_size == sizeof( std::uintptr_t ) )
				return m_start.operand( 0 );

			if( m_size != x86::branch_size )
				return { };

			const Address called = m_start.call_target( );
			return called ? called : m_start.jump_target( );
		}

		// the number it is, such as the offset of a field.
		template < typename value_t >
		value_t value( ) const noexcept {
			return m_size == sizeof( value_t ) ? m_start.operand< value_t >( 0 ) : value_t{ };
		}
	};

	// what a signature found: where it fits, or what its [ ] leads to. null when it fits nowhere, or in more than one
	// place.
	struct found_signature_t {
		Address     m_address;
		std::size_t m_prologue{ };  // how many of its first bytes a hook moves

		std::array< marked_code_t, max_numbered_marks > m_numbered;

		explicit operator bool( ) const noexcept {
			return m_address;
		}

		// the code in [1: ] and on.
		const marked_code_t& mark( std::size_t number ) const noexcept {
			return m_numbered[ number - 1 ];
		}
	};

	// what a signature that fits at start found. mark is the one its address comes from, or 0 for [ ].
	inline found_signature_t read_marks( const marked_signature_t& signature, Address start, std::size_t mark = 0 ) {
		const auto marked = [ start ]( const marked_bytes_t& bytes ) {
			return marked_code_t{ bytes.m_size ? start.add( bytes.m_offset ) : Address{ }, bytes.m_size };
		};

		found_signature_t out{ start, signature.m_prologue, {} };
		for( std::size_t index = 0; index < max_numbered_marks; ++index )
			out.m_numbered[ index ] = marked( signature.m_numbered[ index ] );

		// the bytes in front of | aren't those of the function that a mark leads to.
		if( mark || signature.m_lead.m_size ) {
			out.m_address  = marked( mark ? signature.m_numbered[ mark - 1 ] : signature.m_lead ).lead( );
			out.m_prologue = 0;
		}

		return out;
	}

	// one signature in one of the game's modules: the same on both OSes, or one for each. nullptr stands for the one of
	// an OS that doesn't have the code.
	class Signature {
	public:
		constexpr Signature( find_module_fn_t module, const char* text ) noexcept : m_module{ module }, m_text{ text } {
		}

		constexpr Signature( find_module_fn_t module, const char* text_on_windows, const char* text_on_linux ) noexcept
		    : m_module{ module }, m_text{ os::linux_build ? text_on_linux : text_on_windows } {
		}

		// the same place in the code, for what [1: ] and on leads to instead of [ ].
		constexpr Signature mark( std::size_t number ) const noexcept {
			Signature out = *this;
			out.m_mark    = number;

			return out;
		}

		// this OS's; null when it has none.
		const char* text( ) const noexcept {
			return m_text;
		}

		Module module( ) const {
			return m_module( );
		}

		// whether this OS has one: without it, what needs it isn't ported.
		bool ported( ) const noexcept {
			return m_text != nullptr;
		}

		// whether the code at an address is the module's and fits.
		bool fits( Address start ) const {
			return fits( start, module( ) );
		}

		// goes through the whole module each time.
		found_signature_t find( ) const {
			return find( module( ) );
		}

		// both, before the game is known: then only the caller has the module.
		bool fits( Address start, const Module& module ) const {
			return ported( ) && module.matches( start, parse_marks( m_text ).m_bytes.c_str( ) );
		}

		found_signature_t find( const Module& module ) const {
			if( !ported( ) )
				return { };

			const marked_signature_t signature = parse_marks( m_text );
			const Address            start     = module.find( signature.m_bytes.c_str( ) );
			return start ? read_marks( signature, start, m_mark ) : found_signature_t{ };
		}

	private:
		find_module_fn_t m_module;
		const char*      m_text;
		std::size_t      m_mark{ };  // the one mark( ) was given; 0: [ ]
	};

}
