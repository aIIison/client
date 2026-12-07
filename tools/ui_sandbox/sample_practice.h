#pragma once

#include "config.h"
#include "events.h"
#include "practice_screen/practice_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --practice: the Practice screen, opened at a remembered map in
// chapter 3. Start says what the game would do.
namespace p2sr::sandbox {
	class SamplePractice {
	public:
		explicit SamplePractice( Ui& ui );
		SamplePractice( const SamplePractice& )            = delete;
		SamplePractice& operator=( const SamplePractice& ) = delete;

		// badge: the --badge state the tag shows.
		bool start( const std::string& badge );

	private:
		static bool start_map( void* context, const char* map, bool challenge );

		Ui&                      m_ui;
		Config                   m_config;
		Events                   m_events;
		practice::PracticeScreen m_screen;
	};
}
