#pragma once

#include "signature.h"

namespace p2sr {

	// the method table of one of the game's classes, found by a signature that leads to it, for a class whose objects
	// can't be reached. its functions are named as on an object, but only their slots can be taken:
	//     hook.install< &on_run >( &CDenyCallback::table->Run, engine( ) );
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

		// an object that is nothing but its table. looks for the table each time, so only an install asks.
		const class_t* operator->( ) {
			m_methods = m_signature.find( ).m_address.template as< void** >( );
			return reinterpret_cast< const class_t* >( &m_methods );
		}

		const Signature& signature( ) const noexcept {
			return m_signature;
		}

	private:
		Signature m_signature;
		void**    m_methods{ };
	};

}
