#pragma once

#include "rtti.h"
#include "signature.h"

namespace p2sr {

	// a class's name as its compiler keeps it with the class's method table (rtti.h).
	struct class_name_t {
		const char* m_text;
	};

	constexpr class_name_t class_name( const char* name ) noexcept {
		return { name };
	}

	// the method table of one of the game's classes, for a class whose objects can't be reached. it is found by the
	// class's name or by a signature that leads to it. its functions are named as on an object, but only & of them
	// works.
	template < typename class_t >
	class MethodTable {
	public:
		constexpr MethodTable( find_module_fn_t module, const char* signature ) noexcept
		    : m_signature{ module, signature } {
		}

		constexpr MethodTable( find_module_fn_t module, const char* signature_on_windows,
		                       const char* signature_on_linux ) noexcept
		    : m_signature{ module, signature_on_windows, signature_on_linux } {
		}

		// a signature that finds the function in this slot, for a function that no other class's table has.
		constexpr MethodTable( find_module_fn_t module, const char* signature_on_windows,
		                       const char* signature_on_linux, int slot ) noexcept
		    : m_signature{ module, signature_on_windows, signature_on_linux }, m_slot{ slot } {
		}

		constexpr MethodTable( find_module_fn_t module, class_name_t name_on_windows,
		                       const char* name_on_linux ) noexcept
		    : m_signature{ module, nullptr }, m_class_name{ os::linux_build ? name_on_linux : name_on_windows.m_text } {
		}

		// an object that is nothing but its table. looks for the table each time, so only an install asks.
		const class_t* find( ) {
			return find( m_signature.module( ) );
		}

		// the same before the game is known: then only the caller has the module.
		const class_t* find( const Module& module ) {
			m_methods = methods( module );
			return reinterpret_cast< const class_t* >( &m_methods );
		}

		// the class's object among the module's variables; null when there is none.
		class_t* global_object( ) const {
			const Module module = m_signature.module( );
			return static_cast< class_t* >( rtti::find_global_object( module, methods( module ) ) );
		}

		const class_t* operator->( ) {
			return find( );
		}

		const Signature& signature( ) const noexcept {
			return m_signature;
		}

	private:
		// null when it isn't found.
		void** methods( const Module& module ) const {
			if( m_class_name )
				return rtti::find_vtable( module, m_class_name );

			const Address found = m_signature.find( module ).m_address;
			if( m_slot < 0 )
				return found.as< void** >( );

			void** const entry = module.unique_slot( found );
			return entry ? entry - m_slot : nullptr;
		}

		Signature   m_signature;
		const char* m_class_name{ };  // null: the signature finds the table
		int         m_slot{ -1 };     // of the function the signature finds; -1 when it finds the table itself
		void**      m_methods{ };
	};

}
