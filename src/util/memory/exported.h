#pragma once

#include "function.h"
#include "linux_build.h"

#include <atomic>

namespace p2sr {

	// something that one of the game's modules exports, by its name there. what the classes below are made of.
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

	// finds a function by its exported name.
	template < typename pointer_t >
	class ExportedFunction : public ExportedName {
	public:
		using ExportedName::ExportedName;

		// where it is, or null. it looks each time, so only an install asks.
		pointer_t operator&( ) const {
			return find< pointer_t >( );
		}

		// the same before the game is known: then only the caller has the module.
		pointer_t in( const Module& module ) const {
			return find_in< pointer_t >( module );
		}

	protected:
		// it is looked for until it is there, as its module may come later. on any thread.
		pointer_t function( ) {
			if( const pointer_t known = m_function.load( std::memory_order_relaxed ) )
				return known;

			const pointer_t found = find< pointer_t >( );
			m_function.store( found, std::memory_order_relaxed );
			return found;
		}

	private:
		std::atomic< pointer_t > m_function{ };
	};

	// one that belongs to no class, as in Export< double( ) >.
	template < typename function_t >
	using Export = GameFunction< function_t, ExportedFunction< function_t* > >;

	// a member function; the object is its first argument.
	template < typename function_t >
	using ExportedMethod = GameFunction< function_t, ExportedFunction< method_pointer_t< function_t > > >;

	// one that is called as those of Windows' own libraries are.
	template < typename function_t >
	using WinApi = GameFunction< function_t, ExportedFunction< winapi_pointer_t< function_t > > >;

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
