#pragma once

#include "console_filter.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace p2sr {

	// which of the engine's three print calls (IConsoleDisplayFunc) printed a line.
	enum class console_kind_t : std::uint8_t {
		normal,     // Print: the console's own text colour
		colored,    // ColorPrint: m_color holds the colour
		developer,  // DPrint: developer output
	};

	// one stored line. a printed line longer than the slot continues in the next one, which has m_continued set.
	struct console_line_t {
		static constexpr std::size_t text_capacity{ 240 };

		std::uint64_t  m_sequence;  // 0 for the first line ever stored, counting up
		std::uint32_t  m_color;     // 0xRRGGBB; only for colored
		std::uint16_t  m_length;    // bytes in m_text, without the terminator
		console_kind_t m_kind;
		bool           m_continued;  // the rest of the line before it
		std::uint32_t  m_part;       // how many lines of the same message come before it
		std::uint32_t  m_times;      // how often it was printed in a row; of a long line, its last slot has it
		char           m_text[ text_capacity ];
	};

	// the console's output as a fixed ring of the newest line_capacity lines. the slots are made once, so append( )
	// only copies the text. any thread may append and read: a short lock guards the slots, and revision( ) tells a
	// reader without the lock whether anything changed.
	class ConsoleLog {
	public:
		static constexpr std::size_t line_capacity{ 8192 };

		ConsoleLog( );
		~ConsoleLog( )                             = default;
		ConsoleLog( const ConsoleLog& )            = delete;
		ConsoleLog& operator=( const ConsoleLog& ) = delete;

		// text as printed: '\n' ends a line, and one left open goes on with the next print, in its own colour. control
		// characters but '\t' are dropped, and a line that repeats the one before it is only counted there. a message is
		// all that one print wrote and the indented lines after it: the game prints its settings line by line.
		void append( console_kind_t kind, std::uint32_t color, const char* text ) noexcept;

		// forgets every line (the console's clear).
		void clear( ) noexcept;

		// what the log leaves out from now on, by the whole line. the lines it has already stay.
		void set_filter( std::vector< console_rule_t > rules ) noexcept;

		// bumped by every append and clear.
		std::uint64_t revision( ) const noexcept {
			return m_revision.load( std::memory_order_acquire );
		}

		// the lines stored now.
		std::size_t count( ) const noexcept;

		// calls visit for each line from the newest back to the oldest until it returns false. that happens under the
		// lock, so visit must not print or append, and holds every printing thread up.
		using visit_fn_t = bool ( * )( void* context, const console_line_t& line );
		void visit( visit_fn_t visit, void* context ) const;

	private:
		// the slot the line of that sequence is in.
		console_line_t& slot( std::uint64_t sequence ) const noexcept {
			return m_lines[ static_cast< std::size_t >( sequence % line_capacity ) ];
		}

		std::uint32_t   part_of_new_line( char first ) const noexcept;
		console_line_t& start_line( console_kind_t kind, std::uint32_t color, std::uint32_t part ) noexcept;
		console_line_t& continue_line( console_line_t& full, char next ) noexcept;

		// false when the line was hidden or only counted.
		bool end_line( ) noexcept;
		bool hidden( std::uint64_t first ) noexcept;

		mutable std::mutex                  m_mutex;
		std::unique_ptr< console_line_t[] > m_lines;
		std::uint64_t                       m_oldest{ };  // sequence of the oldest stored line
		std::uint64_t                       m_next{ };    // sequence the next line gets
		bool                                m_open{ };    // the newest line has no '\n' yet
		bool                                m_apart{ };   // a hidden line came after the newest: the next isn't part of it
		ConsoleFilter                       m_filter;
		std::string                         m_whole;  // the line the filter looks at, kept for its memory
		std::atomic< std::uint64_t >        m_revision{ };
	};

}
