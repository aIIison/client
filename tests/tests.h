#pragma once

#include <cstddef>
#include <vector>

namespace p2sr::tests {
	// one named check; it returns false on failure and never throws.
	struct test_t {
		const char* m_name;
		bool ( *m_run )( );
	};

	struct test_table_t {
		const test_t* m_tests;
		std::size_t   m_count;
	};

	// every test file's table.
	inline std::vector< test_table_t >& test_tables( ) {
		static std::vector< test_table_t > tables;
		return tables;
	}

	// a test file ends with one of these, which adds its table: const add_tests_t add{ tests };
	struct add_tests_t {
		template < std::size_t count >
		explicit add_tests_t( const test_t ( &tests )[ count ] ) {
			test_tables( ).push_back( { tests, count } );
		}
	};
}
