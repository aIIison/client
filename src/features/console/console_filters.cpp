#include "console_filters.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "cfg_text.h"
#include "client.h"
#include "files.h"
#include "find_or_add.h"
#include "known_messages.h"
#include "settings/button_row.h"
#include "settings/open_settings.h"
#include "shell.h"
#include "text.h"

#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::console {
	namespace {
		constexpr const char* section{ "Console" };

		// what a new file starts with.
		constexpr const char* own_file_help{
		    "// Your own filters for the client's console. They count from the next time you open it.\n"
		    "//\n"
		    "//   block \"text\"           hides every line with this text\n"
		    "//   allow \"text\"           shows it, also when the client would hide it\n"
		    "//   block \"first\" \"last\"   hides everything from the first text to the last\n"
		    "//\n"
		    "// ^ in front means the start of the line, $ at the back its end: block \"^Load took: \"\n"
		    "// The first one that fits a line decides. To see only what you allow, end with: block \"\"\n"
		    "// Lines with sar_con_filter_block and sar_con_filter_allow work too.\n\n" };
	}

	std::vector< console_rule_t > read_rules( const std::string& text ) {
		std::vector< console_rule_t > rules;

		for( const cfg_command_t& command : split_cfg( text ) ) {
			const std::vector< std::string >& words = command.m_words;
			if( words.size( ) < 2 )
				continue;

			const bool allow = words[ 0 ] == "allow" || words[ 0 ] == "sar_con_filter_allow";
			const bool block = words[ 0 ] == "block" || words[ 0 ] == "sar_con_filter_block";

			if( allow || block )
				rules.push_back( { words[ 1 ], words.size( ) > 2 ? words[ 2 ] : "", allow } );
		}

		return rules;
	}

	std::vector< console_rule_t > filter_rules( const std::string& own, bool hide_known ) {
		std::vector< console_rule_t > rules = read_rules( own );

		if( hide_known ) {
			for( const known_message_t& message : known_messages )
				rules.push_back( { message.m_text, message.m_end, false } );
		}

		return rules;
	}

	ConsoleFilters::ConsoleFilters( ) : SelfAdding{ "console_filters", stage_t::settings } {
	}

	void ConsoleFilters::install( ) {
		if( !add_rows( ) || !config( ).add_listener( member_callback< &ConsoleFilters::on_change >, this ) ) {
			fail( "its rows couldn't be added: the console shows every line" );
			return;
		}

		read_file( own_path( ), m_own );
		apply( );
	}

	void ConsoleFilters::remove( ) {
		config( ).remove_listener( member_callback< &ConsoleFilters::on_change >, this );
	}

	bool ConsoleFilters::add_rows( ) {
		setting_info_t known{ };
		known.m_name        = known_setting;
		known.m_owner       = "client";
		known.m_section     = section;
		known.m_label       = "Hide known game messages";
		known.m_description = "Leaves out what the game prints all the time. Hidden lines don't come back.";
		known.m_type        = setting_type_t::toggle;
		known.m_default     = 1.0;
		known.m_maximum     = 1.0;

		const setting_info_t own = settings::button_row( own_row, section, "Your own filters",
		                                                 "Lines to hide or to keep, in a text file. SAR's work too." );

		m_known = find_or_add( config( ), known );
		if( m_known == invalid_setting || find_or_add( config( ), own ) == invalid_setting )
			return false;

		settings::row_tool_t tool{ };
		tool.m_setting     = own_row;
		tool.m_labels[ 0 ] = "Open file";
		tool.m_act         = member_callback< &ConsoleFilters::open_own >;
		tool.m_context     = this;

		return get< settings::OpenSettings >( ).screen( ).set_row_tool( tool );
	}

	void ConsoleFilters::on_change( setting_id_t setting ) {
		if( setting == m_known )
			apply( );
	}

	void ConsoleFilters::read_own( ) {
		std::string text;
		read_file( own_path( ), text );

		if( text == m_own )
			return;

		m_own = std::move( text );
		apply( );
	}

	void ConsoleFilters::open_own( std::int32_t ) {
		const std::string path = own_path( );
		std::error_code   error;

		if( !std::filesystem::exists( std::filesystem::u8path( path ), error ) )
			write_file( path, own_file_help );

		if( !client( ).test_mode( ) )
			os::open_text_file( path.c_str( ) );
	}

	void ConsoleFilters::apply( ) {
		if( ConsoleLog* log = game( ).console_log( ) )
			log->set_filter( filter_rules( m_own, config( ).toggle( m_known ) ) );
	}

	std::string ConsoleFilters::own_path( ) const {
		return client( ).user_data( ) + "/console_filters.txt";
	}
}
