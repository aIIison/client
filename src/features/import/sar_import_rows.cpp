#include "sar_import_screen.h"

#include "display_format.h"
#include "elements/row_window.h"
#include "text.h"

#include <algorithm>

// the import screen's list: every section's lines as rows of one height, of which the document holds those in view.
namespace p2sr::sar_import {
	namespace {
		// the sections' headings, in their order.
		constexpr const char* section_names[ section_count ]{ "Files",
		                                                      "Key binds",
		                                                      "Settings",
		                                                      "New custom actions",
		                                                      "New trigger sets",
		                                                      "Changed by place",
		                                                      "Skipped" };

		void escape_rml( std::string& out, const std::string& text, std::size_t from, std::size_t to ) {
			for( std::size_t at = from; at < to; ++at ) {
				switch( text[ at ] ) {
				case '&':
					out += "&amp;";
					break;
				case '<':
					out += "&lt;";
					break;
				case '>':
					out += "&gt;";
					break;
				case '"':
					out += "&quot;";
					break;
				case '{':
					// "{{" would be read as a data binding.
					out += "&#123;";
					break;
				default:
					out += text[ at ];
					break;
				}
			}
		}

		// text as RML: escaped, each place the query (lowercase) is in it marked.
		std::string marked( const std::string& text, const std::string& query ) {
			std::string out;
			std::size_t at = 0;

			if( !query.empty( ) ) {
				const std::string lower = lowercase( text );
				for( std::size_t found = lower.find( query ); found != std::string::npos;
				     found             = lower.find( query, at ) ) {
					escape_rml( out, text, at, found );
					out += "<span class=\"hit\">";
					escape_rml( out, text, found, found + query.size( ) );
					out += "</span>";
					at = found + query.size( );
				}
			}

			escape_rml( out, text, at, text.size( ) );
			return out;
		}

		// marked into a bound buffer. Text too long for it is cut, at a whole
		// character, before it is marked, so no tag or entity is cut in two.
		template < std::size_t size >
		void copy_marked( char ( &out )[ size ], const std::string& text, const std::string& query ) {
			std::string cut    = text;
			std::string result = marked( cut, query );
			while( result.size( ) >= size && !cut.empty( ) ) {
				// cut to three quarters, back to a whole character, and mark again.
				cut.resize( whole_length( cut.c_str( ), cut.size( ) * 3 / 4 ) );
				result = marked( cut + "\xE2\x80\xA6", query );
			}

			copy_text( out, result );
		}
	}

	void SarImportScreen::publish_all( ) {
		const std::string query = lowercase( trim( m_query ) );
		m_found                 = !searching( );

		// the sections and the files' switches, the rows in view and the summary.
		for( std::size_t section = 0; section < section_count; ++section )
			publish_section( section, query );

		publish_files( );
		list_rows( );
		write_rows( );
		write_about( );
		publish_summary( );

		publish( );
	}

	void SarImportScreen::publish_section( std::size_t section, const std::string& query ) {
		const std::vector< entry_t >& entries = m_entries[ section ];

		m_lists[ section ].resize( entries.size( ) );
		for( std::size_t index = 0; index < entries.size( ); ++index )
			publish_line( section, index, query );

		// then the heading: open, matched, focused, and its count.
		const std::size_t hits = matches( static_cast< section_t >( section ) );
		review_section_t& head = m_sections[ section ];
		head.m_open            = section_open( section );
		head.m_matched         = searching( ) && hits > 0;
		head.m_focused         = m_keyboard && m_cursor.m_section == static_cast< std::int32_t >( section ) &&
		                 m_cursor.m_line < 0;
		m_found = m_found || hits > 0;

		if( searching( ) )
			display::format_count( hits, entries.size( ), head.m_count, sizeof( head.m_count ) );
		else
			display::format_number( static_cast< std::int64_t >( entries.size( ) ), head.m_count, sizeof( head.m_count ) );
	}

	void SarImportScreen::publish_line( std::size_t section, std::size_t index, const std::string& query ) {
		const entry_t& entry = m_entries[ section ][ index ];
		review_line_t& line  = m_lists[ section ][ index ];

		line           = { };
		line.m_index   = static_cast< std::int32_t >( index );
		line.m_section = static_cast< std::int32_t >( section );
		line.m_depth   = entry.m_depth;
		line.m_shown   = line_shown( section, index );
		line.m_focused = m_keyboard && m_cursor.m_section == line.m_section && m_cursor.m_line == line.m_index;
		line.m_switch  = !entry.m_id.empty( );
		line.m_on      = m_left_out.count( entry.m_id ) == 0;

		copy_marked( line.m_title, entry.m_title, query );
		copy_marked( line.m_main, entry.m_main, query );
		copy_marked( line.m_sub, entry.m_sub, query );
		copy_marked( line.m_where, entry.m_where, query );

		// a key follows its custom action.
		if( entry.m_action >= 0 ) {
			const entry_t& action = entries( section_t::actions )[ static_cast< std::size_t >( entry.m_action ) ];
			line.m_follows        = m_left_out.count( action.m_id ) != 0;
			line.m_on             = line.m_on && !line.m_follows;
		}
	}

	// the files: a switch on each read on its own, the rest follow it.
	void SarImportScreen::publish_files( ) {
		std::vector< entry_t >&       files      = entries( section_t::files );
		std::vector< review_line_t >& file_lines = m_lists[ static_cast< std::size_t >( section_t::files ) ];
		for( std::size_t index = 0; index < file_lines.size( ) && index < m_files.size( ); ++index ) {
			// the file at the top of its chain decides.
			review_line_t& line = file_lines[ index ];
			std::size_t    root = index;
			while( files[ root ].m_parent >= 0 )
				root = static_cast< std::size_t >( files[ root ].m_parent );

			line.m_switch  = index == root;
			line.m_follows = index != root;
			line.m_on      = m_files[ root ].m_chosen;
			line.m_branch  = files[ index ].m_below > 0;

			line.m_open = line.m_branch && file_open( index );
			if( line.m_branch && !line.m_open )
				copy_text( line.m_count, display::count_text( files[ index ].m_below, "file", "files" ) );
		}
	}

	// what the footer says when Apply would change nothing.
	std::string SarImportScreen::nothing_text( ) const {
		if( m_files.empty( ) )
			return "Nothing to import";

		if( !m_plan.empty( ) )
			return "Nothing to change";

		if( m_plan.m_files.empty( ) )
			return "No file is switched on";

		// every file together.
		line_counts_t all;
		for( const auto& [ file, counts ] : m_plan.m_counts ) {
			all.m_same += counts.m_same;
			all.m_lost += counts.m_lost;
			all.m_srconfigs = all.m_srconfigs || counts.m_srconfigs;
		}

		return "Nothing to change: " + why_nothing( all );
	}

	void SarImportScreen::publish_summary( ) {
		const plan_t chosen = this->chosen( );
		m_empty             = chosen.empty( );
		m_can_pick          = m_sources.m_can_pick && !m_picking;
		m_can_show_skipped  = !m_plan.m_skipped.empty( );
		std::string summary;

		// what Apply would change.
		if( !m_empty ) {
			summary = display::count_text( chosen.m_binds.size( ), "key bind", "key binds" ) + display::middle_dot +
			          display::count_text( chosen.m_settings.size( ), "setting", "settings" ) + display::middle_dot +
			          display::count_text( chosen.m_actions.size( ), "custom action", "custom actions" ) + display::middle_dot +
			          display::count_text( chosen.m_triggers.size( ), "trigger set", "trigger sets" );

			if( !chosen.m_places.empty( ) )
				summary += display::middle_dot + display::count_text( chosen.m_places.size( ), "value by place", "values by place" );
		}
		else
			summary = nothing_text( );

		// how much of the plan is switched off.
		const std::size_t left = m_plan.m_binds.size( ) + m_plan.m_settings.size( ) + m_plan.m_actions.size( ) +
		                         m_plan.m_triggers.size( ) + m_plan.m_places.size( ) -
		                         ( chosen.m_binds.size( ) + chosen.m_settings.size( ) + chosen.m_actions.size( ) +
		                           chosen.m_triggers.size( ) + chosen.m_places.size( ) );
		if( left > 0 )
			summary += display::middle_dot + std::to_string( left ) + " left out";

		if( m_picking )
			summary = "Choose a file in the window that opened";

		copy_text( m_summary, summary.c_str( ) );
	}

	// -- the rows --

	// a heading for each section with lines, and under an open one the lines that show.
	void SarImportScreen::list_rows( ) {
		m_places.clear( );

		for( std::size_t section = 0; section < section_count && m_found; ++section ) {
			const std::size_t  count = m_entries[ section ].size( );
			const std::int32_t at    = static_cast< std::int32_t >( section );
			if( count == 0 )
				continue;

			m_places.push_back( { at } );

			if( !section_open( section ) )
				continue;

			// the plan's notes are about the keys.
			if( section == static_cast< std::size_t >( section_t::binds ) && !searching( ) ) {
				for( std::size_t note = 0; note < m_plan.m_notes.size( ); ++note )
					m_places.push_back( { at, -1, static_cast< std::int32_t >( note ) } );
			}

			for( std::size_t index = 0; index < count; ++index ) {
				if( line_shown( section, index ) )
					m_places.push_back( { at, static_cast< std::int32_t >( index ) } );
			}
		}

		m_row_total = static_cast< std::int32_t >( m_places.size( ) );

		// an empty list says why, and still does while that fades out.
		if( m_places.empty( ) )
			copy_text( m_nothing, searching( ) ? "Nothing in this setup matches your search."
			                                   : "No SAR setup in your cfg folder. Add a file you run yourself." );
	}

	void SarImportScreen::write_rows( ) {
		m_first     = std::clamp( m_first, 0, std::max( 0, m_row_total - row_capacity ) );
		m_row_count = static_cast< std::size_t >( std::min( m_row_total, row_capacity ) );

		const std::int32_t end = m_first + static_cast< std::int32_t >( m_row_count );

		for( std::int32_t index = m_first; index < end; ++index ) {
			const std::size_t slot  = row_window_slot( index, row_capacity );
			const place_t&    place = m_places[ static_cast< std::size_t >( index ) ];
			review_line_t&    row   = m_rows[ slot ];
			std::string       name  = row_name( place );

			// a row that stays where it is and shows another line fades in; one that scrolled doesn't.
			const bool         other = row.m_row == index && m_row_names[ slot ] != name;
			const std::int32_t turn  = row.m_turn + ( other ? 1 : 0 );

			row                 = row_at( place );
			row.m_row           = index;
			row.m_turn          = turn;
			m_row_names[ slot ] = std::move( name );
		}
	}

	review_line_t SarImportScreen::row_at( const place_t& place ) const {
		const std::size_t section = static_cast< std::size_t >( place.m_section );

		if( place.m_line >= 0 )
			return m_lists[ section ][ static_cast< std::size_t >( place.m_line ) ];

		review_line_t row;
		row.m_section = place.m_section;
		row.m_index   = -1;
		row.m_on      = true;

		if( place.m_note >= 0 ) {
			row.m_note = true;
			copy_marked( row.m_main, m_plan.m_notes[ static_cast< std::size_t >( place.m_note ) ], { } );
			return row;
		}

		// the section's heading, which folds as a file does.
		const review_section_t& head = m_sections[ section ];
		row.m_heading                = true;
		row.m_branch                 = true;
		row.m_open                   = head.m_open;
		row.m_matched                = head.m_matched;
		row.m_focused                = head.m_focused;
		copy_text( row.m_title, section_names[ section ] );
		copy_text( row.m_count, head.m_count );

		return row;
	}

	// what a row shows, to tell when another line takes its place.
	std::string SarImportScreen::row_name( const place_t& place ) const {
		const std::size_t section = static_cast< std::size_t >( place.m_section );
		const std::string head    = section_names[ section ];

		if( place.m_note >= 0 )
			return head + "/" + m_plan.m_notes[ static_cast< std::size_t >( place.m_note ) ];

		if( place.m_line < 0 )
			return head;

		return head + "/" + m_entries[ section ][ static_cast< std::size_t >( place.m_line ) ].m_title;
	}

	// a row cuts a long text short: here it stands in full, with the cfg line it comes from.
	void SarImportScreen::write_about( ) {
		std::string    text{ "Point at a line to see all of it, and the cfg line it comes from." };
		std::string    line;
		const place_t* at = place( m_about_row );

		if( at && at->m_note >= 0 )
			text = m_plan.m_notes[ static_cast< std::size_t >( at->m_note ) ];

		if( at && at->m_line >= 0 ) {
			const entry_t& entry =
			    m_entries[ static_cast< std::size_t >( at->m_section ) ][ static_cast< std::size_t >( at->m_line ) ];

			text = entry.m_title + display::middle_dot + entry.m_main;

			if( !entry.m_sub.empty( ) )
				text += display::middle_dot + entry.m_sub;

			if( !entry.m_source.empty( ) )
				line = entry.m_where + display::middle_dot + entry.m_source;
		}

		copy_text( m_about, text );
		copy_text( m_about_line, line );
	}

	const review_line_t& SarImportScreen::row( std::int32_t index ) const noexcept {
		return m_rows[ row_window_slot( index, row_capacity ) ];
	}

	void SarImportScreen::scroll( std::int32_t first ) {
		m_first = first;
		write_rows( );
		publish( );
	}

	// the row is bound before it comes into view.
	void SarImportScreen::show_row( std::int32_t row ) {
		m_jump_row = row;
		++m_serial;

		if( row < m_first || row >= m_first + row_capacity )
			m_first = row_window_around( m_row_total, row_capacity, row );
	}
}
