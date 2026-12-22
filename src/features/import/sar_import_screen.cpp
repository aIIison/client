#include "sar_import_screen.h"

#include "files.h"
#include "screen_input.h"
#include "menus/screen_shared.h"
#include "settings/row_conditions.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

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
		constexpr std::size_t line_field_count = sizeof( line_fields ) / sizeof( line_fields[ 0 ] );

		const ui_field_t section_fields[]{
		    { "index", ui_value_t::integer, offsetof( review_section_t, m_index ), 0 },
		    { "open", ui_value_t::toggle, offsetof( review_section_t, m_open ), 0 },
		    { "matched", ui_value_t::toggle, offsetof( review_section_t, m_matched ), 0 },
		    { "focused", ui_value_t::toggle, offsetof( review_section_t, m_focused ), 0 },
		    { "count", ui_value_t::text, offsetof( review_section_t, m_count ), sizeof( review_section_t::m_count ) },
		};
		constexpr std::size_t section_field_count = sizeof( section_fields ) / sizeof( section_fields[ 0 ] );

		// the lists' names in the document, by section.
		constexpr const char* list_names[ section_count ]{ "files",    "binds",  "settings", "actions",
		                                                   "triggers", "places", "skipped" };

		constexpr const char* middle_dot = " \xC2\xB7 ";

		// "3 key binds"; "1 key bind".
		std::string count_text( std::size_t count, const char* one, const char* many ) {
			return std::to_string( count ) + " " + ( count == 1 ? one : many );
		}

		std::string place_text( settings::condition_t where ) {
			char tag[ 96 ]{ };
			settings::condition_tag( where, tag, sizeof( tag ) );
			return tag;
		}

		// "a, b, c, +2".
		std::string first_three( const std::vector< std::string >& names ) {
			std::string out;
			for( std::size_t index = 0; index < names.size( ) && index < 3; ++index )
				out += ( index ? ", " : "" ) + names[ index ];
			if( names.size( ) > 3 )
				out += ", +" + std::to_string( names.size( ) - 3 );

			return out;
		}

		// where a line of the plan comes from (origin_text's "extra.cfg, line
		// 12"), taken apart again; a line of 0 when it names none.
		origin_t origin_of( const std::string& from ) {
			const std::size_t at = from.rfind( ", line " );
			if( at == std::string::npos )
				return { from, 0 };

			return { from.substr( 0, at ),
			         static_cast< std::size_t >( std::strtoul( from.c_str( ) + at + 7, nullptr, 10 ) ) };
		}

		// "binds.cfg:12".
		std::string where_text( const origin_t& origin ) {
			return origin.m_line ? origin.m_file + ":" + std::to_string( origin.m_line ) : origin.m_file;
		}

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
				std::size_t length = cut.size( ) * 3 / 4;
				while( length > 0 && ( static_cast< unsigned char >( cut[ length ] ) & 0xC0 ) == 0x80 )
					--length;
				cut    = cut.substr( 0, length );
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
		m_model   = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto list = [ & ]( const char* name, list_t& lines, std::size_t size ) {
			lines.m_lines.assign( size, review_line_t{ } );
			lines.m_count = 0;
			return ui.bind_list( m_model, name, line_fields, line_field_count, lines.m_lines.data( ),
			                     sizeof( review_line_t ), &lines.m_count );
		};
		bool bound = list( "notes", m_notes, 8 );
		for( std::size_t section = 0; section < section_count; ++section ) {
			m_sections[ section ].m_index = static_cast< std::int32_t >( section );
			bound                         = bound && list( list_names[ section ], m_lists[ section ], max_lines );
		}
		bound = bound &&
		        ui.bind_list( m_model, "sections", section_fields, section_field_count, m_sections.data( ),
		                      sizeof( review_section_t ), &m_section_rows ) &&
		        ui.bind_toggle( m_model, "empty", &m_empty ) && ui.bind_toggle( m_model, "found", &m_found ) &&
		        ui.bind_toggle( m_model, "can_pick", &m_can_pick ) &&
		        ui.bind_toggle( m_model, "picking", &m_picking ) &&
		        ui.bind_text( m_model, "query", m_query, sizeof( m_query ) ) &&
		        ui.bind_text( m_model, "summary", m_summary, sizeof( m_summary ) ) &&
		        ui.bind_text( m_model, "problem", m_problem, sizeof( m_problem ) );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "toggle_line", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t section{ };
			std::int32_t index{ };
			if( argument_number( arguments, count, section ) && argument_number( arguments, count, index, 1 ) &&
			    section >= 0 && static_cast< std::size_t >( section ) < section_count )
				static_cast< SarImportScreen* >( context )->toggle_line( static_cast< section_t >( section ), index );
		} );
		event( "fold", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t section{ };
			if( argument_number( arguments, count, section ) && section >= 0 &&
			    static_cast< std::size_t >( section ) < section_count )
				static_cast< SarImportScreen* >( context )->fold_section( static_cast< section_t >( section ) );
		} );
		event( "fold_line", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t section{ };
			std::int32_t index{ };
			if( argument_number( arguments, count, section ) && argument_number( arguments, count, index, 1 ) &&
			    section >= 0 && static_cast< std::size_t >( section ) < section_count )
				static_cast< SarImportScreen* >( context )->fold_line( static_cast< section_t >( section ), index );
		} );
		event( "search", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< SarImportScreen* >( context )->search( count > 0 ? arguments[ 0 ] : "" );
		} );
		event( "search_key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< SarImportScreen* >( context )->search_key( key );
		} );
		event( "pick", []( void* context, const char* const*, std::size_t ) {
			static_cast< SarImportScreen* >( context )->pick( );
		} );
		event( "apply", []( void* context, const char* const*, std::size_t ) {
			static_cast< SarImportScreen* >( context )->apply( );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< SarImportScreen* >( context )->close( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< SarImportScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;
		return bound;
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

		m_files        = m_sources.m_find ? m_sources.m_find( m_sources.m_context ) : std::vector< cfg_file_t >{ };
		m_problem[ 0 ] = '\0';
		m_query[ 0 ]   = '\0';
		m_cursor       = { };
		m_keyboard     = false;
		m_left_out.clear( );
		replan( );
		if( m_open )
			return true;

		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );
		return m_open;
	}

	void SarImportScreen::close( ) {
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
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

		std::string text = "SAR setup imported: " + count_text( result.m_binds, "key bind", "key binds" ) + ", " +
		                   count_text( result.m_settings, "setting", "settings" ) + ", " +
		                   count_text( result.m_actions, "custom action", "custom actions" ) + ".";
		if( !result.m_failed.empty( ) )
			text += " " + count_text( result.m_failed.size( ), "change was", "changes were" ) +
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

		const entry_t& entry = entries[ static_cast< std::size_t >( index ) ];
		if( entry.m_id.empty( ) )
			return;
		// a key whose custom action is left out follows it.
		if( entry.m_action >= 0 && m_left_out.count( m_entries[ static_cast< std::size_t >( section_t::actions ) ]
		                                                      [ static_cast< std::size_t >( entry.m_action ) ]
		                                                          .m_id ) )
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

	void SarImportScreen::fold_line( section_t section, std::int32_t index ) {
		if( section != section_t::files || index < 0 || static_cast< std::size_t >( index ) >= m_entries[ 0 ].size( ) ||
		    m_entries[ 0 ][ static_cast< std::size_t >( index ) ].m_below == 0 )
			return;

		const std::size_t file = static_cast< std::size_t >( index );
		if( searching( ) )
			m_search_file_open[ file ] = !m_search_file_open[ file ];
		else
			m_file_open[ m_files[ file ].m_name ] = !file_open( file );
		m_cursor = { 0, index };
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
		if( field && key != ui_key::up && key != ui_key::down && key != ui_key::escape )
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

	void SarImportScreen::make_entries( ) {
		for( std::vector< entry_t >& entries : m_entries )
			entries.clear( );

		// each cfg file's lines, read once, for the line a change comes from.
		namespace fs             = std::filesystem;
		const std::string folder = m_sources.m_folder ? m_sources.m_folder( m_sources.m_context ) : std::string{ };
		std::map< std::string, std::vector< std::string > > texts;
		const auto                                          source = [ & ]( const origin_t& origin ) -> std::string {
            if( origin.m_line == 0 || origin.m_file.empty( ) )
                return { };
            auto found = texts.find( origin.m_file );
            if( found == texts.end( ) ) {
                std::string path = ( fs::u8path( folder ) / fs::u8path( origin.m_file ) ).u8string( );
                for( const cfg_file_t& file : m_files ) {
                    if( file.m_picked && equal_without_case( file.m_name, origin.m_file.c_str( ) ) )
                        path = file.m_path;
                }
                std::string                text;
                std::vector< std::string > lines;
                if( read_file( path, text ) ) {
                    std::size_t start = 0;
                    while( start <= text.size( ) ) {
                        const std::size_t end = std::min< std::size_t >( text.find( '\n', start ), text.size( ) );
                        lines.push_back( trim( text.substr( start, end - start ) ) );
                        start = end + 1;
                    }
                }
                found = texts.emplace( origin.m_file, std::move( lines ) ).first;
            }

            return origin.m_line <= found->second.size( ) ? found->second[ origin.m_line - 1 ] : std::string{ };
		};
		const auto from = [ & ]( entry_t& entry, const std::string& text ) {
			// a place that names no file ("the alias") isn't shown.
			const origin_t origin = origin_of( text );
			if( origin.m_line == 0 && !ends_with( lowercase( origin.m_file ), ".cfg" ) )
				return;
			entry.m_where  = where_text( origin );
			entry.m_source = source( origin );
		};

		// the files, each under the one that runs it.
		std::vector< entry_t >& files = m_entries[ static_cast< std::size_t >( section_t::files ) ];
		for( const cfg_file_t& file : m_files ) {
			entry_t entry;
			entry.m_title = file.m_name;
			entry.m_main  = file.m_note;
			for( const std::string& runner : { file.m_runner, file.m_parent } ) {
				for( std::size_t index = 0; entry.m_parent < 0 && !runner.empty( ) && index < files.size( ); ++index ) {
					if( equal_without_case( m_files[ index ].m_name, runner.c_str( ) ) )
						entry.m_parent = static_cast< std::int32_t >( index );
				}
			}
			entry.m_depth = entry.m_parent >= 0 ? files[ static_cast< std::size_t >( entry.m_parent ) ].m_depth + 1 : 0;
			files.push_back( std::move( entry ) );
		}
		for( std::size_t index = 0; index < files.size( ); ++index ) {
			for( std::int32_t above = files[ index ].m_parent; above >= 0;
			     above              = files[ static_cast< std::size_t >( above ) ].m_parent )
                ++files[ static_cast< std::size_t >( above ) ].m_below;
		}

		for( const bind_change_t& change : m_plan.m_binds ) {
			entry_t     entry;
			const char* key = settings::key_display_name( change.m_code );
			entry.m_title   = key ? key : "";
			entry.m_main    = change.m_what;
			entry.m_sub     = "Was: " + change.m_before;
			entry.m_id      = line_id( change );
			entry.m_action  = change.m_action;
			if( change.m_file.empty( ) )
				entry.m_where = "Game binds";
			else
				from( entry, origin_text( { change.m_file, change.m_line } ) );
			m_entries[ static_cast< std::size_t >( section_t::binds ) ].push_back( std::move( entry ) );
		}
		for( const setting_change_t& change : m_plan.m_settings ) {
			entry_t entry;
			entry.m_title = change.m_label;
			entry.m_main  = change.m_before_label + " \xE2\x86\x92 " + change.m_after_label;
			entry.m_sub   = change.m_where;
			entry.m_id    = line_id( change );
			from( entry, change.m_from );
			m_entries[ static_cast< std::size_t >( section_t::settings ) ].push_back( std::move( entry ) );
		}
		for( const action_plan_t& action : m_plan.m_actions ) {
			entry_t entry;
			entry.m_title = action.m_action.m_name;
			entry.m_main  = action.m_summary;
			if( action.m_action.m_condition != settings::only_in::anywhere )
				entry.m_main += middle_dot + std::string{ "only in " } + place_text( action.m_action.m_condition );
			entry.m_id = line_id( action );
			from( entry, action.m_from );
			m_entries[ static_cast< std::size_t >( section_t::actions ) ].push_back( std::move( entry ) );
		}
		for( const triggers::trigger_set_t& set : m_plan.m_triggers ) {
			entry_t entry;
			entry.m_title = set.m_name;
			entry.m_main  = count_text( set.m_rules.size( ), "trigger", "triggers" );
			entry.m_sub   = first_three( set.m_maps );
			entry.m_id    = line_id( set );
			m_entries[ static_cast< std::size_t >( section_t::triggers ) ].push_back( std::move( entry ) );
		}
		// each as the row's tag says it ("CM: On"), and Off elsewhere when
		// it switches the row off outside its place.
		for( const place_change_t& change : m_plan.m_places ) {
			entry_t entry;
			entry.m_title = change.m_label;
			entry.m_main  = settings::place_label( change.m_place, true ) + ": " + change.m_value_label;
			if( change.m_normal_off )
				entry.m_main += middle_dot + std::string{ "Off elsewhere" };
			entry.m_sub = first_three( change.m_place.m_maps );
			entry.m_id  = line_id( change );
			from( entry, change.m_from );
			m_entries[ static_cast< std::size_t >( section_t::places ) ].push_back( std::move( entry ) );
		}
		for( const skip_t& skip : m_plan.m_skipped ) {
			entry_t entry;
			entry.m_title = skip.m_what;
			entry.m_main  = skip.m_reason;
			from( entry, skip.m_from );
			m_entries[ static_cast< std::size_t >( section_t::skipped ) ].push_back( std::move( entry ) );
		}
	}

	void SarImportScreen::run_search( ) {
		const std::string query = lowercase( trim( m_query ) );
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
			// a file holding a match shows, and opens to it.
			if( section == static_cast< std::size_t >( section_t::files ) ) {
				m_search_file_open.assign( entries.size( ), false );
				for( std::size_t index = entries.size( ); index-- > 0; ) {
					const std::int32_t parent = entries[ index ].m_parent;
					if( parent >= 0 && entries[ index ].m_inside ) {
						entries[ static_cast< std::size_t >( parent ) ].m_inside   = true;
						m_search_file_open[ static_cast< std::size_t >( parent ) ] = true;
					}
				}
			}
			m_search_section_open[ section ] = hits > 0;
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
		for( std::size_t index = 0; index < all.size( ); ++index ) {
			if( all[ index ].m_section == m_cursor.m_section &&
			    ( all[ index ].m_line == m_cursor.m_line || ( at < 0 && all[ index ].m_line < 0 ) ) )
				at = static_cast< std::int32_t >( index );
		}
		const std::int32_t last = static_cast< std::int32_t >( all.size( ) ) - 1;
		m_cursor = all[ static_cast< std::size_t >( std::clamp( ( at < 0 ? 0 : at ) + step, 0, last ) ) ];
		publish( );
	}

	void SarImportScreen::act( std::int32_t key ) {
		if( !m_keyboard ) {
			m_keyboard = true;
			publish( );
			return;
		}

		const section_t section = static_cast< section_t >( m_cursor.m_section );
		const bool      heading = m_cursor.m_line < 0;
		bool            open    = heading && section_open( static_cast< std::size_t >( m_cursor.m_section ) );
		const bool      branch  = !heading && section == section_t::files &&
		                    static_cast< std::size_t >( m_cursor.m_line ) < m_entries[ 0 ].size( ) &&
		                    m_entries[ 0 ][ static_cast< std::size_t >( m_cursor.m_line ) ].m_below > 0;
		if( branch )
			open = file_open( static_cast< std::size_t >( m_cursor.m_line ) );

		// Space switches a line and folds a heading; Left and Right fold.
		if( key == ui_key::space && !heading ) {
			toggle_line( section, m_cursor.m_line );
			return;
		}
		if( ( key == ui_key::left && !open ) || ( key == ui_key::right && open ) || ( !heading && !branch ) )
			return;
		if( heading )
			fold_section( section );
		else
			fold_line( section, m_cursor.m_line );
	}

	void SarImportScreen::publish( ) {
		const std::string query = lowercase( trim( m_query ) );
		const auto        mark  = [ & ]( review_line_t& line, const entry_t& entry ) {
            copy_marked( line.m_title, entry.m_title, query );
            copy_marked( line.m_main, entry.m_main, query );
            copy_marked( line.m_sub, entry.m_sub, query );
            copy_marked( line.m_where, entry.m_where, query );
            copy_text( line.m_source, entry.m_source );
		};

		m_found = !searching( );
		for( std::size_t section = 0; section < section_count; ++section ) {
			const std::vector< entry_t >& entries = m_entries[ section ];
			list_t&                       list    = m_lists[ section ];
			list.m_count                          = std::min< std::size_t >( entries.size( ), max_lines );
			for( std::size_t index = 0; index < list.m_count; ++index ) {
				const entry_t& entry = entries[ index ];
				review_line_t& line  = list.m_lines[ index ];
				line                 = { };
				line.m_index         = static_cast< std::int32_t >( index );
				line.m_section       = static_cast< std::int32_t >( section );
				line.m_depth         = entry.m_depth;
				line.m_shown         = line_shown( section, index );
				line.m_focused = m_keyboard && m_cursor.m_section == line.m_section && m_cursor.m_line == line.m_index;
				line.m_switch  = !entry.m_id.empty( );
				line.m_on      = m_left_out.count( entry.m_id ) == 0;
				mark( line, entry );
				if( entry.m_action >= 0 ) {
					const entry_t& action = m_entries[ static_cast< std::size_t >( section_t::actions ) ]
					                                 [ static_cast< std::size_t >( entry.m_action ) ];
					line.m_follows = m_left_out.count( action.m_id ) != 0;
					line.m_on      = line.m_on && !line.m_follows;
				}
			}
			// the last line counts what doesn't fit.
			if( entries.size( ) > max_lines ) {
				review_line_t& last = list.m_lines[ max_lines - 1 ];
				last                = { };
				last.m_index        = static_cast< std::int32_t >( max_lines - 1 );
				last.m_section      = static_cast< std::int32_t >( section );
				last.m_shown        = true;
				std::snprintf( last.m_title, sizeof( last.m_title ), "%zu more", entries.size( ) - ( max_lines - 1 ) );
			}

			const std::size_t hits = matches( static_cast< section_t >( section ) );
			review_section_t& head = m_sections[ section ];
			head.m_open            = section_open( section );
			head.m_matched         = searching( ) && hits > 0;
			head.m_focused         = m_keyboard && m_cursor.m_section == static_cast< std::int32_t >( section ) &&
			                 m_cursor.m_line < 0;
			m_found                 = m_found || hits > 0;
			const std::string count = searching( ) ? std::to_string( hits ) + " of " + std::to_string( entries.size( ) )
			                                       : std::to_string( entries.size( ) );
			copy_text( head.m_count, count );
		}

		// the files: a switch on each read on its own, the rest follow it.
		std::vector< entry_t >& files      = m_entries[ static_cast< std::size_t >( section_t::files ) ];
		list_t&                 file_lines = m_lists[ static_cast< std::size_t >( section_t::files ) ];
		for( std::size_t index = 0; index < file_lines.m_count && index < m_files.size( ); ++index ) {
			review_line_t& line = file_lines.m_lines[ index ];
			std::size_t    root = index;
			while( files[ root ].m_parent >= 0 )
				root = static_cast< std::size_t >( files[ root ].m_parent );
			line.m_switch  = index == root;
			line.m_follows = index != root;
			line.m_on      = m_files[ root ].m_chosen;
			line.m_branch  = files[ index ].m_below > 0;
			line.m_open    = line.m_branch && file_open( index );
			if( line.m_branch && !line.m_open )
				copy_text( line.m_folded, count_text( files[ index ].m_below, "file", "files" ) );
		}

		m_notes.m_count = 0;
		for( const std::string& note : m_plan.m_notes ) {
			if( m_notes.m_count == m_notes.m_lines.size( ) )
				break;
			review_line_t& line = m_notes.m_lines[ m_notes.m_count++ ];
			line                = { };
			copy_text( line.m_main, note );
		}

		const plan_t chosen = this->chosen( );
		m_empty             = chosen.empty( );
		m_can_pick          = m_sources.m_can_pick && !m_picking;
		std::string summary;
		if( !m_empty ) {
			summary = count_text( chosen.m_binds.size( ), "key bind", "key binds" ) + middle_dot +
			          count_text( chosen.m_settings.size( ), "setting", "settings" ) + middle_dot +
			          count_text( chosen.m_actions.size( ), "custom action", "custom actions" ) + middle_dot +
			          count_text( chosen.m_triggers.size( ), "trigger set", "trigger sets" );
			if( !chosen.m_places.empty( ) )
				summary += middle_dot + count_text( chosen.m_places.size( ), "value by place", "values by place" );
		} else if( m_files.empty( ) ) {
			summary = "Nothing to import";
		} else {
			summary = "Nothing to change";
		}
		const std::size_t left = m_plan.m_binds.size( ) + m_plan.m_settings.size( ) + m_plan.m_actions.size( ) +
		                         m_plan.m_triggers.size( ) + m_plan.m_places.size( ) -
		                         ( chosen.m_binds.size( ) + chosen.m_settings.size( ) + chosen.m_actions.size( ) +
		                           chosen.m_triggers.size( ) + chosen.m_places.size( ) );
		if( left > 0 )
			summary += middle_dot + std::to_string( left ) + " left out";
		copy_text( m_summary, summary.c_str( ) );
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void SarImportScreen::on_frame( void* context, const frame_event_t& ) {
		auto* screen = static_cast< SarImportScreen* >( context );
		if( !screen->m_pick || screen->m_pick->m_status.load( ) == os::pick_status_t::waiting )
			return;

		const std::shared_ptr< const os::file_pick_t > pick = std::move( screen->m_pick );
		screen->m_picking                                   = false;
		screen->m_problem[ 0 ]                              = '\0';
		if( pick->m_status == os::pick_status_t::picked )
			screen->add_file( pick->m_path );
		else {
			if( pick->m_status == os::pick_status_t::unavailable )
				copy_text( screen->m_problem, ( "The file picker couldn't open: " + pick->m_problem ).c_str( ) );
			screen->publish( );
		}
	}
}
