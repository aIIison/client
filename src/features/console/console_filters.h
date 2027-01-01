#pragma once

#include "component.h"
#include "config.h"
#include "console_filter.h"

#include <cstdint>
#include <string>
#include <vector>

// which lines the client's console leaves out: the game's known messages, and what the player's own file says.
namespace p2sr::console {
	// the rules in a filter file: a line has block or allow, a text and maybe an end. SAR's names for the two work too,
	// so its lines can be pasted; anything else is passed over.
	std::vector< console_rule_t > read_rules( const std::string& text );

	// the player's own rules, which decide first, and then the known messages when those are hidden.
	std::vector< console_rule_t > filter_rules( const std::string& own, bool hide_known );

	class ConsoleFilters : public SelfAdding< ConsoleFilters, Component > {
	public:
		static constexpr const char* known_setting{ "console_hide_known" };
		static constexpr const char* own_row{ "console_own_filters" };

		ConsoleFilters( );

		void install( ) override;
		void remove( ) override;

		// the player may have changed their file. game thread, as the console opens.
		void read_own( );

	private:
		bool        add_rows( );
		void        on_change( setting_id_t setting );
		void        open_own( std::int32_t );
		void        apply( );
		std::string own_path( ) const;

		setting_id_t m_known{ invalid_setting };
		std::string  m_own;  // the file's text
	};
}
