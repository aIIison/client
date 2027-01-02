#include "console.h"

#include "bridge/engine_bridge.h"
#include "text.h"

#include <cstdio>

// what the console's screen shows, built by the frame when something changed.
namespace p2sr::console {
	namespace {
		// the part of the help a suggestion shows: its first line.
		void first_line( char* out, std::size_t capacity, const std::string& help ) {
			const std::size_t end = help.find( '\n' );
			copy_text( out, capacity, help.data( ), end == std::string::npos ? help.size( ) : end );
		}
	}

	// what the screen shows besides the output: the suggestions, the fields and the menu.
	void Console::build_fields( ) {
		const std::lock_guard lock{ m_mutex };
		build_suggestions( );
		view_field( m_input, m_input_view );
		view_field( m_filter, m_filter_view );

		m_focus      = static_cast< std::int32_t >( m_field );
		m_filtering  = m_filter.length( ) > 0 || m_field == field_t::filter;
		m_menu_shown = m_menu;
		m_menu_left  = m_menu_x;
		m_menu_top   = m_menu_y;
	}

	void Console::build_suggestions( ) {
		const char*            typed     = typed_line( );
		const std::size_t      first     = m_cycling ? m_first_shown : 0;
		const bool             arguments = argument_list( typed );
		const command_entry_t* matches[ suggestion_capacity ]{ };
		std::size_t            count{ };

		// what can follow the command, or the names that match.
		if( arguments ) {
			for( std::size_t index = first; index < m_arguments.size( ) && count < suggestion_capacity; ++index )
				matches[ count++ ] = &m_arguments[ index ];
		}
		else
			count = m_completions.match( typed_name( typed ), matches, suggestion_capacity, first );

		const EngineBridge& engine = game( );

		// a row for each; the game's lines are whole, without a value.
		for( std::size_t index = 0; index < count; ++index ) {
			suggestion_t&          suggestion = m_suggestions[ index ];
			const command_entry_t& entry      = *matches[ index ];
			const char*            value      = arguments ? nullptr : engine.console_variable( entry.m_name.c_str( ) );

			copy_text( suggestion.m_name, entry.m_name );
			copy_text( suggestion.m_value, value ? value : "" );
			first_line( suggestion.m_help, sizeof( suggestion.m_help ), entry.m_help );
			suggestion.m_variable = value != nullptr;
			suggestion.m_selected = static_cast< std::int32_t >( first + index ) == m_selected;
		}

		m_suggestion_count = count;
	}

	// the output's rows, with what is selected of them.
	void Console::build_rows( ConsoleLog& log ) {
		std::string     filter;
		std::size_t     scroll{ };
		OutputSelection selection;

		std::vector< std::uint64_t > toggled;
		{
			const std::lock_guard lock{ m_mutex };
			toggled   = m_toggled;
			filter    = m_filter.text( );
			scroll    = m_shown.m_scroll;
			selection = m_shown.m_selection;
		}

		view_request_t request{ };
		request.m_filter   = filter.c_str( );
		request.m_scroll   = scroll;
		request.m_anchor   = m_anchor;
		request.m_anchored = m_anchored;
		request.m_page     = page_lines;
		request.m_toggled  = &toggled;

		// the lines in view.
		const view_result_t view = build_view( log, request, m_rows.get( ), row_capacity );
		mark_rows( m_rows.get( ), view.m_rows, selection );

		// the next build keeps to the same lines.
		m_row_count = view.m_rows;
		m_anchor    = view.m_newest;
		m_anchored  = view.m_any;
		m_scrolled  = view.m_scroll > 0;

		{
			const std::lock_guard lock{ m_mutex };

			// the scroll the view kept: on the same lines, or clamped at the top.
			if( m_shown.m_scroll == scroll )
				m_shown.m_scroll = view.m_scroll;

			// what a press on a row names, for the UI's events.
			for( std::size_t row = 0; row < view.m_rows; ++row ) {
				m_shown.m_lines[ row ] = m_rows[ row ].m_line;
				m_folds[ row ]         = m_rows[ row ].m_fold;
			}

			m_shown.m_count = view.m_rows;
		}

		// how many there are.
		if( filter.empty( ) )
			std::snprintf( m_status, sizeof( m_status ), "%zu lines", view.m_matching );
		else
			std::snprintf( m_status, sizeof( m_status ), "%zu of %zu lines match", view.m_matching, log.count( ) );
	}
}
