#include "stranger_text.h"

#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>

namespace p2sr::workshop {
	namespace {
		// what stands in place of a broken byte.
		constexpr std::uint32_t broken_character{ 0xFFFD };
		constexpr const char*   broken_text{ "\xEF\xBF\xBD" };

		// line breaks, tabs and the rest of the control characters.
		bool control_character( std::uint32_t character ) noexcept {
			const bool ascii  = character < 0x20 || character == 0x7F;
			const bool latin  = character >= 0x80 && character <= 0x9F;
			const bool breaks = character == 0x2028 || character == 0x2029;

			return ascii || latin || breaks;
		}

		// unseen: no width, or it turns the direction of the text after it.
		bool unseen_character( std::uint32_t character ) noexcept {
			const bool marks    = character >= 0x200B && character <= 0x200F;
			const bool turns    = character >= 0x202A && character <= 0x202E;
			const bool isolates = character >= 0x2060 && character <= 0x206F;

			return marks || turns || isolates || character == 0x061C || character == 0xFEFF;
		}

		bool line_break( std::uint32_t character ) noexcept {
			return character == '\n' || character == 0x2028 || character == 0x2029;
		}
	}

	std::string clean_line( const std::string& text, const char* instead ) {
		std::string line;
		const auto* at = reinterpret_cast< const unsigned char* >( text.c_str( ) );

		while( *at ) {
			const unsigned char* const start     = at;
			const std::uint32_t        character = next_character( at );

			if( unseen_character( character ) )
				continue;

			if( control_character( character ) )
				line += ' ';
			else if( character == broken_character )
				line += broken_text;
			else
				line.append( reinterpret_cast< const char* >( start ), static_cast< std::size_t >( at - start ) );
		}

		line = trim( line );

		return line.empty( ) ? instead : line;
	}

	// -- Steam's formatting tags --

	namespace {
		// what a tag does to the text around it.
		enum class tag_t : std::uint8_t {
			none,     // no tag of Steam's
			style,    // changes how its text looks
			heading,  // a line of its own, away from the text before it
			block,    // its text stands on lines of its own
			entry,    // an entry of a list
			cell,     // a cell of a table's row
			media     // a picture or a video: what is in it is no text
		};

		struct tag_name_t {
			const char* m_name;
			tag_t       m_tag;
		};

		constexpr tag_name_t tag_names[]{
		    { "b", tag_t::style },
		    { "i", tag_t::style },
		    { "u", tag_t::style },
		    { "strike", tag_t::style },
		    { "spoiler", tag_t::style },
		    { "noparse", tag_t::style },
		    { "url", tag_t::style },
		    { "h1", tag_t::heading },
		    { "h2", tag_t::heading },
		    { "h3", tag_t::heading },
		    { "p", tag_t::block },
		    { "hr", tag_t::block },
		    { "list", tag_t::block },
		    { "olist", tag_t::block },
		    { "quote", tag_t::block },
		    { "code", tag_t::block },
		    { "table", tag_t::block },
		    { "tr", tag_t::block },
		    { "*", tag_t::entry },
		    { "th", tag_t::cell },
		    { "td", tag_t::cell },
		    { "img", tag_t::media },
		    { "previewyoutube", tag_t::media },
		};

		tag_t find_tag( const std::string& name ) {
			const auto same  = [ &name ]( const tag_name_t& tag ) { return name == tag.m_name; };
			const auto found = std::find_if( std::begin( tag_names ), std::end( tag_names ), same );

			return found == std::end( tag_names ) ? tag_t::none : found->m_tag;
		}

		// puts words together. what comes between two of them is only noted, and written with the next one, so none of it is
		// left over at either end.
		class PlainWriter {
		public:
			void space( ) {
				if( m_between.empty( ) )
					m_between = " ";
			}

			void next_cell( ) {
				m_between = display::middle_dot;
			}

			// a break of the text itself: two make an empty line, more add nothing. one right after a tag that starts a line
			// is only there to keep the author's text readable.
			void break_line( ) {
				if( !std::exchange( m_line_started, false ) )
					m_breaks = std::min( m_breaks + 1, 2 );
			}

			// what follows starts a line, or comes after an empty one.
			void start_line( bool after_empty = false ) {
				m_breaks       = std::max( m_breaks, after_empty ? 2 : 1 );
				m_line_started = true;
			}

			void start_entry( ) {
				start_line( );
				m_entry = true;
			}

			void write( const char* text, std::size_t length ) {
				if( !m_text.empty( ) )
					write_between( );

				if( m_entry )
					m_text += "\xE2\x80\xA2 ";

				m_text.append( text, length );
				m_between.clear( );
				m_breaks       = 0;
				m_line_started = false;
				m_entry        = false;
			}

			const std::string& text( ) const noexcept {
				return m_text;
			}

		private:
			void write_between( ) {
				if( m_breaks == 0 )
					m_text += m_between;
				else if( m_breaks == 1 )
					m_text += '\n';
				else
					m_text += "\n\xC2\xA0\n";
			}

			std::string m_text;
			std::string m_between;  // on the same line
			int         m_breaks{ };
			bool        m_line_started{ };  // by a tag
			bool        m_entry{ };
		};

		// the place after the tag that starts here; the same place when none does. lower is the text in small letters.
		std::size_t read_tag( const std::string& lower, std::size_t start, PlainWriter& writer ) {
			const bool        closing    = lower.compare( start, 2, "[/" ) == 0;
			const std::size_t name_start = start + ( closing ? 2 : 1 );
			const std::size_t name_end   = lower.find_first_of( "[]= \n", name_start );
			const std::size_t end        = lower.find_first_of( "[]\n", name_start );

			if( end == std::string::npos || lower[ end ] != ']' )
				return start;

			const std::string name = lower.substr( name_start, name_end - name_start );

			switch( find_tag( name ) ) {
			case tag_t::none:
				return start;
			case tag_t::style:
				break;
			case tag_t::heading:
				writer.start_line( !closing );
				break;
			case tag_t::block:
				writer.start_line( );
				break;
			case tag_t::entry:
				if( !closing )
					writer.start_entry( );

				break;
			case tag_t::cell:
				if( !closing )
					writer.next_cell( );

				break;
			case tag_t::media: {
				// without its end only the tag itself goes.
				const std::string last  = "[/" + name + "]";
				const std::size_t close = closing ? std::string::npos : lower.find( last, end );

				if( close != std::string::npos )
					return close + last.size( );

				break;
			}
			}

			return end + 1;
		}
	}

	std::string plain_text( const std::string& text ) {
		const std::string lower = lowercase( text );
		PlainWriter       writer;
		const auto* const first = reinterpret_cast< const unsigned char* >( text.c_str( ) );
		const auto*       at    = first;

		while( *at ) {
			const unsigned char* const start = at;

			if( *at == '[' )
				at = first + read_tag( lower, static_cast< std::size_t >( at - first ), writer );

			if( at != start )
				continue;

			const std::uint32_t character = next_character( at );

			if( unseen_character( character ) )
				continue;

			if( line_break( character ) )
				writer.break_line( );
			else if( character == ' ' || control_character( character ) )
				writer.space( );
			else if( character == broken_character )
				writer.write( broken_text, 3 );
			else
				writer.write( reinterpret_cast< const char* >( start ), static_cast< std::size_t >( at - start ) );
		}

		return writer.text( );
	}
}
