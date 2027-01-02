#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {
	class Report;
}

// the keys a custom action's "Key does..." steps remap while the action is on: in the key hook,
// never in the game's binds, so a crash can't leave a key remapped. a remap only takes a press it
// saw, so a key already down still ends its own bind. game thread only.
namespace p2sr::custom_actions {
	class CustomActions;

	class KeyRemaps {
	public:
		explicit KeyRemaps( CustomActions& actions ) noexcept : m_actions{ actions } {
		}

		// a key does a game action ("+jump") for a custom action, its owner; the newest remap of a key wins.
		void add( std::uint32_t owner, std::int32_t code, const std::string& action );

		// an owner's remaps end; a key it holds down has its action let go of.
		void remove( std::uint32_t owner );

		// every remap ends, letting go of nothing: the client is closing.
		void clear( );

		bool active( ) const noexcept {
			return !m_remaps.empty( );
		}

		void report( Report& report ) const;

		// a key event, by its engine code: true when a remap took it (the
		// game must not see it) and ran the action instead.
		bool event( std::int32_t code, bool pressed );

	private:
		struct remap_t {
			std::uint32_t m_owner;
			std::int32_t  m_code;
			std::string   m_action;  // "+jump"
			bool          m_down;    // its press was taken, its release is due
		};

		void run( const remap_t& remap, bool pressed ) const;

		// a newer remap of the same key wins.
		bool overridden( std::size_t index ) const noexcept;

		CustomActions&         m_actions;
		std::vector< remap_t > m_remaps;
	};
}
