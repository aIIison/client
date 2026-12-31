#include "sar_import_screen.h"

#include "display_format.h"
#include "files.h"
#include "settings/row_conditions.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <utility>

// the plan as the import screen's entries, a section at a time.
namespace p2sr::sar_import {
	namespace {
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

		// "binds.cfg:12".
		std::string where_text( const origin_t& origin ) {
			return origin.m_line ? origin.m_file + ":" + std::to_string( origin.m_line ) : origin.m_file;
		}
	}

	// the setup's cfg files, read once each, for the line a change comes from.
	class SarImportScreen::SourceLines {
	public:
		SourceLines( const std::vector< cfg_file_t >& files, std::string folder )
		    : m_files( files ), m_folder( std::move( folder ) ) {
		}

		// where the entry comes from, and that line itself.
		void place( entry_t& entry, const std::string& text ) {
			// a place that names no file ("the alias") isn't shown.
			const origin_t origin = read_origin( text );
			if( origin.m_line == 0 && !ends_with( lowercase( origin.m_file ), ".cfg" ) )
				return;

			entry.m_where  = where_text( origin );
			entry.m_source = line( origin );
		}

	private:
		std::string line( const origin_t& origin ) {
			if( origin.m_line == 0 || origin.m_file.empty( ) )
				return { };

			// each file is read once.
			auto found = m_texts.find( origin.m_file );
			if( found == m_texts.end( ) )
				found = m_texts.emplace( origin.m_file, read_lines( origin.m_file ) ).first;

			return origin.m_line <= found->second.size( ) ? found->second[ origin.m_line - 1 ] : std::string{ };
		}

		std::vector< std::string > read_lines( const std::string& name ) const {
			// the file as it is listed here, or where the player picked it.
			namespace fs     = std::filesystem;
			std::string path = ( fs::u8path( m_folder ) / fs::u8path( name ) ).u8string( );

			for( const cfg_file_t& file : m_files ) {
				if( file.m_picked && equal_without_case( file.m_name, name.c_str( ) ) )
					path = file.m_path;
			}

			std::string                text;
			std::vector< std::string > lines;

			if( !read_file( path, text ) )
				return lines;

			// every line, trimmed.
			std::size_t start = 0;
			while( start <= text.size( ) ) {
				const std::size_t end  = std::min< std::size_t >( text.find( '\n', start ), text.size( ) );
				const std::string line = text.substr( start, end - start );
				lines.push_back( trim( line ) );
				start = end + 1;
			}

			return lines;
		}

		const std::vector< cfg_file_t >&                    m_files;
		std::string                                         m_folder;
		std::map< std::string, std::vector< std::string > > m_texts;
	};

	void SarImportScreen::make_entries( ) {
		for( std::vector< entry_t >& entries : m_entries )
			entries.clear( );

		SourceLines lines{ m_files, m_sources.m_folder ? m_sources.m_folder( m_sources.m_context ) : std::string{} };
		list_files( );
		list_binds( lines );
		list_settings( lines );
		list_actions( lines );
		list_triggers( );
		list_places( lines );
		list_skipped( lines );
	}

	namespace {
		// the first of the files with the name, among the first count of them; -1 without one.
		std::int32_t index_of_file( const std::vector< cfg_file_t >& files, std::size_t count, const std::string& name ) {
			if( name.empty( ) )
				return -1;

			for( std::size_t index = 0; index < count; ++index ) {
				if( equal_without_case( files[ index ].m_name, name.c_str( ) ) )
					return static_cast< std::int32_t >( index );
			}

			return -1;
		}
	}

	// why lines with these counts change nothing, for a file's row and the footer.
	std::string SarImportScreen::why_nothing( const line_counts_t& counts ) {
		const bool same = counts.m_same > 0;
		const bool lost = counts.m_lost > 0;

		// one reason for all of it.
		if( same && !lost && !counts.m_srconfigs )
			return "the client has all of it already";

		if( lost && !same && !counts.m_srconfigs )
			return "none of it can come over";

		if( !same && !lost )
			return counts.m_srconfigs ? "srconfigs' own setup, which the client does itself"
			                          : "nothing in it for the client";

		// or how much each is behind.
		std::string out;
		if( same )
			out += std::to_string( counts.m_same ) + " already the same";

		if( lost )
			out += ( out.empty( ) ? "" : ", " ) + std::to_string( counts.m_lost ) + " can't come over";

		return counts.m_srconfigs ? out + ", the rest is srconfigs' own setup" : out;
	}

	// a file that was read and changes nothing says why.
	void SarImportScreen::note_idle_files( ) {
		std::vector< entry_t >& files = entries( section_t::files );

		for( entry_t& entry : files ) {
			const auto found = m_plan.m_counts.find( lowercase( entry.m_title ) );
			if( found == m_plan.m_counts.end( ) || found->second.m_changes > 0 )
				continue;

			// one that only runs others does its part.
			const line_counts_t& counts = found->second;
			const bool           bare   = counts.m_same + counts.m_lost == 0 && !counts.m_srconfigs;
			if( bare && entry.m_below > 0 )
				continue;

			entry.m_main += display::middle_dot + why_nothing( counts );
		}
	}

	// the files, each under the one that runs it.
	void SarImportScreen::list_files( ) {
		std::vector< entry_t >& files = entries( section_t::files );

		for( const cfg_file_t& file : m_files ) {
			// its parent is the file that runs it, or else the one it is listed under.
			entry_t entry;
			entry.m_title = file.m_name;
			entry.m_main  = file.m_note;

			entry.m_parent = index_of_file( m_files, files.size( ), file.m_runner );

			if( entry.m_parent < 0 )
				entry.m_parent = index_of_file( m_files, files.size( ), file.m_parent );

			entry.m_depth = entry.m_parent >= 0 ? files[ static_cast< std::size_t >( entry.m_parent ) ].m_depth + 1 : 0;
			files.push_back( std::move( entry ) );
		}

		// count each file into every file above it.
		for( std::size_t index = 0; index < files.size( ); ++index ) {
			for( std::int32_t above = files[ index ].m_parent; above >= 0;
			     above              = files[ static_cast< std::size_t >( above ) ].m_parent )
                ++files[ static_cast< std::size_t >( above ) ].m_below;
		}

		note_idle_files( );
	}

	void SarImportScreen::list_binds( SourceLines& lines ) {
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
				lines.place( entry, origin_text( { change.m_file, change.m_line } ) );

			entries( section_t::binds ).push_back( std::move( entry ) );
		}
	}

	void SarImportScreen::list_settings( SourceLines& lines ) {
		for( const setting_change_t& change : m_plan.m_settings ) {
			entry_t entry;
			entry.m_title = change.m_label;
			entry.m_main  = change.m_before_label + " \xE2\x86\x92 " + change.m_after_label;
			entry.m_sub   = change.m_where;
			entry.m_id    = line_id( change );
			lines.place( entry, change.m_from );
			entries( section_t::settings ).push_back( std::move( entry ) );
		}
	}

	void SarImportScreen::list_actions( SourceLines& lines ) {
		// the actions a key of the plan starts.
		std::vector< bool > bound( m_plan.m_actions.size( ) );
		for( const bind_change_t& change : m_plan.m_binds ) {
			if( change.m_action >= 0 )
				bound[ static_cast< std::size_t >( change.m_action ) ] = true;
		}

		for( std::size_t index = 0; index < m_plan.m_actions.size( ); ++index ) {
			const action_plan_t& action = m_plan.m_actions[ index ];
			entry_t              entry;
			entry.m_title = action.m_action.m_name;
			entry.m_main  = action.m_summary;

			if( action.m_action.m_place.m_where != settings::only_in::anywhere )
				entry.m_main += display::middle_dot + std::string{ "only in " } + place_text( action.m_action.m_place.m_where );

			if( !bound[ index ] )
				entry.m_main += display::middle_dot + std::string{ "no key yet" };

			entry.m_id = line_id( action );
			lines.place( entry, action.m_from );
			entries( section_t::actions ).push_back( std::move( entry ) );
		}
	}

	void SarImportScreen::list_triggers( ) {
		for( const triggers::trigger_set_t& set : m_plan.m_triggers ) {
			entry_t entry;
			entry.m_title = set.m_name;
			entry.m_main  = display::count_text( set.m_rules.size( ), "trigger", "triggers" );
			entry.m_sub   = first_three( set.m_maps );
			entry.m_id    = line_id( set );
			entries( section_t::triggers ).push_back( std::move( entry ) );
		}
	}

	// each as the row's tag says it ("CM: On"), and Off elsewhere when
	// it switches the row off outside its place.
	void SarImportScreen::list_places( SourceLines& lines ) {
		for( const place_change_t& change : m_plan.m_places ) {
			entry_t entry;
			entry.m_title = change.m_label;
			entry.m_main  = settings::place_label( change.m_place, true ) + ": " + change.m_value_label;

			if( change.m_normal_off )
				entry.m_main += display::middle_dot + std::string{ "Off elsewhere" };

			entry.m_sub = first_three( change.m_place.m_maps );
			entry.m_id  = line_id( change );
			lines.place( entry, change.m_from );
			entries( section_t::places ).push_back( std::move( entry ) );
		}
	}

	void SarImportScreen::list_skipped( SourceLines& lines ) {
		for( const skip_t& skip : m_plan.m_skipped ) {
			entry_t entry;
			entry.m_title = skip.m_what;
			entry.m_main  = skip.m_reason;
			lines.place( entry, skip.m_from );
			entries( section_t::skipped ).push_back( std::move( entry ) );
		}
	}
}
