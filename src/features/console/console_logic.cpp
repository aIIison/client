#include "console_logic.h"

#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace p2sr::console {
	namespace {
		bool continuation( char byte ) noexcept {
			return ( static_cast< unsigned char >( byte ) & 0xC0 ) == 0x80;
		}

		// how many bytes the UTF-8 character starting with lead takes.
		std::size_t character_size( char lead ) noexcept {
			const auto byte = static_cast< unsigned char >( lead );
			return byte >= 0xF0 ? 4 : byte >= 0xE0 ? 3
			                      : byte >= 0xC0   ? 2
			                                       : 1;
		}

		// where the first word of typed ends: at the first blank.
		std::size_t word_length( const char* typed ) noexcept {
			std::size_t length{ };
			while( typed[ length ] && typed[ length ] != ' ' && typed[ length ] != '\t' )
				++length;
			return length;
		}

		bool starts_without_case( const std::string& name, const char* word, std::size_t length ) noexcept {
			if( name.size( ) < length )
				return false;
			for( std::size_t at = 0; at < length; ++at ) {
				if( lowercase( name[ at ] ) != lowercase( word[ at ] ) )
					return false;
			}
			return true;
		}
	}

	// ---- LineEditor -----------------------------------------------------------------

	void LineEditor::clear( ) noexcept {
		m_text[ 0 ] = '\0';
		m_length    = 0;
		m_caret     = 0;
	}

	void LineEditor::set( const char* text ) noexcept {
		clear( );
		insert( text );
	}

	bool LineEditor::insert( const char* text ) noexcept {
		if( !text )
			return false;

		bool inserted{ };
		for( const char* at = text; *at; ) {
			const std::size_t size = character_size( *at );
			std::size_t       have{ 1 };
			while( have < size && at[ have ] && continuation( at[ have ] ) )
				++have;

			// a broken character, a control character or one that doesn't fit is skipped.
			const bool control = static_cast< unsigned char >( *at ) < 0x20 || *at == 0x7F;
			if( have == size && !control && m_length + size < capacity ) {
				std::memmove( m_text + m_caret + size, m_text + m_caret, m_length - m_caret + 1 );
				std::memcpy( m_text + m_caret, at, size );
				m_length += size;
				m_caret += size;
				inserted = true;
			}
			at += have;
		}

		return inserted;
	}

	bool LineEditor::backspace( ) noexcept {
		if( m_caret == 0 )
			return false;

		const std::size_t end = m_caret;
		left( );
		std::memmove( m_text + m_caret, m_text + end, m_length - end + 1 );
		m_length -= end - m_caret;
		return true;
	}

	bool LineEditor::erase( ) noexcept {
		if( m_caret >= m_length )
			return false;

		const std::size_t start = m_caret;
		right( );
		std::memmove( m_text + start, m_text + m_caret, m_length - m_caret + 1 );
		m_length -= m_caret - start;
		m_caret = start;
		return true;
	}

	bool LineEditor::left( ) noexcept {
		if( m_caret == 0 )
			return false;

		--m_caret;
		while( m_caret > 0 && continuation( m_text[ m_caret ] ) )
			--m_caret;
		return true;
	}

	bool LineEditor::right( ) noexcept {
		if( m_caret >= m_length )
			return false;

		++m_caret;
		while( m_caret < m_length && continuation( m_text[ m_caret ] ) )
			++m_caret;
		return true;
	}

	bool LineEditor::home( ) noexcept {
		const bool moved = m_caret != 0;
		m_caret          = 0;
		return moved;
	}

	bool LineEditor::end( ) noexcept {
		const bool moved = m_caret != m_length;
		m_caret          = m_length;
		return moved;
	}

	// ---- paste ----------------------------------------------------------------------

	std::string paste_line( const char* text ) {
		if( !text )
			return { };

		// each line with tabs as spaces and other control characters gone.
		std::vector< std::string > lines( 1 );
		for( const char* at = text; *at; ++at ) {
			const auto character = static_cast< unsigned char >( *at );
			if( character == '\n' || character == '\r' )
				lines.emplace_back( );
			else if( character == '\t' )
				lines.back( ) += ' ';
			else if( character >= 0x20 && character != 0x7F )
				lines.back( ) += *at;
		}

		const std::string* single{ };
		std::string        joined;
		for( const std::string& line : lines ) {
			const std::string trimmed = trim( line );
			if( trimmed.empty( ) )
				continue;
			single = joined.empty( ) ? &line : nullptr;
			if( !joined.empty( ) )
				joined += "; ";
			joined += trimmed;
		}

		// one line keeps its own spacing: it may go in the middle of what's typed.
		return single ? *single : joined;
	}

	// ---- History --------------------------------------------------------------------

	void History::add( const char* line ) {
		const std::string text = trim( line ? line : "" );
		if( !text.empty( ) && ( m_entries.empty( ) || m_entries.back( ) != text ) ) {
			m_entries.push_back( text );
			if( m_entries.size( ) > max_entries )
				m_entries.erase( m_entries.begin( ), m_entries.begin( ) + static_cast< std::ptrdiff_t >( m_entries.size( ) - max_entries ) );
		}
		reset( );
	}

	const char* History::older( ) noexcept {
		if( m_browse == 0 )
			return nullptr;

		--m_browse;
		return m_entries[ m_browse ].c_str( );
	}

	const char* History::newer( ) noexcept {
		if( !browsing( ) )
			return nullptr;

		++m_browse;
		return browsing( ) ? m_entries[ m_browse ].c_str( ) : nullptr;
	}

	std::string History::save( ) const {
		std::string text;
		for( const std::string& entry : m_entries ) {
			text += entry;
			text += '\n';
		}
		return text;
	}

	void History::load( const std::string& text ) {
		m_entries.clear( );
		std::size_t start{ };
		while( start < text.size( ) ) {
			std::size_t end = text.find( '\n', start );
			if( end == std::string::npos )
				end = text.size( );
			add( text.substr( start, end - start ).c_str( ) );
			start = end + 1;
		}
		reset( );
	}

	// ---- Completions ----------------------------------------------------------------

	void Completions::add( const char* name, const char* help, int flags ) {
		if( !name || !name[ 0 ] || ( flags & hidden_flags ) != 0 )
			return;

		m_entries.push_back( { name, help ? trim( help ) : std::string{} } );
	}

	// by name ignoring case, as the engine finds them; a name twice (the
	// list can hold one under two spellings) is kept once.
	void Completions::finish( ) {
		const auto before = []( const command_entry_t& left, const command_entry_t& right ) {
			return std::lexicographical_compare( left.m_name.begin( ), left.m_name.end( ), right.m_name.begin( ), right.m_name.end( ), []( char first, char second ) {
				return lowercase( first ) < lowercase( second );
			} );
		};
		std::stable_sort( m_entries.begin( ), m_entries.end( ), before );
		m_entries.erase( std::unique( m_entries.begin( ), m_entries.end( ),
		                              []( const command_entry_t& left, const command_entry_t& right ) {
			                              return equal_without_case( left.m_name, right.m_name.c_str( ) );
		                              } ),
		                 m_entries.end( ) );
	}

	std::size_t Completions::match( const char* typed, const command_entry_t** out, std::size_t max ) const {
		if( !typed || !out || max == 0 )
			return 0;

		while( *typed == ' ' || *typed == '\t' )
			++typed;
		const std::size_t length = word_length( typed );
		if( length == 0 )
			return 0;

		std::size_t count{ };
		if( typed[ length ] ) {
			for( const command_entry_t& entry : m_entries ) {
				if( entry.m_name.size( ) == length && starts_without_case( entry.m_name, typed, length ) ) {
					out[ count++ ] = &entry;
					break;
				}
			}
			return count;
		}

		for( const command_entry_t& entry : m_entries ) {
			if( count < max && starts_without_case( entry.m_name, typed, length ) )
				out[ count++ ] = &entry;
		}
		for( const command_entry_t& entry : m_entries ) {
			if( count < max && !starts_without_case( entry.m_name, typed, length ) && contains_without_case( entry.m_name.c_str( ), typed ) )
				out[ count++ ] = &entry;
		}
		return count;
	}

	// ---- the log view ---------------------------------------------------------------

	void line_color( const console_line_t& line, char ( &out )[ 8 ] ) noexcept {
		switch( line.m_kind ) {
		case console_kind_t::colored:
			std::snprintf( out, sizeof( out ), "#%06X", static_cast< unsigned >( line.m_color & 0xFFFFFFu ) );
			break;
		case console_kind_t::developer:
			copy_text( out, "#868C96" );
			break;
		default:
			copy_text( out, "#C9CDD3" );
			break;
		}
	}

	namespace {
		struct view_walk_t {
			const view_request_t* m_request;
			row_t*                m_rows;
			std::size_t           m_capacity;
			std::size_t           m_scroll;  // matching lines to skip from the newest
			view_result_t         m_result;
			std::size_t           m_seen;    // matching lines no newer than the anchor
			bool                  m_follow;  // scroll 0 and not anchored to older lines
		};

		bool matches( const console_line_t& line, const char* filter ) noexcept {
			return !filter || !filter[ 0 ] || contains_without_case( line.m_text, filter );
		}

		void format( const console_line_t& line, row_t& row ) noexcept {
			std::size_t length{ };
			for( std::size_t at = 0; at < line.m_length && length + 1 < row_t::text_capacity; ++at ) {
				if( line.m_text[ at ] != '\t' ) {
					row.m_text[ length++ ] = line.m_text[ at ];
					continue;
				}
				// to the next multiple of four columns, counting bytes.
				do
					row.m_text[ length++ ] = ' ';
				while( length % 4 != 0 && length + 1 < row_t::text_capacity );
			}
			row.m_text[ length ] = '\0';
			line_color( line, row.m_color );
			row.m_kind = static_cast< std::int32_t >( line.m_kind );
		}

		bool visit_line( void* context, const console_line_t& line ) {
			auto&                 walk    = *static_cast< view_walk_t* >( context );
			const view_request_t& request = *walk.m_request;
			if( !walk.m_result.m_any ) {
				walk.m_result.m_any    = true;
				walk.m_result.m_newest = line.m_sequence;
			}
			if( !matches( line, request.m_filter ) )
				return true;

			++walk.m_result.m_matching;
			// newer than the anchor while scrolled up: the view stays put, above them.
			if( !walk.m_follow && line.m_sequence > request.m_anchor ) {
				++walk.m_scroll;
				return true;
			}
			if( walk.m_seen++ < walk.m_request->m_scroll )
				return true;
			if( walk.m_result.m_rows < walk.m_capacity )
				format( line, walk.m_rows[ walk.m_result.m_rows++ ] );
			return true;
		}

		view_walk_t walk_log( const ConsoleLog& log, const view_request_t& request, row_t* rows, std::size_t capacity ) {
			view_walk_t walk{ &request, rows, capacity, request.m_scroll, { }, 0, request.m_scroll == 0 || !request.m_anchored };
			log.visit( &visit_line, &walk );
			return walk;
		}
	}

	view_result_t build_view( const ConsoleLog& log, const view_request_t& request, row_t* rows, std::size_t capacity ) {
		view_walk_t walk = walk_log( log, request, rows, capacity );

		// past the top: shown again from the top, a page still in view.
		const std::size_t page       = std::max< std::size_t >( request.m_page, 1 );
		const std::size_t max_scroll = walk.m_result.m_matching > page ? walk.m_result.m_matching - page : 0;
		if( walk.m_scroll > max_scroll ) {
			view_request_t clamped{ request };
			clamped.m_scroll   = max_scroll;
			clamped.m_anchored = false;
			walk               = walk_log( log, clamped, rows, capacity );
			walk.m_scroll      = max_scroll;
		}

		walk.m_result.m_scroll = walk.m_scroll;
		return walk.m_result;
	}

}
