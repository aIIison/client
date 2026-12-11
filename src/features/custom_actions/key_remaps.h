#pragma once

#include <cstdint>
#include <string>
#include <vector>

// the keys a custom action's "Key does..." steps remap while the action is
// on (#1072): a runtime remap in the key hook (KeyReleases' filter), never a
// change to the game's binds, so nothing is written to binds or config.cfg
// and a crash or a quit can't leave a key remapped. A taken key's press runs
// the action as a bind would, "+jump <code>", and its release "-jump <code>".
// A remap only takes a press it saw, so a key already down when the remap
// starts still ends its own bind; ending a remap lets go of what it holds.
// Portable and UI-free; game thread only; the lookup is one pass over the few
// remaps, per key event, and only while one is on.
namespace p2sr::custom_actions {
	class KeyRemaps {
	public:
		// sends a command to the game: "+jump 112".
		using run_fn_t = void ( * )( void* context, const char* command );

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

		bool has( std::uint32_t owner ) const noexcept;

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

		sources_t              m_sources{ };
		std::vector< remap_t > m_remaps;
	};
}
