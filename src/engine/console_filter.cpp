#include "console_filter.h"

#include "text.h"

#include <utility>

namespace p2sr {

	namespace {
		bool fits( std::string_view pattern, std::string_view line ) noexcept {
			const bool at_start = starts_with( pattern, "^" );
			if( at_start )
				pattern.remove_prefix( 1 );

			const bool at_end = ends_with( pattern, "$" );
			if( at_end )
				pattern.remove_suffix( 1 );

			if( at_start && at_end )
				return line == pattern;

			if( at_start )
				return starts_with( line, pattern );

			if( at_end )
				return ends_with( line, pattern );

			return line.find( pattern ) != std::string_view::npos;
		}
	}

	void ConsoleFilter::set_rules( std::vector< console_rule_t > rules ) noexcept {
		m_rules   = std::move( rules );
		m_holding = nullptr;
	}

	bool ConsoleFilter::hides( std::string_view line ) noexcept {
		// the last line of a rule that holds on is still its own.
		if( m_holding ) {
			const bool hidden = !m_holding->m_allow;
			if( fits( m_holding->m_end, line ) )
				m_holding = nullptr;

			return hidden;
		}

		for( const console_rule_t& rule : m_rules ) {
			if( !fits( rule.m_text, line ) )
				continue;

			if( !rule.m_end.empty( ) && !fits( rule.m_end, line ) )
				m_holding = &rule;

			return !rule.m_allow;
		}

		return false;
	}

}
