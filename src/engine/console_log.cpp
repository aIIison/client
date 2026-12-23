#include "console_log.h"

namespace p2sr {

	ConsoleLog::ConsoleLog( ) : m_lines{ std::make_unique< console_line_t[] >( line_capacity ) } {
	}

	console_line_t& ConsoleLog::start_line( console_kind_t kind, std::uint32_t color ) noexcept {
		// the slot of the line line_capacity back is reused: it drops out.
		const std::uint64_t sequence = m_next++;

		if( m_next - m_oldest > line_capacity )
			m_oldest = m_next - line_capacity;

		console_line_t& line = m_lines[ static_cast< std::size_t >( sequence % line_capacity ) ];
		line.m_sequence      = sequence;
		line.m_color         = color;
		line.m_length        = 0;
		line.m_kind          = kind;
		line.m_continued     = false;
		line.m_text[ 0 ]     = '\0';
		m_open               = true;

		return line;
	}

	void ConsoleLog::append( console_kind_t kind, std::uint32_t color, const char* text ) noexcept {
		if( !text || !*text )
			return;

		const std::lock_guard lock{ m_mutex };
		console_line_t*       line = m_open ? &m_lines[ static_cast< std::size_t >( ( m_next - 1 ) % line_capacity ) ]
		                                    : nullptr;

		for( const char* at = text; *at; ++at ) {
			const char character = *at;
			if( character == '\n' ) {
				// an empty line still counts: the console shows blank lines.
				if( !line )
					start_line( kind, color );

				m_open = false;
				line   = nullptr;
				continue;
			}

			if( static_cast< unsigned char >( character ) < 0x20 && character != '\t' )
				continue;

			if( !line )
				line = &start_line( kind, color );
			else if( line->m_length + 1u >= console_line_t::text_capacity ) {
				// full: the rest goes on in a slot of its own, in the same
				// colour. a character cut in two moves over whole.
				console_line_t& full  = *line;
				std::size_t     split = full.m_length;

				if( ( static_cast< unsigned char >( character ) & 0xC0 ) == 0x80 ) {
					while( split > 0 && full.m_length - split < 3 &&
					       ( static_cast< unsigned char >( full.m_text[ split - 1 ] ) & 0xC0 ) == 0x80 )
						--split;

					if( split > 0 && static_cast< unsigned char >( full.m_text[ split - 1 ] ) >= 0xC0 )
						--split;
					else
						split = full.m_length;
				}

				line              = &start_line( full.m_kind, full.m_color );
				line->m_continued = true;

				for( std::size_t at_byte = split; at_byte < full.m_length; ++at_byte )
					line->m_text[ line->m_length++ ] = full.m_text[ at_byte ];

				full.m_length        = static_cast< std::uint16_t >( split );
				full.m_text[ split ] = '\0';
			}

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

	std::size_t ConsoleLog::count( ) const noexcept {
		const std::lock_guard lock{ m_mutex };
		return static_cast< std::size_t >( m_next - m_oldest );
	}

	void ConsoleLog::visit( visit_fn_t visit, void* context ) const {
		if( !visit )
			return;

		const std::lock_guard lock{ m_mutex };

		for( std::uint64_t sequence = m_next; sequence > m_oldest; --sequence ) {
			if( !visit( context, m_lines[ static_cast< std::size_t >( ( sequence - 1 ) % line_capacity ) ] ) )
				return;
		}
	}

}
