#pragma once

#include "component.h"

#include <filesystem>

// the engine's demo recorder. Demos records through it, outside the game folder, and it tells the demo stamps and Demos
// of every file the engine opens and closes.
namespace p2sr::demos {
	class EngineDemoRecorder final : public SelfAdding< EngineDemoRecorder, Component > {
	public:
		EngineDemoRecorder( );

		void install( ) override;
		void remove( ) override;

		// records into <user data>/demos/recording, until stop( ). a level change goes on in a new file. false when the
		// game doesn't record.
		bool start( const char* name );
		void stop( );

	private:
		// the engine's files: each goes to the stamps first, so a closed one's signature is queued before Demos moves it.
		void file_ready( ) const;
		void file_closing( bool level_over ) const;
		void file_rewound( ) const;
		void file_closed( const char* path, bool continues ) const;
		void recording_undone( const char* path ) const;
		bool recording_brought_back( const char* path ) const;

		// where Demos' recordings go, and whether a file is there.
		std::filesystem::path folder( ) const;
		bool                  ours( const char* path ) const;
	};
}
