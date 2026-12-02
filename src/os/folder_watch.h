#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// watching folders for changed files, next to os.h like shell.h: on Windows
// ReadDirectoryChangesW, on Linux inotify, each on a thread of the watcher's
// own that sleeps until the OS reports something. the owner reads a count
// of changes from any thread; nothing calls back into the game.
namespace p2sr::os {
	class FolderWatch {
	public:
		// Windows waits on one event per folder and one to stop, and a wait
		// takes 64 at most.
		static constexpr std::size_t max_folders{ 63 };

		FolderWatch( );
		~FolderWatch( );
		FolderWatch( const FolderWatch& )            = delete;
		FolderWatch& operator=( const FolderWatch& ) = delete;

		// watch each folder (UTF-8, '/' separators) and everything under it,
		// a folder made later included; whatever was watched stops first. a
		// folder that doesn't exist or can't be watched is skipped, and so is
		// any past max_folders. false when none is watched.
		bool start( const std::vector< std::string >& folders );

		// stop the thread and close every handle; returns once the thread
		// ended. nothing is counted after it.
		void stop( );

		bool watching( ) const noexcept;

		// how many changes the OS reported since start: a file or folder
		// made, written, renamed or deleted under a watched folder. one save
		// may count several times, and a burst the OS couldn't keep counts
		// once. any thread; 0 when not watching.
		std::uint64_t changes( ) const noexcept;

	private:
		struct impl_t;

		std::unique_ptr< impl_t > m_impl;
	};
}
