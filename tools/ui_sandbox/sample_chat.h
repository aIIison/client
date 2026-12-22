#pragma once

#include "coop/chat.h"
#include "config.h"
#include "events.h"
#include "ui.h"

#include <string>

// ui_sandbox --chat [feed|box|select|fade|partner]: the client's chat (#989) over a
// stand-in for the game's frame, with made-up lines from two players and
// the game. feed shows the feed as it is during play; box opens the chat
// box with a line typed; select selects across the box's lines and part of
// the typed line; fade lets the feed's lines stay 2 seconds, so they fade
// while it runs; partner is a recorded partner saying why it waits and fell. Enter in the box "sends" the line: it comes back as the
// player's own line, as the game would echo it.
namespace p2sr::sandbox {
	class SampleChat {
	public:
		explicit SampleChat( Ui& ui );
		~SampleChat( );
		SampleChat( const SampleChat& )            = delete;
		SampleChat& operator=( const SampleChat& ) = delete;

		bool start( const std::string& state );

		// once per frame: the chat's frame, and now and then a new line.
		void frame( );

	private:
		static void run( void* context, const char* line );

		Ui&           m_ui;
		Events        m_events;
		Config        m_config;
		chat::Chat    m_chat;
		std::uint32_t m_frames{ };
		std::string   m_state;
	};
}
