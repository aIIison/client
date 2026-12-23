// the console's plain data: the line editor, the history, completion, and the output's view and
// selection.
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
			if( byte >= 0xF0 )
				return 4;
			if( byte >= 0xE0 )
				return 3;

			return byte >= 0xC0 ? 2 : 1;
		}

		// where the first word of typed ends: at the first blank.
		std::size_t word_length( const char* typed ) noexcept {
			std::size_t length{ };
			while( typed[ length ] && typed[ length ] != ' ' && typed[ length ] != '\t' )
				++length;

			return length;
		}

		// an empty or null filter lets every line through.
		bool matches( const console_line_t& line, const char* filter ) noexcept {
			return !filter || !filter[ 0 ] || contains_without_case( line.m_text, filter );
		}
	}

	// -- the line editor --

	void LineEditor::clear( ) noexcept {
		m_text[ 0 ] = '\0';
		m_length    = 0;
		m_caret     = 0;
		m_anchor    = 0;
	}

	void LineEditor::set( const char* text ) noexcept {
		clear( );
		insert( text );
	}

	bool LineEditor::insert( const char* text ) noexcept {
		if( !text || !text[ 0 ] )
			return false;

		// one whole character at a time, as far as they fit.
		bool inserted = erase_selection( );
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

		m_anchor = m_caret;

		return inserted;
	}

	bool LineEditor::backspace( ) noexcept {
		if( erase_selection( ) )
			return true;
		if( m_caret == 0 )
			return false;

		// the bytes after the character move down over it.
		const std::size_t end = m_caret;
		step_left( );
		std::memmove( m_text + m_caret, m_text + end, m_length - end + 1 );
		m_length -= end - m_caret;
		m_anchor = m_caret;

		return true;
	}

	bool LineEditor::erase( ) noexcept {
		if( erase_selection( ) )
			return true;
		if( m_caret >= m_length )
			return false;

		// the bytes after the character move down over it.
		const std::size_t start = m_caret;
		step_right( );
		std::memmove( m_text + start, m_text + m_caret, m_length - m_caret + 1 );
		m_length -= m_caret - start;
		m_caret  = start;
		m_anchor = start;

		return true;
	}

	bool LineEditor::step_left( ) noexcept {
		if( m_caret == 0 )
			return false;

		--m_caret;
		while( m_caret > 0 && continuation( m_text[ m_caret ] ) )
			--m_caret;

		return true;
	}

	bool LineEditor::step_right( ) noexcept {
		if( m_caret >= m_length )
			return false;

		++m_caret;
		while( m_caret < m_length && continuation( m_text[ m_caret ] ) )
			++m_caret;

		return true;
	}

	bool LineEditor::moved( bool moved, bool extend ) noexcept {
		if( !extend ) {
			moved    = moved || m_anchor != m_caret;
			m_anchor = m_caret;
		}

		return moved;
	}

	bool LineEditor::left( bool extend ) noexcept {
		if( !extend && selected( ) ) {
			m_caret = selection_start( );
			return moved( true, false );
		}

		return moved( step_left( ), extend );
	}

	bool LineEditor::right( bool extend ) noexcept {
		if( !extend && selected( ) ) {
			m_caret = selection_end( );
			return moved( true, false );
		}

		return moved( step_right( ), extend );
	}

	bool LineEditor::word_left( bool extend ) noexcept {
		const std::size_t from = m_caret;
		while( m_caret > 0 && m_text[ m_caret - 1 ] == ' ' )
			--m_caret;

		while( m_caret > 0 && m_text[ m_caret - 1 ] != ' ' )
			--m_caret;

		return moved( m_caret != from, extend );
	}

	bool LineEditor::word_right( bool extend ) noexcept {
		const std::size_t from = m_caret;
		while( m_caret < m_length && m_text[ m_caret ] != ' ' )
			++m_caret;

		while( m_caret < m_length && m_text[ m_caret ] == ' ' )
			++m_caret;

		return moved( m_caret != from, extend );
	}

	bool LineEditor::home( bool extend ) noexcept {
		const bool at_start = m_caret == 0;
		m_caret             = 0;

		return moved( !at_start, extend );
	}

	bool LineEditor::end( bool extend ) noexcept {
		const bool at_end = m_caret == m_length;
		m_caret           = m_length;

		return moved( !at_end, extend );
	}

	void LineEditor::place( std::size_t offset, bool extend ) noexcept {
		m_caret = offset < m_length ? offset : m_length;
		while( m_caret > 0 && continuation( m_text[ m_caret ] ) )
			--m_caret;

		moved( true, extend );
	}

	void LineEditor::select_all( ) noexcept {
		m_anchor = 0;
		m_caret  = m_length;
	}

	std::string LineEditor::selection( ) const {
		return { m_text + selection_start( ), selection_end( ) - selection_start( ) };
	}

	bool LineEditor::erase_selection( ) noexcept {
		if( !selected( ) )
			return false;

		const std::size_t start = selection_start( );
		const std::size_t end   = selection_end( );
		std::memmove( m_text + start, m_text + end, m_length - end + 1 );
		m_length -= end - start;
		m_caret  = start;
		m_anchor = start;

		return true;
	}

	void view_field( const LineEditor& editor, field_view_t& view ) noexcept {
		const std::size_t start = editor.selection_start( );

		const std::size_t end = editor.selection_end( );
		copy_text( view.m_before, sizeof( view.m_before ), editor.text( ), start );
		copy_text( view.m_marked, sizeof( view.m_marked ), editor.text( ) + start, end - start );
		copy_text( view.m_after, sizeof( view.m_after ), editor.text( ) + end );

		view.m_caret_first = editor.caret( ) == start && start != end;
	}

	// -- paste --

	std::string paste_line( const char* text, const char* separator ) {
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

		// the lines with something in them, joined.
		const std::string* single{ };
		std::string        joined;

		for( const std::string& line : lines ) {
			const std::string trimmed = trim( line );
			if( trimmed.empty( ) )
				continue;

			single = joined.empty( ) ? &line : nullptr;
			if( !joined.empty( ) )
				joined += separator ? separator : "; ";

			joined += trimmed;
		}

		// one line keeps its own spacing: it may go in the middle of what's typed.
		return single ? *single : joined;
	}

	// -- the history --

	void History::add( const char* line ) {
		const std::string text   = trim( line ? line : "" );
		const bool        repeat = !m_entries.empty( ) && m_entries.back( ) == text;

		// the oldest makes room.
		if( !text.empty( ) && !repeat ) {
			m_entries.push_back( text );
			if( m_entries.size( ) > max_entries )
				m_entries.erase( m_entries.begin( ) );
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

		// one command per line.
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

	// -- completion --

	void Completions::add( const char* name, const char* help, int flags ) {
		if( !name || !name[ 0 ] || ( flags & hidden_flags ) != 0 )
			return;

		m_entries.push_back( { name, help ? trim( help ) : std::string{} } );
	}

	namespace {
		bool name_before( const command_entry_t& left, const command_entry_t& right ) {
			return std::lexicographical_compare(
			    left.m_name.begin( ), left.m_name.end( ), right.m_name.begin( ), right.m_name.end( ),
			    []( char first, char second ) { return lowercase( first ) < lowercase( second ); } );
		}

		bool same_name( const command_entry_t& left, const command_entry_t& right ) {
			return equal_without_case( left.m_name, right.m_name.c_str( ) );
		}

		// the matches Completions::match lists: those after the skipped ones, until it is full.
		struct match_list_t {
			const command_entry_t** m_out;
			std::size_t             m_max;
			std::size_t             m_skip;
			std::size_t             m_count;

			// false once it is full.
			bool add( const command_entry_t& entry ) {
				if( m_skip > 0 ) {
					--m_skip;
					return true;
				}

				m_out[ m_count++ ] = &entry;
				return m_count < m_max;
			}
		};
	}

	// by name ignoring case, as the engine finds them; a name twice (the list can hold one under two
	// spellings) is kept once.
	void Completions::finish( ) {
		std::stable_sort( m_entries.begin( ), m_entries.end( ), name_before );

		const auto repeats = std::unique( m_entries.begin( ), m_entries.end( ), same_name );
		m_entries.erase( repeats, m_entries.end( ) );
	}

	template < typename visit_t >
	void Completions::each_match( const char* typed, visit_t&& visit ) const {
		if( !typed )
			return;

		// the word it starts with.
		while( *typed == ' ' || *typed == '\t' )
			++typed;

		const std::size_t length = word_length( typed );

		// arguments follow: only the command itself.
		if( typed[ length ] ) {
			for( const command_entry_t& entry : m_entries ) {
				if( entry.m_name.size( ) == length && starts_without_case( entry.m_name.c_str( ), typed, length ) ) {
					visit( entry );
					return;
				}
			}

			return;
		}

		// names that start with the word, then names that contain it.
		for( const command_entry_t& entry : m_entries ) {
			if( starts_without_case( entry.m_name.c_str( ), typed, length ) && !visit( entry ) )
				return;
		}

		for( const command_entry_t& entry : m_entries ) {
			const char* name     = entry.m_name.c_str( );
			const bool  contains = !starts_without_case( name, typed, length ) && contains_without_case( name, typed );
			if( contains && !visit( entry ) )
				return;
		}
	}

	std::size_t Completions::match( const char* typed, const command_entry_t** out, std::size_t max,
	                                std::size_t first ) const {
		if( !out || max == 0 )
			return 0;

		match_list_t list{ out, max, first, 0 };
		each_match( typed, [ &list ]( const command_entry_t& entry ) { return list.add( entry ); } );

		return list.m_count;
	}

	std::size_t Completions::total( const char* typed ) const {
		std::size_t count{ };
		each_match( typed, [ &count ]( const command_entry_t& ) { return ++count > 0; } );

		return count;
	}

	namespace {
		const char* skip_blanks( const char* text ) noexcept {
			while( *text == ' ' || *text == '\t' )
				++text;

			return text;
		}

		// the last command of a line: what follows the last ';' outside quotes.
		const char* last_command( const char* line ) noexcept {
			const char* start  = line;
			bool        quoted = false;

			for( const char* at = line; *at; ++at ) {
				if( *at == '"' )
					quoted = !quoted;
				else if( *at == ';' && !quoted )
					start = at + 1;
			}

			return skip_blanks( start );
		}

		bool first_word_is( const char* text, const char* word ) noexcept {
			const std::size_t length = std::strlen( word );

			return word_length( text ) == length && starts_without_case( text, word );
		}

		completes_t name_or_arguments( const char* command ) noexcept {
			return command[ word_length( command ) ] ? completes_t::arguments : completes_t::command;
		}

		// where the key at key ends, a closing quote included; null while it is still typed.
		const char* key_end( const char* key ) noexcept {
			const bool  quoted = key[ 0 ] == '"';
			const char* end    = quoted ? std::strchr( key + 1, '"' ) : key + word_length( key );
			if( !end )
				return nullptr;

			if( quoted )
				++end;

			return *end ? end : nullptr;
		}
	}

	completing_t completing( const char* typed ) noexcept {
		completing_t part{ };
		if( !typed )
			return part;

		const char* command = last_command( typed );
		part.m_kind         = name_or_arguments( command );
		part.m_start        = static_cast< std::size_t >( command - typed );

		// is it a bind, past its own name?
		const bool bind = first_word_is( command, "bind" );
		if( part.m_kind != completes_t::arguments || ( !bind && !first_word_is( command, "unbind" ) ) )
			return part;

		// its key first.
		const char* key = skip_blanks( command + word_length( command ) );
		const char* end = key_end( key );
		if( !end ) {
			part.m_kind  = bind ? completes_t::key : completes_t::bound_key;
			part.m_start = static_cast< std::size_t >( key - typed );

			return part;
		}

		// then what the key runs; after the closing quote nothing follows.
		const char* bound  = skip_blanks( end );
		const bool  quoted = bound[ 0 ] == '"';
		if( !bind || ( quoted && std::strchr( bound + 1, '"' ) ) )
			return part;

		const char* inner = last_command( quoted ? bound + 1 : bound );
		part.m_kind       = name_or_arguments( inner );
		part.m_start      = static_cast< std::size_t >( inner - typed );
		part.m_bind       = true;
		part.m_quotes     = !quoted;

		return part;
	}

	const char* typed_name( const char* typed ) noexcept {
		const completing_t part = completing( typed );
		const bool         key  = part.m_kind == completes_t::key || part.m_kind == completes_t::bound_key;
		if( !typed || key )
			return nullptr;

		const char* name = typed + part.m_start;

		return name[ 0 ] || part.m_bind ? name : nullptr;
	}

	std::string completed_line( const char* typed, const std::string& pick ) {
		const completing_t part = completing( typed );
		const std::string  kept{ typed, part.m_start };

		if( part.m_kind != completes_t::arguments )
			return kept + pick + ' ';

		return part.m_quotes ? kept + '"' + pick + '"' : kept + pick;
	}

	std::int32_t cycle_index( std::int32_t selected, std::size_t total, bool back ) noexcept {
		if( total == 0 )
			return -1;

		const auto count = static_cast< std::int32_t >( total );
		if( selected < 0 || selected >= count )
			return back ? count - 1 : 0;

		return ( selected + ( back ? count - 1 : 1 ) ) % count;
	}

	std::size_t shown_first( std::size_t first, std::int32_t selected, std::size_t shown ) noexcept {
		if( selected < 0 || shown == 0 )
			return first;

		const auto index = static_cast< std::size_t >( selected );
		if( index < first )
			return index;
		if( index >= first + shown )
			return index - shown + 1;

		return first;
	}

	// -- the output's view --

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

	std::size_t shown_text( const console_line_t& line, char* out, std::size_t capacity ) noexcept {
		if( capacity == 0 )
			return 0;

		std::size_t length{ };
		for( std::size_t at = 0; at < line.m_length && length + 1 < capacity; ++at ) {
			if( line.m_text[ at ] != '\t' ) {
				out[ length++ ] = line.m_text[ at ];
				continue;
			}

			// to the next multiple of four columns, counting bytes.
			do
				out[ length++ ] = ' ';
			while( length % 4 != 0 && length + 1 < capacity );
		}

		out[ length ] = '\0';
		return length;
	}

	// -- the output's selection --

	namespace {
		bool before( const log_point_t& left, const log_point_t& right ) noexcept {
			if( left.m_line != right.m_line )
				return left.m_line < right.m_line;

			return left.m_offset < right.m_offset;
		}
	}

	void OutputSelection::start( log_point_t at ) noexcept {
		m_anchor = at;
		m_focus  = at;
		m_active = true;
		m_all    = false;
	}

	void OutputSelection::extend( log_point_t at ) noexcept {
		if( !m_active || m_all ) {
			start( at );
			return;
		}

		m_focus = at;
	}

	void OutputSelection::select_all( ) noexcept {
		m_active = true;
		m_all    = true;
	}

	bool OutputSelection::empty( ) const noexcept {
		if( m_all )
			return false;

		const bool same_place = m_anchor.m_line == m_focus.m_line && m_anchor.m_offset == m_focus.m_offset;
		return !m_active || same_place;
	}

	bool OutputSelection::range( std::uint64_t line, std::size_t length, std::size_t& from,
	                             std::size_t& to ) const noexcept {
		if( m_all ) {
			from = 0;
			to   = length;

			return true;
		}

		if( empty( ) )
			return false;

		// the drag may have gone either way.
		const log_point_t& first = before( m_focus, m_anchor ) ? m_focus : m_anchor;
		const log_point_t& last  = before( m_focus, m_anchor ) ? m_anchor : m_focus;

		if( line < first.m_line || line > last.m_line )
			return false;

		// whole lines between the two ends.
		from = line == first.m_line ? std::min( first.m_offset, length ) : 0;
		to   = line == last.m_line ? std::min( last.m_offset, length ) : length;

		return true;
	}

	namespace {
		struct piece_t {
			std::string m_text;
			bool        m_continued;
		};

		struct copy_t {
			const char*            m_filter;
			const OutputSelection* m_selection;
			std::vector< piece_t > m_pieces;   // the newest first
			bool                   m_reached;  // a selected line was seen
		};

		// a line's selected part; false to stop.
		bool copy_selected( void* context, const console_line_t& line ) {
			auto& copy = *static_cast< copy_t* >( context );
			if( !matches( line, copy.m_filter ) )
				return true;

			char              shown[ shown_capacity ];
			const std::size_t length = shown_text( line, shown, sizeof( shown ) );

			std::size_t from{ };
			std::size_t to{ };

			// older than the selection: nothing further back is in it.
			if( !copy.m_selection->range( line.m_sequence, length, from, to ) )
				return !copy.m_reached;

			copy.m_reached = true;
			copy.m_pieces.push_back( { std::string{ shown + from, to - from }, line.m_continued } );

			return true;
		}
	}

	std::string selection_text( const ConsoleLog& log, const char* filter, const OutputSelection& selection,
	                            std::size_t& lines ) {
		copy_t copy{ filter, &selection, { }, false };

		lines = 0;
		if( selection.empty( ) )
			return { };

		// the log goes from the newest line back.
		log.visit( &copy_selected, &copy );

		// the pieces the other way round.
		std::string text;
		for( auto piece = copy.m_pieces.rbegin( ); piece != copy.m_pieces.rend( ); ++piece ) {
			if( piece != copy.m_pieces.rbegin( ) && !piece->m_continued )
				text += '\n';

			text += piece->m_text;
		}

		lines = copy.m_pieces.size( );
		return text;
	}

	void mark_rows( row_t* rows, std::size_t count, const OutputSelection& selection ) noexcept {
		for( std::size_t index = 0; index < count; ++index ) {
			row_t&            row    = rows[ index ];
			const std::size_t length = std::strlen( row.m_text );

			std::size_t from{ };
			std::size_t to{ };

			if( !selection.range( row.m_line, length, from, to ) )
				from = to = length;

			copy_text( row.m_before, sizeof( row.m_before ), row.m_text, from );
			copy_text( row.m_marked, sizeof( row.m_marked ), row.m_text + from, to - from );
			copy_text( row.m_after, sizeof( row.m_after ), row.m_text + to );
		}
	}

	namespace {
		// one walk over the log, from the newest line back.
		struct view_walk_t {
			const view_request_t* m_request;
			row_t*                m_rows;
			std::size_t           m_capacity;
			std::size_t           m_scroll;  // matching lines to skip from the newest
			view_result_t         m_result;
			std::size_t           m_seen;    // matching lines no newer than the anchor
			bool                  m_follow;  // scroll 0 and not anchored to older lines
		};

		// a row with nothing marked.
		void format( const console_line_t& line, row_t& row ) noexcept {
			const std::size_t length = shown_text( line, row.m_text, sizeof( row.m_text ) );
			std::memcpy( row.m_before, row.m_text, length + 1 );
			row.m_marked[ 0 ] = '\0';
			row.m_after[ 0 ]  = '\0';
			line_color( line, row.m_color );
			row.m_kind = static_cast< std::int32_t >( line.m_kind );
			row.m_line = line.m_sequence;
		}

		bool visit_line( void* context, const console_line_t& line ) {
			auto&                 walk    = *static_cast< view_walk_t* >( context );
			const view_request_t& request = *walk.m_request;

			// the newest line.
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

			// the lines below the view, then the view's own.
			if( walk.m_seen++ < walk.m_request->m_scroll )
				return true;
			if( walk.m_result.m_rows < walk.m_capacity )
				format( line, walk.m_rows[ walk.m_result.m_rows++ ] );

			// without a filter every line matches: the count needs no walk past the rows.
			const bool filtered = request.m_filter && request.m_filter[ 0 ];
			return filtered || walk.m_result.m_rows < walk.m_capacity;
		}

		view_walk_t walk_log( const ConsoleLog& log, const view_request_t& request, row_t* rows,
		                      std::size_t capacity ) {
			view_walk_t walk{ };
			walk.m_request  = &request;
			walk.m_rows     = rows;
			walk.m_capacity = capacity;
			walk.m_scroll   = request.m_scroll;
			walk.m_follow   = request.m_scroll == 0 || !request.m_anchored;

			const std::size_t total = log.count( );
			log.visit( &visit_line, &walk );

			// the walk may have stopped early: without a filter every line counts.
			if( !request.m_filter || !request.m_filter[ 0 ] )
				walk.m_result.m_matching = std::max( walk.m_result.m_matching, total );

			return walk;
		}
	}

	view_result_t build_view( const ConsoleLog& log, const view_request_t& request, row_t* rows,
	                          std::size_t capacity ) {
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

	float console_height_pixels( float percent, float screen, float dp ) noexcept {
		const float least = console_min_height_dp * dp;
		const float most  = std::max< float >( least, screen - console_bottom_margin_dp * dp );

		return std::clamp( percent * screen / 100.0f, least, most );
	}

	float console_height_percent( float pixels, float screen, float dp ) noexcept {
		if( screen <= 0.0f )
			return 0.0f;

		return console_height_pixels( pixels * 100.0f / screen, screen, dp ) * 100.0f / screen;
	}
}
