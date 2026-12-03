#pragma once

#include "config.h"
#include "events.h"
#include "fullgame_screen/fullgame_screen.h"
#include "store.h"
#include "ui.h"

#include <array>
#include <string>

// ui_sandbox --fullgame-menu: the Fullgame screen over a throwaway store and
// save folders (in a temp folder, deleted on exit) with a few Single Player
// runs split by chapter and a Container Ride save but no Vault save. Play,
// Practice and Continue say what the game would do. Its resets reached a
// few chapters each, which the stats card's reset map shows (#614).
namespace p2sr::sandbox {
	class SampleFullgameMenu {
	public:
		explicit SampleFullgameMenu( Ui& ui );
		~SampleFullgameMenu( );
		SampleFullgameMenu( const SampleFullgameMenu& )            = delete;
		SampleFullgameMenu& operator=( const SampleFullgameMenu& ) = delete;

		// badge: the --badge state the tag shows; stats: "stats" opens the
		// stats card, "many" too with 1000 attempts; empty: neither.
		bool start( const std::string& badge, const std::string& stats );

	private:
		static bool start_map( void* context, const char* map, bool practice );
		static bool load( void* context, const char* save, bool practice );
		// where the sample's resets ended, as the store will read it (#618).
		static std::size_t reset_segments( void* context, const char* map, const char* category, std::uint32_t* counts, std::size_t capacity );

		Ui&                      m_ui;
		Config                   m_config;
		Store                    m_store;
		Events                   m_events;
		fullgame::FullgameScreen m_screen;
		std::string              m_folder;
		std::string              m_saves;
		std::string              m_run_saves;
		// the sample's resets by the chapters they reached.
		std::array< std::uint32_t, attempts::reset_segment_count > m_resets{ };
		std::size_t                                                m_reset_segments{ };
	};
}
