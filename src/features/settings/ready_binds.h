#pragma once

#include "setting_binds.h"

#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {
	class EngineBridge;
	class Report;
}

namespace p2sr::settings {

	// the keys that change a gameplay setting by themselves, as a demo has them: a verifier sees what one could switch
	// before it is pressed. aliases aren't followed, and custom actions say theirs themselves.
	class ReadyBinds {
	public:
		// asked once a tick while a demo records: the binds are read anew only when one changed.
		void report( const EngineBridge& game, Report& report );

	private:
		struct bind_t {
			bind_kind_t m_kind;
			std::string m_setting;  // "fps_max:60:300" for a number's

			bool operator==( const bind_t& other ) const noexcept {
				return m_kind == other.m_kind && m_setting == other.m_setting;
			}
		};

		void read_binds( const EngineBridge& game );
		void add_part( const std::string& part );

		std::uint32_t         m_hash{ };  // of every key's bind, as m_binds was read
		std::vector< bind_t > m_binds;
	};

}
