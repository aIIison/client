#pragma once

#include "component.h"
#include "demo_stamps.h"
#include "demos.h"
#include "bridge/engine_bridge.h"

#include <filesystem>

// the engine's demo recorder, for Demos and the demo stamps.
namespace p2sr::demos {
	// Demos records through it into <user data>/demos/recording, outside the game folder, and moves each finished
	// file into <user data>/demos under its final name. the stamps write through it into every recording the engine
	// makes.
	class EngineDemoRecorder final : public SelfAdding< EngineDemoRecorder, Component >,
	                                 public DemoRecorder,
	                                 public StampSink {
	public:
		EngineDemoRecorder( ) : SelfAdding{ "demo_recorder", stage_t::demos } {
		}

		// DemoRecorder: Demos' recordings.
		bool start( const char* name ) override;
		void stop( ) override;
		void set_recording_listener( const recording_listener_t& listener ) override;

		// StampSink: the data in every recording.
		bool ready( ) override;
		bool write( const void* data, std::size_t size ) override;
		void visit_variables( variable_fn_t visit, void* context ) override;
		void set_variable_listener( variable_fn_t listener, void* context ) override;
		void set_file_listener( const file_listener_t& listener ) override;

	private:
		DemoRecorderData* data( ) const noexcept {
			return game( ).demo_recorder_data( );
		}

		// the bridge has one file listener: the stamps' and Demos' in turn, so a closed file's signature is queued
		// before Demos moves it.
		void listen( );
		void file_ready( ) const;
		void file_closing( bool level_over ) const;
		void file_rewound( ) const;
		void file_closed( const char* path, bool continues ) const;
		void recording_undone( const char* path ) const;
		bool recording_brought_back( const char* path ) const;

		// where Demos' recordings go, and whether a file is there.
		std::filesystem::path folder( ) const;
		bool                  ours( const char* path ) const;

		// who hears of a file: the stamps, then Demos.
		file_listener_t      m_stamps{ };
		recording_listener_t m_demos{ };
	};
}
