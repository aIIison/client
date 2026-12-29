#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// a log that stays open. opening and closing it around each line let Windows hold that line up, and with it the frame
// that wrote it: usually for nothing, now and then for 130 ms.
namespace p2sr::os {
	// append-only and shared: the boot step and the core write to the same log, and anyone may read, move or delete it.
	// whoever writes needn't be past the globals' constructors, and may be one of the last at the exit: it is never
	// closed, as the process's end does that.
	class LogFile {
	public:
		constexpr LogFile( ) noexcept = default;

		// opens the file at a UTF-8 path, and makes it when there is none. one that is open stays. false when it can't.
		bool open( const std::string& path );

		// any thread, a whole line at a time. nothing until it is open.
		void write( const char* line, std::size_t length ) const noexcept;

	private:
		static constexpr std::intptr_t closed{ -1 };

		std::intptr_t m_file{ closed };  // the OS's handle
	};
}
