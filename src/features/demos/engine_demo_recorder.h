#pragma once

#include "demos.h"
#include "engine_bridge.h"

#include <string>

namespace p2sr::demos {
	// the demos feature's recorder: the engine bridge records into
	// <user data>/demos/recording, outside the game folder, and Demos moves
	// each finished file into <user data>/demos under its final name.
	class EngineDemoRecorder final : public DemoRecorder {
	public:
		void connect( EngineBridge* engine, const std::string& folder ) {
			m_engine = engine;
			m_folder = folder;
		}

		bool        start( const char* name ) override;
		void        stop( ) override;
		std::string finished_path( const char* name ) override;

	private:
		EngineBridge* m_engine{ };
		std::string   m_folder;
	};
}
