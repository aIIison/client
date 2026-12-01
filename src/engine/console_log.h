#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>

namespace p2sr {

	// how a console line was printed: the engine's three print calls
	// (IConsoleDisplayFunc's ColorPrint, Print and DPrint).
	enum class console_kind_t : std::uint8_t {
		normal,     // Print: the console's own text colour
		colored,    // ColorPrint: m_color holds the colour
		developer,  // DPrint: developer output
	};

	// one stored line. a printed line longer than the slot continues in the
	// next one, which has m_continued set.
	struct console_line_t {
		static constexpr std::size_t text_capacity{ 240 };

		std::uint64_t  m_sequence;  // 0 for the first line ever stored, counting up
		std::uint32_t  m_color;     // 0xRRGGBB; only for colored
		std::uint16_t  m_length;    // bytes in m_text, without the terminator
		console_kind_t m_kind;
		bool           m_continued;  // the rest of the line before it
		char           m_text[ text_capacity ];
	};

	// the console's output as a fixed ring of line slots: the newest
	// line_capacity lines, the oldest dropping out. append( ) never allocates
	// (the slots are made once, at construction) and copies the text only;
	// nothing is formatted until a line is shown. any thread may append and
	// read: a short lock guards the slots, and revision( ) tells a reader
	// without the lock whether anything changed.
	class ConsoleLog {
	public:
		static constexpr std::size_t line_capacity{ 8192 };

		ConsoleLog( );
		~ConsoleLog( )                             = default;
		ConsoleLog( const ConsoleLog& )            = delete;
		ConsoleLog& operator=( const ConsoleLog& ) = delete;

		// text as printed: '\n' ends a line, a missing one leaves the line
		// open for the next print (which keeps the open line's colour). '\r'
		// and other control characters but '\t' are dropped.
		void append( console_kind_t kind, std::uint32_t color, const char* text ) noexcept;

		// forgets every line (the console's clear).
		void clear( ) noexcept;

		// bumped by every append and clear.
		std::uint64_t revision( ) const noexcept {
			return m_revision.load( std::memory_order_acquire );
		}

		// the lines stored now.
		std::size_t count( ) const noexcept;

		// calls visit for each line from the newest back to the oldest, under
		// the lock, until it returns false. visit must not print or append:
		// it holds every printing thread up.
		using visit_fn_t = bool ( * )( void* context, const console_line_t& line );
		void visit( visit_fn_t visit, void* context ) const;

	private:
		console_line_t& start_line( console_kind_t kind, std::uint32_t color ) noexcept;

		mutable std::mutex                  m_mutex;
		std::unique_ptr< console_line_t[] > m_lines;
		std::uint64_t                       m_oldest{ };  // sequence of the oldest stored line
		std::uint64_t                       m_next{ };    // sequence the next line gets
		bool                                m_open{ };    // the newest line has no '\n' yet
		std::atomic< std::uint64_t >        m_revision{ };
	};

}
