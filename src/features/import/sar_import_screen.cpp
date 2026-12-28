#include "sar_import_screen.h"

#include "display_format.h"
#include "screen_input.h"
#include "menus/screen_shared.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace p2sr::sar_import {
	namespace {
		const ui_field_t line_fields[]{
		    { "index", ui_value_t::integer, offsetof( review_line_t, m_index ), 0 },
		    { "section", ui_value_t::integer, offsetof( review_line_t, m_section ), 0 },
		    { "depth", ui_value_t::integer, offsetof( review_line_t, m_depth ), 0 },
		    { "on", ui_value_t::toggle, offsetof( review_line_t, m_on ), 0 },
		    { "switch", ui_value_t::toggle, offsetof( review_line_t, m_switch ), 0 },
		    { "follows", ui_value_t::toggle, offsetof( review_line_t, m_follows ), 0 },
		    { "branch", ui_value_t::toggle, offsetof( review_line_t, m_branch ), 0 },
		    { "open", ui_value_t::toggle, offsetof( review_line_t, m_open ), 0 },
		    { "shown", ui_value_t::toggle, offsetof( review_line_t, m_shown ), 0 },
		    { "focused", ui_value_t::toggle, offsetof( review_line_t, m_focused ), 0 },
		    { "title", ui_value_t::text, offsetof( review_line_t, m_title ), sizeof( review_line_t::m_title ) },
		    { "main", ui_value_t::text, offsetof( review_line_t, m_main ), sizeof( review_line_t::m_main ) },
		    { "sub", ui_value_t::text, offsetof( review_line_t, m_sub ), sizeof( review_line_t::m_sub ) },
		    { "where", ui_value_t::text, offsetof( review_line_t, m_where ), sizeof( review_line_t::m_where ) },
		    { "source", ui_value_t::text, offsetof( review_line_t, m_source ), sizeof( review_line_t::m_source ) },
		    { "folded", ui_value_t::text, offsetof( review_line_t, m_folded ), sizeof( review_line_t::m_folded ) },
		};

		const ui_field_t section_fields[]{
		    { "index", ui_value_t::integer, offsetof( review_section_t, m_index ), 0 },
		    { "open", ui_value_t::toggle, offsetof( review_section_t, m_open ), 0 },
		    { "matched", ui_value_t::toggle, offsetof( review_section_t, m_matched ), 0 },
		    { "focused", ui_value_t::toggle, offsetof( review_section_t, m_focused ), 0 },
		    { "count", ui_value_t::text, offsetof( review_section_t, m_count ), sizeof( review_section_t::m_count ) },
		};

		// the lists' names in the document, by section.
		constexpr const char* list_names[ section_count ]{ "files", "binds", "settings", "actions", "triggers", "places", "skipped" };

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

		bool matches_query( const std::string& text, const std::string& query ) {
			return lowercase( text ).find( query ) != std::string::npos;
		}
	}

	SarImportScreen::~SarImportScreen( ) {
		remove( );
	}

	bool SarImportScreen::install( const import_sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		Ui& ui    = *m_sources.m_ui;

		// the model, then the screen with it.
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && ui.add_screen( screen_id, document );
		return m_installed;
	}

	void SarImportScreen::bind_lines( model_binder_t& bind, const char* name, list_t& lines, std::size_t size ) {
		lines.m_lines.assign( size, review_line_t{ } );
		lines.m_count = 0;
		bind.list( name, line_fields, lines.m_lines.data( ), lines.m_count );
	}

	void SarImportScreen::toggle_line_event( std::size_t section, std::int32_t index ) {
		if( section < section_count )
			toggle_line( static_cast< section_t >( section ), index );
	}

	void SarImportScreen::fold_event( std::size_t section ) {
		if( section < section_count )
			fold_section( static_cast< section_t >( section ) );
	}

	void SarImportScreen::fold_line_event( std::size_t section, std::int32_t index ) {
		if( section < section_count )
			fold_line( static_cast< section_t >( section ), index );
	}

	bool SarImportScreen::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model, this };

		// the lists.
		bind_lines( bind, "notes", m_notes, 8 );

		// every section, its matches marked for the search.
		for( std::size_t section = 0; section < section_count; ++section ) {
			m_sections[ section ].m_index = static_cast< std::int32_t >( section );
			bind_lines( bind, list_names[ section ], m_lists[ section ], max_lines );
		}

		bind.list( "sections", section_fields, m_sections.data( ), m_section_rows );

		// the rest of what is bound.
		bind.value( "empty", m_empty );
		bind.value( "found", m_found );
		bind.value( "can_pick", m_can_pick );
		bind.value( "picking", m_picking );
		bind.value( "query", m_query );
		bind.value( "summary", m_summary );
		bind.value( "problem", m_problem );
		bind.value( "skipped_jumps", m_skipped_jumps );

		bind_events( bind );
		return bind.m_bound;
	}

	void SarImportScreen::bind_events( model_binder_t& bind ) {
		bind.event< &SarImportScreen::toggle_line_event >( "toggle_line" );
		bind.event< &SarImportScreen::fold_event >( "fold" );
		bind.event< &SarImportScreen::fold_line_event >( "fold_line" );
		bind.event< &SarImportScreen::show_skipped >( "show_skipped" );
		bind.event< &SarImportScreen::search >( "search" );
		bind.event< &SarImportScreen::search_key >( "search_key" );
		bind.event< &SarImportScreen::pick >( "pick" );
		bind.event< &SarImportScreen::apply >( "apply" );
		bind.event< &SarImportScreen::close >( "close" );
		bind.event< &SarImportScreen::key >( "key" );
	}

	void SarImportScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_pick      = { };
		m_sources   = { };
	}

	bool SarImportScreen::open( ) {
		if( !m_installed )
			return false;

		// a fresh review of the files as they are now.
		m_files        = m_sources.m_find ? m_sources.m_find( m_sources.m_context ) : std::vector< cfg_file_t >{ };
		m_problem[ 0 ] = '\0';
		m_query[ 0 ]   = '\0';
		m_cursor       = { };
		m_keyboard     = false;

		m_skipped_jumps = 0;
		m_left_out.clear( );
		replan( );

		if( m_open )
			return true;

		// already up: it only needs the new plan.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, member_callback< &SarImportScreen::on_frame >,
		                      this );
		return m_open;
	}

	void SarImportScreen::close( ) {
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id,
		             member_callback< &SarImportScreen::on_frame >, this );
		m_open    = false;
		m_pick    = { };
		m_picking = false;
	}

	void SarImportScreen::toggle_file( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_files.size( ) )
			return;

		// a file another runs goes with that one's switch.
		cfg_file_t& file = m_files[ static_cast< std::size_t >( index ) ];
		if( !file.m_parent.empty( ) )
			return;

		file.m_chosen = !file.m_chosen;
		replan( );
	}

	void SarImportScreen::add_file( const std::string& path ) {
		m_files = picked_files( m_sources.m_folder ? m_sources.m_folder( m_sources.m_context ) : std::string{ }, path,
		                        m_files );
		replan( );
	}

	void SarImportScreen::pick( ) {
		if( !m_sources.m_can_pick || m_pick )
			return;

		m_pick    = os::pick_file( "Add a SAR config", "Config files", "cfg" );
		m_picking = true;
		publish( );
	}

	bool SarImportScreen::apply( ) {
		// what is chosen, applied.
		const plan_t plan = chosen( );
		if( plan.empty( ) || !m_sources.m_apply )
			return false;

		applied_t   result;
		std::string error;

		if( !m_sources.m_apply( m_sources.m_context, plan, result, error ) ) {
			copy_text( m_problem, error.c_str( ) );
			publish( );

			return false;
		}

		// say what went in, and the first refusal.
		std::string text = "SAR setup imported: " + display::count_text( result.m_binds, "key bind", "key binds" ) + ", " +
		                   display::count_text( result.m_settings, "setting", "settings" ) + ", " +
		                   display::count_text( result.m_actions, "custom action", "custom actions" ) + ".";

		if( !result.m_failed.empty( ) )
			text += " " + display::count_text( result.m_failed.size( ), "change was", "changes were" ) +
			        " refused: " + result.m_failed[ 0 ];

		m_sources.m_ui->toast( text.c_str( ), result.m_failed.empty( ) ? toast_t::success : toast_t::warning );
		close( );

		return true;
	}

	void SarImportScreen::toggle_line( section_t section, std::int32_t index ) {
		const std::size_t             section_index = static_cast< std::size_t >( section );
		const std::vector< entry_t >& entries       = m_entries[ section_index ];
		if( index < 0 || static_cast< std::size_t >( index ) >= entries.size( ) )
			return;

		m_cursor = { static_cast< std::int32_t >( section_index ), index };

		if( section == section_t::files ) {
			// a file another runs has no switch: its arrow folds it.
			if( m_files[ static_cast< std::size_t >( index ) ].m_parent.empty( ) )
				toggle_file( index );
			else
				fold_line( section, index );

			return;
		}

		// the switch leaves a change out or takes it back in.
		const entry_t& entry = entries[ static_cast< std::size_t >( index ) ];
		if( entry.m_id.empty( ) )
			return;

		// a key whose custom action is left out follows it.
		const std::vector< entry_t >& actions = this->entries( section_t::actions );
		if( entry.m_action >= 0 && m_left_out.count( actions[ static_cast< std::size_t >( entry.m_action ) ].m_id ) )
			return;

		if( !m_left_out.erase( entry.m_id ) )
			m_left_out.insert( entry.m_id );

		publish( );
	}

	void SarImportScreen::fold_section( section_t section ) {
		const std::size_t index = static_cast< std::size_t >( section );
		bool&             open  = searching( ) ? m_search_section_open[ index ] : m_section_open[ index ];
		open                    = !open;
		m_cursor                = { static_cast< std::int32_t >( index ), -1 };
		publish( );
	}

	bool SarImportScreen::folds( section_t section, std::int32_t line ) const noexcept {
		if( section != section_t::files || line < 0 )
			return false;

		const std::vector< entry_t >& files = m_entries[ 0 ];
		const std::size_t             file  = static_cast< std::size_t >( line );

		return file < files.size( ) && files[ file ].m_below > 0;
	}

	void SarImportScreen::fold_line( section_t section, std::int32_t index ) {
		if( !folds( section, index ) )
			return;

		const std::size_t file = static_cast< std::size_t >( index );

		if( searching( ) )
			m_search_file_open[ file ] = !m_search_file_open[ file ];
		else
			m_file_open[ m_files[ file ].m_name ] = !file_open( file );

		m_cursor = { 0, index };
		publish( );
	}

	void SarImportScreen::show_skipped( ) {
		// a search could hide them.
		if( searching( ) )
			search( "" );

		const std::size_t skipped = static_cast< std::size_t >( section_t::skipped );
		m_section_open[ skipped ] = true;
		m_cursor                  = { static_cast< std::int32_t >( skipped ), 0 };
		m_keyboard                = true;
		++m_skipped_jumps;
		publish( );
	}

	void SarImportScreen::search( const char* query ) {
		copy_text( m_query, query ? query : "" );
		run_search( );
		publish( );
	}

	const review_line_t* SarImportScreen::line( section_t section, std::size_t index ) const noexcept {
		const list_t& list = m_lists[ static_cast< std::size_t >( section ) ];

		return index < list.m_count ? &list.m_lines[ index ] : nullptr;
	}

	std::size_t SarImportScreen::total( section_t section ) const noexcept {
		return m_entries[ static_cast< std::size_t >( section ) ].size( );
	}

	std::size_t SarImportScreen::matches( section_t section ) const noexcept {
		std::size_t count = 0;

		for( const entry_t& entry : m_entries[ static_cast< std::size_t >( section ) ] )
			count += entry.m_match ? 1 : 0;

		return count;
	}

	void SarImportScreen::key( std::int32_t key ) {
		// the search field's keys are its own, but for Up, Down and Escape;
		// Escape there with text in it empties it first (find_field.h).
		const bool field = key == m_field_key;
		m_field_key      = -1;

		const bool leaves_field = key == ui_key::up || key == ui_key::down || key == ui_key::escape;

		if( field && !leaves_field )
			return;

		switch( key ) {
		case ui_key::enter:
		case ui_key::numpad_enter:
			apply( );
			break;
		case ui_key::escape:
			if( searching( ) )
				search( "" );
			else
				close( );

			break;
		case ui_key::up:
		case ui_key::down:
			move( key == ui_key::up ? -1 : 1 );
			break;
		case ui_key::home:
		case ui_key::end:
			move( key == ui_key::home ? -100000 : 100000 );
			break;
		case ui_key::space:
		case ui_key::left:
		case ui_key::right:
			act( key );
			break;
		default:
			break;
		}
	}

	void SarImportScreen::search_key( std::int32_t key ) {
		m_field_key = key;
	}

	void SarImportScreen::replan( ) {
		m_plan = m_sources.m_plan ? m_sources.m_plan( m_sources.m_context, m_files ) : plan_t{ };
		make_entries( );
		run_search( );
		publish( );
	}

	void SarImportScreen::run_search( ) {
		const std::string query = lowercase( trim( m_query ) );

		// which entries have the query in them.
		for( std::size_t section = 0; section < section_count; ++section ) {
			std::vector< entry_t >& entries = m_entries[ section ];
			std::size_t             hits    = 0;

			for( entry_t& entry : entries ) {
				entry.m_match = query.empty( ) || matches_query( entry.m_title, query ) ||
				                matches_query( entry.m_main, query ) || matches_query( entry.m_sub, query ) ||
				                matches_query( entry.m_where, query );
				entry.m_inside = entry.m_match;
				hits += entry.m_match ? 1 : 0;
			}

			m_search_section_open[ section ] = hits > 0;
		}

		open_to_matches( );
	}

	// a file holding a match shows, and opens to it.
	void SarImportScreen::open_to_matches( ) {
		std::vector< entry_t >& files = m_entries[ static_cast< std::size_t >( section_t::files ) ];
		m_search_file_open.assign( files.size( ), false );

		for( std::size_t index = files.size( ); index-- > 0; ) {
			if( files[ index ].m_parent < 0 || !files[ index ].m_inside )
				continue;

			const auto parent            = static_cast< std::size_t >( files[ index ].m_parent );
			files[ parent ].m_inside     = true;
			m_search_file_open[ parent ] = true;
		}
	}

	bool SarImportScreen::section_open( std::size_t section ) const noexcept {
		return searching( ) ? m_search_section_open[ section ] : m_section_open[ section ];
	}

	bool SarImportScreen::file_open( std::size_t index ) const {
		if( searching( ) )
			return index < m_search_file_open.size( ) && m_search_file_open[ index ];

		const auto chosen = m_file_open.find( m_files[ index ].m_name );
		return chosen != m_file_open.end( ) ? chosen->second : m_entries[ 0 ][ index ].m_depth == 0;
	}

	bool SarImportScreen::line_shown( std::size_t section, std::size_t index ) const {
		const std::vector< entry_t >& entries = m_entries[ section ];
		if( index >= entries.size( ) || !entries[ index ].m_inside )
			return false;

		for( std::int32_t above = entries[ index ].m_parent; above >= 0;
		     above              = entries[ static_cast< std::size_t >( above ) ].m_parent ) {
			if( !file_open( static_cast< std::size_t >( above ) ) )
				return false;
		}

		return true;
	}

	std::vector< SarImportScreen::place_t > SarImportScreen::places( ) const {
		std::vector< place_t > out;

		for( std::size_t section = 0; section < section_count; ++section ) {
			if( m_entries[ section ].empty( ) && section != static_cast< std::size_t >( section_t::files ) )
				continue;

			out.push_back( { static_cast< std::int32_t >( section ), -1 } );

			if( !section_open( section ) )
				continue;

			const std::size_t count = std::min< std::size_t >( m_entries[ section ].size( ), max_lines );

			// the heading, then its shown lines.
			for( std::size_t index = 0; index < count; ++index ) {
				if( line_shown( section, index ) )
					out.push_back( { static_cast< std::int32_t >( section ), static_cast< std::int32_t >( index ) } );
			}
		}

		return out;
	}

	void SarImportScreen::move( std::int32_t step ) {
		const std::vector< place_t > all = places( );
		if( all.empty( ) )
			return;

		// the first press shows where the keyboard is.
		if( !m_keyboard ) {
			m_keyboard = true;
			publish( );

			return;
		}

		// a place that went away (folded, searched out): its section's heading.
		std::int32_t at = -1;

		// find the cursor, preferring its line over its heading.
		for( std::size_t index = 0; index < all.size( ); ++index ) {
			const place_t& place = all[ index ];

			if( place.m_section != m_cursor.m_section )
				continue;

			if( place.m_line == m_cursor.m_line || ( at < 0 && place.m_line < 0 ) )
				at = static_cast< std::int32_t >( index );
		}

		// step from there, staying in the list.
		const std::int32_t last = static_cast< std::int32_t >( all.size( ) ) - 1;
		m_cursor                = all[ static_cast< std::size_t >( std::clamp( ( at < 0 ? 0 : at ) + step, 0, last ) ) ];
		publish( );
	}

	void SarImportScreen::act( std::int32_t key ) {
		if( !m_keyboard ) {
			m_keyboard = true;
			publish( );

			return;
		}

		// what the cursor is on, and whether it is open.
		const section_t section = static_cast< section_t >( m_cursor.m_section );
		const bool      heading = m_cursor.m_line < 0;
		bool            open    = heading && section_open( static_cast< std::size_t >( m_cursor.m_section ) );

		const bool branch = folds( section, m_cursor.m_line );
		if( branch )
			open = file_open( static_cast< std::size_t >( m_cursor.m_line ) );

		// Space switches a line and folds a heading; Left and Right fold.
		if( key == ui_key::space && !heading ) {
			toggle_line( section, m_cursor.m_line );
			return;
		}

		if( !heading && !branch )
			return;

		// it is folded or open that way already.
		if( ( key == ui_key::left && !open ) || ( key == ui_key::right && open ) )
			return;

		if( heading )
			fold_section( section );
		else
			fold_line( section, m_cursor.m_line );
	}

	void SarImportScreen::on_frame( const frame_event_t& ) {
		if( !m_pick || m_pick->m_status.load( ) == os::pick_status_t::waiting )
			return;

		// the pick has ended: take the file or say why not.
		const std::shared_ptr< const os::file_pick_t > pick = std::move( m_pick );
		m_picking                                           = false;
		m_problem[ 0 ]                                      = '\0';

		if( pick->m_status == os::pick_status_t::picked ) {
			add_file( pick->m_path );
			return;
		}

		if( pick->m_status == os::pick_status_t::unavailable )
			copy_text( m_problem, "The file picker couldn't open: " + pick->m_problem );

		publish( );
	}

	void SarImportScreen::publish( ) {
		const std::string query = lowercase( trim( m_query ) );
		m_found                 = !searching( );

		// the sections, the files' switches, the notes and the summary.
		for( std::size_t section = 0; section < section_count; ++section )
			publish_section( section, query );

		publish_files( );

		m_notes.m_count = 0;

		for( const std::string& note : m_plan.m_notes ) {
			if( m_notes.m_count == m_notes.m_lines.size( ) )
				break;

			review_line_t& line = m_notes.m_lines[ m_notes.m_count++ ];
			line                = { };
			copy_text( line.m_main, note );
		}

		publish_summary( );

		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void SarImportScreen::publish_section( std::size_t section, const std::string& query ) {
		const std::vector< entry_t >& entries = m_entries[ section ];
		list_t&                       list    = m_lists[ section ];

		// the lines that fit.
		list.m_count = std::min< std::size_t >( entries.size( ), max_lines );
		for( std::size_t index = 0; index < list.m_count; ++index )
			publish_line( section, index, query );

		// the last line counts what doesn't fit.
		if( entries.size( ) > max_lines ) {
			review_line_t& last = list.m_lines[ max_lines - 1 ];
			last                = { };
			last.m_index        = static_cast< std::int32_t >( max_lines - 1 );
			last.m_section      = static_cast< std::int32_t >( section );
			last.m_shown        = true;
			std::snprintf( last.m_title, sizeof( last.m_title ), "%zu more", entries.size( ) - ( max_lines - 1 ) );
		}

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
		review_line_t& line  = m_lists[ section ].m_lines[ index ];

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
		copy_text( line.m_source, entry.m_source );

		// a key follows its custom action.
		if( entry.m_action >= 0 ) {
			const entry_t& action = entries( section_t::actions )[ static_cast< std::size_t >( entry.m_action ) ];
			line.m_follows        = m_left_out.count( action.m_id ) != 0;
			line.m_on             = line.m_on && !line.m_follows;
		}
	}

	// the files: a switch on each read on its own, the rest follow it.
	void SarImportScreen::publish_files( ) {
		std::vector< entry_t >& files      = entries( section_t::files );
		list_t&                 file_lines = m_lists[ static_cast< std::size_t >( section_t::files ) ];
		for( std::size_t index = 0; index < file_lines.m_count && index < m_files.size( ); ++index ) {
			// the file at the top of its chain decides.
			review_line_t& line = file_lines.m_lines[ index ];
			std::size_t    root = index;
			while( files[ root ].m_parent >= 0 )
				root = static_cast< std::size_t >( files[ root ].m_parent );

			line.m_switch  = index == root;
			line.m_follows = index != root;
			line.m_on      = m_files[ root ].m_chosen;
			line.m_branch  = files[ index ].m_below > 0;

			line.m_open = line.m_branch && file_open( index );
			if( line.m_branch && !line.m_open )
				copy_text( line.m_folded, display::count_text( files[ index ].m_below, "file", "files" ) );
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

		copy_text( m_summary, summary.c_str( ) );
	}
}
