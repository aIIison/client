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
// saw, so a key already down still ends its own bind. portable; game thread only.
namespace p2sr::custom_actions {
	class KeyRemaps {
	public:
		// sends an owner's command to the game: "+jump 112".
		using run_fn_t = void ( * )( void* context, std::uint32_t owner, const char* command );

		// called when the first remap comes on and the last one goes off.
		using active_fn_t = void ( * )( void* context, bool active );

		struct sources_t {
			run_fn_t    m_run;
			active_fn_t m_active;  // may be null
			void*       m_context;
		};

		void set_sources( const sources_t& sources ) noexcept {
			m_sources = sources;
		}

		// a key does a game action ("+jump") for an owner; the newest remap
		// of a key wins.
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

		sources_t              m_sources{ };
		std::vector< remap_t > m_remaps;
	};
}
