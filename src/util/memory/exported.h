#pragma once

#include "function.h"

namespace p2sr {

	// a function that one of the game's modules exports, by its name there.
	template < typename function_t >
	class Exported {
	public:
		using function_fn_t = function_pointer_t< function_t >;

		constexpr Exported( find_module_fn_t module, const char* name ) noexcept : m_module{ module }, m_name{ name } {
		}

		// where it is; null when the module doesn't export it. it looks each time, so only an install asks.
		function_fn_t operator&( ) const {
			return m_module( ).export_function< function_fn_t >( m_name );
		}

	private:
		find_module_fn_t m_module;
		const char*      m_name;
	};

}
