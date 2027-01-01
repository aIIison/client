#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace p2sr {

	// one rule of the console's filter: the lines with its text are hidden, or shown when it allows them. in both texts
	// a ^ in front stands for the line's start and a $ at the back for its end.
	struct console_rule_t {
		std::string m_text;
		std::string m_end;  // not empty: the rule holds on for the lines after it, up to the first one with this
		bool        m_allow{ };
	};

	// decides which lines of the output the console keeps, as SAR's sar_con_filter does: the first rule that fits a line
	// decides, and a line that none fits stays.
	class ConsoleFilter {
	public:
		void set_rules( std::vector< console_rule_t > rules ) noexcept;

		// every line once, in the order they came: a rule may hold on from an earlier one.
		bool hides( std::string_view line ) noexcept;

	private:
		std::vector< console_rule_t > m_rules;
		const console_rule_t*         m_holding{ };  // the rule that holds on until its end
	};

}
