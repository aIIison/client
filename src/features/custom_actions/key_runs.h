#pragma once

#include "bridge/command_watch.h"
#include "component.h"
#include "events.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace p2sr::custom_actions {
	// the keys, as the custom actions and the game's binds share them. the actions see a key first; one that runs several
	// commands lets go of all of them; and a Run mode demo records the Action commands a key ran.
	class KeyRuns : public SelfAdding< KeyRuns, Component > {
	public:
		KeyRuns( );

		void install( ) override;

		// the custom actions see the keys only while they have some.
		void filter_keys( bool active );

		// keys run their binds only while the game takes them, not a menu, the console or a chat box.
		bool playing( ) const;

		// the key whose bind ran this command in this frame; an unknown source for none.
		command_asker_t key_source( std::string_view command );

	private:
		// what the custom actions did with a key event, until its frame stamps it.
		struct key_run_t {
			std::int32_t                 m_code{ };
			bool                         m_pressed{ };
			bool                         m_taken{ };  // the game didn't see it
			std::vector< std::uint32_t > m_actions;   // that it ran
		};

		void on_frame( const frame_event_t& event );

		bool      filter_key( std::int32_t code, bool pressed );
		void      key_moved( std::int32_t code, bool pressed, bool stamps );
		key_run_t take_key_run( std::int32_t code, bool pressed );
		void      stamp_key( const key_run_t& run );

		std::vector< key_run_t > m_runs;
	};
}
