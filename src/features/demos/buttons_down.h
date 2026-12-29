#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace p2sr::demos {
	// the buttons that are down by the commands that ran: "+attack 107" until "-attack 107", or until an "-attack"
	// without a key's code, which lets go of every key's.
	class ButtonsDown {
	public:
		// a "+" or "-" command, with the numbers after its name.
		void ran( std::string_view command ) noexcept;

		// "+attack 107; +forward 33", or "none".
		std::string text( ) const;

	private:
		static constexpr std::size_t max_name{ 48 };

		std::array< std::array< char, max_name >, 24 > m_down{ };
		std::size_t                                    m_count{ };
		bool                                           m_more{ };  // there was no room for one
	};
}
