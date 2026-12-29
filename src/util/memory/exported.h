#pragma once

#include "function.h"
#include "linux_build.h"

namespace p2sr {

	// something that one of the game's modules exports, by its name there. what both classes below are made of.
	class ExportedName {
	public:
		constexpr ExportedName( find_module_fn_t module, const char* name ) noexcept
		    : m_module{ module }, m_name{ name } {
		}

		constexpr ExportedName( find_module_fn_t module, const char* name_on_windows,
		                        const char* name_on_linux ) noexcept
		    : m_module{ module }, m_name{ os::linux_build ? name_on_linux : name_on_windows } {
		}

		const char* name( ) const noexcept {
			return m_name;
		}

	protected:
		// null when the module doesn't export it, and without a name on this OS.
		template < typename pointer_t >
		pointer_t find( ) const {
			return find_in< pointer_t >( m_module( ) );
		}

		template < typename pointer_t >
		pointer_t find_in( const Module& module ) const {
			return module.export_function< pointer_t >( m_name );
		}

	private:
		find_module_fn_t m_module;
		const char*      m_name;
	};

	// a function.
	template < typename function_t >
	class Exported : public ExportedName {
	public:
		using ExportedName::ExportedName;

		// where it is, or null. it looks each time, so only an install asks.
		function_pointer_t< function_t > operator&( ) const {
			return find< function_pointer_t< function_t > >( );
		}

		// the same before the game is known: then only the caller has the module.
		function_pointer_t< function_t > in( const Module& module ) const {
			return find_in< function_pointer_t< function_t > >( module );
		}
	};

	// a variable.
	template < typename value_t >
	class ExportedGlobal : public ExportedName {
	public:
		using ExportedName::ExportedName;

		// the same.
		value_t* operator&( ) const {
			return find< value_t* >( );
		}
	};

}
