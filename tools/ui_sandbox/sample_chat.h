#pragma once

#include "coop/chat.h"
#include "config.h"
#include "events.h"
#include "ui.h"

#include <string>

// ui_sandbox --chat: the client's chat over a stand-in for the game's frame, with made-up lines from two players
// and the game. Enter in the box "sends" the line: it comes back as the player's own, as the game would echo it.
namespace p2sr::sandbox {
	class SampleChat {
	public:
		explicit SampleChat( Ui& ui );
		~SampleChat( );
		SampleChat( const SampleChat& )            = delete;
		SampleChat& operator=( const SampleChat& ) = delete;

		// the states: feed, as during play; box, the chat box with a line typed; select, across the box's lines and
		// part of the typed line; fade, the lines stay 2 seconds; partner, a recorded partner saying why it waits and
		// fell.
		bool start( const std::string& state );

		// once per frame: the chat's frame, and now and then a new line.
		void frame( );

	private:
		void run( const char* line );
		void receive_partner_lines( );

		Ui&           m_ui;
		Events        m_events;
		Config        m_config;
		chat::Chat    m_chat;
		std::uint32_t m_frames{ };
		std::string   m_state;
	};
}
