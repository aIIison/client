#pragma once

#include "demo_stamps.h"
#include "demos.h"
#include "bridge/engine_bridge.h"

#include <string>

namespace p2sr::demos {
	// the demos feature's recorder: the engine bridge records into
	// <user data>/demos/recording, outside the game folder, and Demos moves
	// each finished file into <user data>/demos under its final name. it is
	// also where the demo stamps write: the bridge's recorder
	// data, for every recording the engine makes.
	class EngineDemoRecorder final : public DemoRecorder, public StampSink {
	public:
		void connect( EngineBridge* engine, const std::string& folder ) {
			m_engine = engine;
			m_folder = folder;
		}

		bool start( const char* name ) override;
		void stop( ) override;
		void set_closed_listener( closed_fn_t closed, void* context ) override;

		bool ready( ) override;
		bool write( const void* data, std::size_t size ) override;
		void visit_variables( variable_fn_t visit, void* context ) override;
		void set_variable_listener( variable_fn_t listener, void* context ) override;
		void set_file_listener( const file_listener_t& listener ) override;

	private:
		DemoRecorderData* data( ) const noexcept {
			return m_engine ? m_engine->demo_recorder_data( ) : nullptr;
		}

		// the bridge has one file listener: the stamps' and Demos' in turn,
		// so a closed file's signature is queued before Demos moves it.
		void listen( );
		void file_ready( ) const;
		void file_closed( const char* path, bool continues ) const;

		EngineBridge*   m_engine{ };
		std::string     m_folder;
		file_listener_t m_stamps{ };
		closed_fn_t     m_closed{ };
		void*           m_closed_context{ };
	};
}
