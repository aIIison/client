#include "console_logic.h"

#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

// the console's plain data: the line editor, the history, and the output's view and selection.
namespace p2sr::console {
	namespace {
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
			if( have == size && !control_character( *at ) && m_length + size < capacity ) {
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
			if( *at == '\n' || *at == '\r' )
				lines.emplace_back( );
			else if( *at == '\t' )
				lines.back( ) += ' ';
			else if( !control_character( *at ) )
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

	// -- the output's view --

	void line_color( const console_line_t& line, char ( &out )[ 8 ] ) noexcept {
		switch( line.m_kind ) {
		case console_kind_t::colored:
			std::snprintf( out, sizeof( out ), "#%06X", static_cast< unsigned >( line.m_color & 0xFFFFFFu ) );
			break;

		case console_kind_t::developer:
			copy_text( out, "#9AA4AB" );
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

	void shown_times( std::uint32_t times, char ( &out )[ 16 ] ) noexcept {
		out[ 0 ] = '\0';

		if( times > 1 )
			std::snprintf( out, sizeof( out ), "  \xC3\x97%u", static_cast< unsigned >( times ) );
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
			piece_t piece{ std::string{ shown + from, to - from }, line.m_continued };

			if( to == length ) {
				char times[ 16 ];
				shown_times( line.m_times, times );
				piece.m_text += times;
			}

			copy.m_pieces.push_back( std::move( piece ) );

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

	std::size_t fold_scroll( std::size_t scroll, const fold_t& fold, std::size_t row, std::size_t room ) noexcept {
		const std::size_t more = fold.m_more;
		if( !fold.m_folded )
			return scroll > more ? scroll - more : 0;

		// the rows below it make place first.
		const std::size_t missing = more > row ? more - row : 0;
		return scroll + more - std::min( missing, room );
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

			// the message the walk is in.
			std::uint64_t m_message{ ~0ull };  // its first line's sequence
			std::uint32_t m_more{ };           // its lines after the first
			bool          m_folded{ };
			std::uint32_t m_times{ 1 };  // how often its first line came, when the slot that says so is hidden
		};

		// whether the line is in the folded part of its message.
		bool folded_away( view_walk_t& walk, const console_line_t& line ) noexcept {
			const std::uint64_t message = line.m_sequence - line.m_part;

			// the walk meets a message at its last line.
			if( message != walk.m_message ) {
				const auto* toggled = walk.m_request->m_toggled;
				const bool  big     = line.m_part >= open_message_lines;
				const bool  by_hand = toggled && std::count( toggled->begin( ), toggled->end( ), message ) > 0;

				walk.m_message = message;
				walk.m_more    = line.m_part;
				walk.m_folded  = line.m_part > 0 && big != by_hand;
				walk.m_times   = 1;
			}

			if( !walk.m_folded || line.m_part == 0 )
				return false;

			// the rest of a long first line has its count.
			walk.m_times = line.m_continued ? std::max( walk.m_times, line.m_times ) : 1;
			return true;
		}

		// the button on a message's first line.
		void show_fold( const view_walk_t& walk, const console_line_t& line, row_t& row ) noexcept {
			row.m_button[ 0 ] = '\0';
			row.m_fold        = { };

			if( line.m_part > 0 || walk.m_more == 0 )
				return;

			row.m_fold = { walk.m_more, walk.m_folded };

			if( !walk.m_folded )
				copy_text( row.m_button, "Fold" );
			else
				std::snprintf( row.m_button, sizeof( row.m_button ), walk.m_more == 1 ? "%u more line" : "%u more lines",
				               static_cast< unsigned >( walk.m_more ) );
		}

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

			const bool filtered = request.m_filter && request.m_filter[ 0 ];
			const bool shown    = filtered ? matches( line, request.m_filter ) : !folded_away( walk, line );
			if( !shown )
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

			if( walk.m_result.m_rows < walk.m_capacity ) {
				row_t& row = walk.m_rows[ walk.m_result.m_rows++ ];
				format( line, row );
				shown_times( std::max( line.m_times, walk.m_times ), row.m_times );
				show_fold( walk, line, row );
			}

			// without a filter every line matches: the count needs no walk past the rows.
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

			log.visit( &visit_line, &walk );
			return walk;
		}
	}

	view_result_t build_view( const ConsoleLog& log, const view_request_t& request, row_t* rows,
	                          std::size_t capacity ) {
		const std::size_t total = log.count( );
		view_walk_t       walk  = walk_log( log, request, rows, capacity );

		// past the top: shown again from the top, a page still in view. full rows are never past it.
		const std::size_t page       = std::max< std::size_t >( request.m_page, 1 );
		const std::size_t max_scroll = walk.m_result.m_matching > page ? walk.m_result.m_matching - page : 0;
		if( walk.m_result.m_rows < capacity && walk.m_scroll > max_scroll ) {
			view_request_t clamped{ request };
			clamped.m_scroll   = max_scroll;
			clamped.m_anchored = false;
			walk               = walk_log( log, clamped, rows, capacity );
			walk.m_scroll      = max_scroll;
		}

		// the walk may have stopped early, and passed folded lines: without a filter every line counts.
		if( !request.m_filter || !request.m_filter[ 0 ] )
			walk.m_result.m_matching = total;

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
