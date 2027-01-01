#include "console_log.h"

#include <cstring>
#include <utility>

namespace p2sr {

	namespace {
		// a byte of a UTF-8 character after its first one.
		bool continuation( char byte ) noexcept {
			return ( static_cast< unsigned char >( byte ) & 0xC0 ) == 0x80;
		}

		// how much of a full line stays in its slot when next follows: all of it, or up to the character next is part
		// of, so no character is cut in two.
		std::size_t kept_length( const console_line_t& full, char next ) noexcept {
			if( !continuation( next ) )
				return full.m_length;

			std::size_t split = full.m_length;
			while( split > 0 && full.m_length - split < 3 && continuation( full.m_text[ split - 1 ] ) )
				--split;

			// text without the character's first byte isn't UTF-8 and stays whole.
			const bool first_byte = split > 0 && static_cast< unsigned char >( full.m_text[ split - 1 ] ) >= 0xC0;
			return first_byte ? split - 1 : full.m_length;
		}

		bool same( const console_line_t& left, const console_line_t& right ) noexcept {
			const bool looks = left.m_kind == right.m_kind && left.m_color == right.m_color;
			const bool fits  = left.m_length == right.m_length && left.m_continued == right.m_continued;

			return looks && fits && std::memcmp( left.m_text, right.m_text, left.m_length ) == 0;
		}
	}

	ConsoleLog::ConsoleLog( ) : m_lines{ std::make_unique< console_line_t[] >( line_capacity ) } {
	}

	console_line_t& ConsoleLog::start_line( console_kind_t kind, std::uint32_t color, std::uint32_t part ) noexcept {
		const std::uint64_t sequence = m_next++;

		// the slot of the line line_capacity back is reused: it drops out.
		if( m_next - m_oldest > line_capacity )
			m_oldest = m_next - line_capacity;

		console_line_t& line = slot( sequence );
		line.m_sequence      = sequence;
		line.m_color         = color;
		line.m_length        = 0;
		line.m_kind          = kind;
		line.m_continued     = false;
		line.m_part          = part;
		line.m_times         = 1;
		line.m_text[ 0 ]     = '\0';
		m_open               = true;
		m_apart              = false;

		return line;
	}

	// the place in its message of a line that a print begins with first.
	std::uint32_t ConsoleLog::part_of_new_line( char first ) const noexcept {
		const bool inside = first == ' ' || first == '\t' || first == '{' || first == '}';
		if( !inside || m_apart || m_next == m_oldest )
			return 0;

		// a blank line ends what was before it.
		const console_line_t& before = slot( m_next - 1 );
		return before.m_length > 0 ? before.m_part + 1 : 0;
	}

	// a full line goes on in a slot of its own, in the same colour.
	console_line_t& ConsoleLog::continue_line( console_line_t& full, char next ) noexcept {
		console_line_t& line = start_line( full.m_kind, full.m_color, full.m_part + 1 );
		line.m_continued     = true;

		// a character that next belongs to moves over whole.
		const std::size_t kept = kept_length( full, next );

		for( std::size_t at = kept; at < full.m_length; ++at )
			line.m_text[ line.m_length++ ] = full.m_text[ at ];

		full.m_length       = static_cast< std::uint16_t >( kept );
		full.m_text[ kept ] = '\0';

		return line;
	}

	// whether the filter leaves out the newest line, which starts in the slot first.
	bool ConsoleLog::hidden( std::uint64_t first ) noexcept {
		m_whole.clear( );
		for( std::uint64_t at = first; at < m_next; ++at )
			m_whole.append( slot( at ).m_text, slot( at ).m_length );

		return m_filter.hides( m_whole );
	}

	// the newest line is whole: one that the filter hides goes, and one that repeats the line before it is counted there.
	// the slots of either are free again.
	bool ConsoleLog::end_line( ) noexcept {
		m_open = false;

		// where does it start? a long one has more than one slot.
		std::uint64_t first = m_next - 1;
		while( first > m_oldest && slot( first ).m_continued )
			--first;

		if( hidden( first ) ) {
			m_next  = first;
			m_apart = true;

			return false;
		}

		const std::uint64_t slots = m_next - first;
		const bool          blank = slot( m_next - 1 ).m_length == 0;

		if( blank || first - m_oldest < slots )
			return true;

		for( std::uint64_t at = first; at < m_next; ++at ) {
			if( !same( slot( at - slots ), slot( at ) ) )
				return true;
		}

		++slot( first - 1 ).m_times;
		m_next = first;

		return false;
	}

	void ConsoleLog::append( console_kind_t kind, std::uint32_t color, const char* text ) noexcept {
		if( !text || !*text )
			return;

		// the line the last print left open goes on.
		const std::lock_guard lock{ m_mutex };
		console_line_t*       line = m_open ? &slot( m_next - 1 ) : nullptr;
		std::uint32_t         part{ };

		for( const char* at = text; *at; ++at ) {
			const char character = *at;
			if( character == '\n' ) {
				// an empty line still counts: the console shows blank lines.
				if( !line )
					start_line( kind, color, part );

				if( end_line( ) )
					part = slot( m_next - 1 ).m_part + 1;

				line = nullptr;
				continue;
			}

			// other control characters are dropped.
			if( static_cast< unsigned char >( character ) < 0x20 && character != '\t' )
				continue;

			// a line with room for the character and the terminator.
			if( !line )
				line = &start_line( kind, color, part > 0 ? part : part_of_new_line( character ) );
			else if( line->m_length + 1u >= console_line_t::text_capacity )
				line = &continue_line( *line, character );

			line->m_text[ line->m_length++ ] = character;
			line->m_text[ line->m_length ]   = '\0';
		}

		m_revision.fetch_add( 1, std::memory_order_acq_rel );
	}

	void ConsoleLog::clear( ) noexcept {
		const std::lock_guard lock{ m_mutex };
		m_oldest = m_next;
		m_open   = false;
		m_revision.fetch_add( 1, std::memory_order_acq_rel );
	}

	void ConsoleLog::set_filter( std::vector< console_rule_t > rules ) noexcept {
		const std::lock_guard lock{ m_mutex };
		m_filter.set_rules( std::move( rules ) );
	}

	std::size_t ConsoleLog::count( ) const noexcept {
		const std::lock_guard lock{ m_mutex };
		return static_cast< std::size_t >( m_next - m_oldest );
	}

	void ConsoleLog::visit( visit_fn_t visit, void* context ) const {
		if( !visit )
			return;

		const std::lock_guard lock{ m_mutex };

		for( std::uint64_t sequence = m_next; sequence > m_oldest; --sequence ) {
			if( !visit( context, slot( sequence - 1 ) ) )
				return;
		}
	}

}
