#pragma once

#include "signature.h"

namespace p2sr {

	// the method table of one of the game's classes, found by a signature that leads to it, for a class whose objects
	// can't be reached. its functions are named as on an object, but only & of them works.
	template < typename class_t >
	class MethodTable {
	public:
		constexpr MethodTable( find_module_fn_t module, const char* signature ) noexcept
		    : m_signature{ module, signature } {
		}

		constexpr MethodTable( find_module_fn_t module, const char* signature,
		                       linux_signature_t linux_signature ) noexcept
		    : m_signature{ module, signature, linux_signature } {
		}

		// a signature that finds the function in this slot, for a function that no other class's table has.
		constexpr MethodTable( find_module_fn_t module, const char* signature, linux_signature_t linux_signature,
		                       int slot ) noexcept
		    : m_signature{ module, signature, linux_signature }, m_slot{ slot } {
		}

		// an object that is nothing but its table. looks for the table each time, so only an install asks.
		const class_t* operator->( ) {
			m_methods = methods( );
			return reinterpret_cast< const class_t* >( &m_methods );
		}

		const Signature& signature( ) const noexcept {
			return m_signature;
		}

	private:
		// null when it isn't found.
		void** methods( ) const {
			const Address found = m_signature.find( ).m_address;
			if( m_slot < 0 )
				return found.as< void** >( );

			void** const entry = m_signature.module( ).unique_slot( found );
			return entry ? entry - m_slot : nullptr;
		}

		Signature m_signature;
		int       m_slot{ -1 };  // of the function the signature finds; -1 when it finds the table itself
		void**    m_methods{ };
	};

}
