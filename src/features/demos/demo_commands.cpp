#include "demo_commands.h"

#include "callback.h"
#include "console.h"
#include "demo_files/demo_reader.h"
#include "demos.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iterator>

// blocks the console commands a demo carries as it plays.
namespace p2sr::demos {
	namespace {
		constexpr setting_choice_t mode_choices[]{
		    { "off", "Off" }, { "list", "The list" }, { "all", "All commands" } };

		bool space( char c ) noexcept {
			return std::isspace( static_cast< unsigned char >( c ) ) != 0;
		}

		char lower( char c ) noexcept {
			return static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) );
		}

		std::string_view trimmed( std::string_view text ) noexcept {
			while( !text.empty( ) && space( text.front( ) ) )
				text.remove_prefix( 1 );

			while( !text.empty( ) && space( text.back( ) ) )
				text.remove_suffix( 1 );

			return text;
		}

		// the command's name: the statement up to its first white space.
		std::string_view name_of( std::string_view statement ) noexcept {
			statement = trimmed( statement );

			std::size_t length{ };

			while( length < statement.size( ) && !space( statement[ length ] ) )
				++length;

			return statement.substr( 0, length );
		}

		// does the name begin with this entry, in any case?
		bool starts( std::string_view name, std::string_view entry ) noexcept {
			if( entry.empty( ) || entry.size( ) > name.size( ) )
				return false;

			for( std::size_t index = 0; index < entry.size( ); ++index ) {
				if( lower( name[ index ] ) != lower( entry[ index ] ) )
					return false;
			}

			return true;
		}

		bool input_sign( char c ) noexcept {
			return c == '+' || c == '-';
		}
	}

	bool input_command( std::string_view statement ) noexcept {
		const std::string_view name = name_of( statement );

		return name.size( ) > 1 && input_sign( name.front( ) );
	}

	// -- the player's list --

	namespace {
		// the name read so far joins the list, once; input commands never do.
		void add_name( std::string& entry, std::vector< std::string >& list ) {
			const bool command = !entry.empty( ) && !input_sign( entry.front( ) );

			if( command && std::find( list.begin( ), list.end( ), entry ) == list.end( ) )
				list.push_back( entry );

			entry.clear( );
		}
	}

	std::vector< std::string > parse_command_list( const char* text ) {
		std::vector< std::string > list;
		std::string                entry;

		// a comma or white space ends a name.
		for( const char* at = text ? text : ""; *at; ++at ) {
			if( *at == ',' || space( *at ) )
				add_name( entry, list );
			else
				entry += lower( *at );
		}

		// the end of the text ends the last one.
		add_name( entry, list );

		return list;
	}

	bool command_blocked( command_block_t mode, const std::vector< std::string >& list,
	                      std::string_view statement ) noexcept {
		const std::string_view name = name_of( statement );

		// input always runs.
		if( mode == command_block_t::off || name.empty( ) || input_command( name ) )
			return false;

		// so does what coop timing needs.
		for( const char* kept : kept_commands ) {
			if( starts( name, kept ) )
				return false;
		}

		if( mode == command_block_t::all )
			return true;

		// is it on the player's list?
		for( const std::string& entry : list ) {
			if( starts( name, entry ) )
				return true;
		}

		return false;
	}

	// -- filtering a line --

	namespace {
		// what is left of a line: its statements that aren't blocked.
		struct kept_line_t {
			command_block_t                   m_mode;
			const std::vector< std::string >& m_list;
			char*                             m_out;
			std::size_t                       m_size;
			std::size_t                       m_length{ };
			std::size_t                       m_blocked{ };
			bool                              m_fits{ true };

			void add( std::string_view statement ) noexcept {
				if( trimmed( statement ).empty( ) )
					return;

				if( command_blocked( m_mode, m_list, statement ) ) {
					++m_blocked;
					return;
				}

				// is there room for it, and for the ';' before it?
				const std::size_t needed = statement.size( ) + ( m_length ? 1 : 0 );

				if( m_length + needed >= m_size ) {
					m_fits = false;
					return;
				}

				// it goes after what is there already.
				if( m_length )
					m_out[ m_length++ ] = ';';

				std::memcpy( m_out + m_length, statement.data( ), statement.size( ) );
				m_length += statement.size( );
				m_out[ m_length ] = '\0';
			}
		};
	}

	std::size_t filter_command_line( command_block_t mode, const std::vector< std::string >& list, const char* line,
	                                 char* out, std::size_t size ) noexcept {
		if( !out || size == 0 )
			return 0;

		out[ 0 ] = '\0';

		if( !line )
			return 0;

		kept_line_t kept{ mode, list, out, size };
		const char* start  = line;
		bool        quoted = false;

		// cut the line into its statements, and keep the ones that may run.
		for( const char* at = line;; ++at ) {
			if( *at == '"' )
				quoted = !quoted;

			const bool separator = !quoted && ( *at == ';' || *at == '\n' );

			if( *at != '\0' && !separator )
				continue;

			kept.add( std::string_view( start, static_cast< std::size_t >( at - start ) ) );

			if( *at == '\0' )
				break;

			start = at + 1;
		}

		// a line that doesn't fit is blocked whole rather than run in part.
		if( !kept.m_fits ) {
			out[ 0 ] = '\0';
			return kept.m_blocked + 1;
		}

		return kept.m_blocked;
	}

	// -- the feature --

	CommandBlock::~CommandBlock( ) {
		remove( );
	}

	bool CommandBlock::install( Config& config ) {
		remove( );
		add_settings( config );

		// both are there, and we hear of their changes.
		if( m_mode_id == invalid_setting || m_list_id == invalid_setting ||
		    !config.add_listener( member_callback< &CommandBlock::setting_changed >, this ) ) {
			m_mode_id = m_list_id = invalid_setting;
			return false;
		}

		m_config = &config;
		read( );

		return true;
	}

	void CommandBlock::add_settings( Config& config ) {
		// off, the list or all.
		m_mode_id = config.find( mode_setting );

		if( m_mode_id == invalid_setting ) {
			setting_info_t mode{ };
			mode.m_name        = mode_setting;
			mode.m_owner       = "client";
			mode.m_section     = "Demos";
			mode.m_label       = "Block demo commands";
			mode.m_description = "Stops commands a demo carries from changing your setup as it plays: the ones on the "
			                     "list, or all. Its input commands, and the ones coop timing needs, still run.";

			mode.m_type         = setting_type_t::choice;
			mode.m_default_text = "all";
			mode.m_choices      = mode_choices;
			mode.m_choice_count = std::size( mode_choices );

			m_mode_id = config.add( mode );
		}

		// the player's list.
		m_list_id = config.find( list_setting );

		if( m_list_id == invalid_setting ) {
			setting_info_t list{ };
			list.m_name        = list_setting;
			list.m_owner       = "client";
			list.m_section     = "Demos";
			list.m_label       = "Blocked demo commands";
			list.m_description = "Command names, or the start of names (m_ is every mouse setting), separated by "
			                     "commas. Used when Block demo commands is set to the list.";

			list.m_type         = setting_type_t::text;
			list.m_default_text = default_blocked_commands;

			m_list_id = config.add( list );
		}
	}

	void CommandBlock::remove( ) {
		if( m_config )
			m_config->remove_listener( member_callback< &CommandBlock::setting_changed >, this );

		m_config  = nullptr;
		m_mode_id = m_list_id = invalid_setting;
		m_mode                = command_block_t::off;
		m_list.clear( );
	}

	void CommandBlock::setting_changed( setting_id_t setting ) {
		if( setting == m_mode_id || setting == m_list_id )
			read( );
	}

	void CommandBlock::read( ) {
		const char* mode = m_config->text( m_mode_id );

		if( std::strcmp( mode, "off" ) == 0 )
			m_mode = command_block_t::off;
		else if( std::strcmp( mode, "all" ) == 0 )
			m_mode = command_block_t::all;
		else
			m_mode = command_block_t::list;

		m_list = parse_command_list( m_config->text( m_list_id ) );
	}

	const char* CommandBlock::filter_command( void* context, const char* line ) noexcept {
		return static_cast< CommandBlock* >( context )->filter( line );
	}

	const char* CommandBlock::filter( const char* line ) noexcept {
		if( m_mode == command_block_t::off || !line )
			return line;

		// nothing blocked: the demo's own line runs.
		if( filter_command_line( m_mode, m_list, line, m_line, sizeof( m_line ) ) == 0 )
			return line;

		console_detail( "[p2sr] demo: blocked its command \"%s\"%s%s%s\n", line, m_line[ 0 ] ? ", running \"" : "",
		                m_line, m_line[ 0 ] ? "\"" : "" );

		return m_line;
	}

	// -- a demo's commands --

	namespace {
		// keeps a frame's command. always true: every frame of the demo is looked at.
		bool take_command( const frame_t& frame, std::vector< console_command_t >& commands ) {
			if( frame.m_command != command_console || frame.m_body_size == 0 )
				return true;

			// the text ends at its terminator, or with the frame.
			const auto* text = reinterpret_cast< const char* >( frame.m_body );
			const auto* end  = std::find( text, text + frame.m_body_size, '\0' );

			commands.push_back( { frame.m_tick, std::string( text, end ) } );

			return true;
		}
	}

	bool read_console_commands( const std::uint8_t* bytes, std::size_t size,
	                            std::vector< console_command_t >& commands ) {
		commands.clear( );

		demo_header_t header{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		return walk_frames( bytes, size, header_size, false,
		                    [ & ]( const frame_t& frame ) { return take_command( frame, commands ); } );
	}
}
