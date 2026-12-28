#include "boot_launch.h"

#include "text.h"
#include "user_data.h"

#include <algorithm>

namespace p2sr::boot {
	namespace {
		bool blank( char value ) noexcept {
			return value == ' ' || value == '\t' || value == '\n' || value == '\r';
		}

		std::size_t skip_blanks( const std::string& line, std::size_t position ) noexcept {
			while( position < line.size( ) && blank( line[ position ] ) )
				++position;

			return position;
		}

		// the program name: up to the closing quote when it starts with one,
		// else up to the first blank. backslashes are plain characters here.
		argument_t read_program_name( const std::string& line, std::size_t position ) {
			argument_t argument{ { }, position, position };

			if( position < line.size( ) && line[ position ] == '"' ) {
				const std::size_t close = line.find( '"', position + 1 );
				const std::size_t end   = close == std::string::npos ? line.size( ) : close;
				argument.m_value        = line.substr( position + 1, end - position - 1 );
				argument.m_end          = close == std::string::npos ? end : end + 1;

				return argument;
			}

			std::size_t end = position;
			while( end < line.size( ) && !blank( line[ end ] ) )
				++end;

			argument.m_value = line.substr( position, end - position );
			argument.m_end   = end;

			return argument;
		}

		// backslashes in an argument, from position on. before a quote each two of them
		// give one, and one left over makes the quote a plain character.
		void read_backslashes( const std::string& line, std::size_t& position, std::string& value ) {
			const std::size_t start = position;
			while( position < line.size( ) && line[ position ] == '\\' )
				++position;

			const std::size_t count = position - start;

			if( position >= line.size( ) || line[ position ] != '"' ) {
				value.append( count, '\\' );
				return;
			}

			value.append( count / 2, '\\' );

			if( count % 2 == 1 ) {
				value += '"';
				++position;
			}
		}

		// one later argument, up to a blank outside quotes. "" inside quotes is a plain
		// quote.
		argument_t read_argument( const std::string& line, std::size_t position ) {
			argument_t argument{ { }, position, position };
			bool       quoted = false;
			while( position < line.size( ) ) {
				const char value = line[ position ];
				if( blank( value ) && !quoted )
					break;

				if( value == '\\' ) {
					read_backslashes( line, position, argument.m_value );
					continue;
				}

				++position;

				if( value != '"' ) {
					argument.m_value += value;
					continue;
				}

				if( quoted && position < line.size( ) && line[ position ] == '"' ) {
					argument.m_value += '"';
					++position;
					continue;
				}

				quoted = !quoted;
			}

			argument.m_end = position;
			return argument;
		}

		std::vector< argument_t > split( const std::string& line, bool program_name ) {
			std::vector< argument_t > arguments;
			std::size_t               position = skip_blanks( line, 0 );
			if( program_name && position < line.size( ) ) {
				arguments.push_back( read_program_name( line, position ) );
				position = skip_blanks( line, arguments.back( ).m_end );
			}

			while( position < line.size( ) ) {
				arguments.push_back( read_argument( line, position ) );
				position = skip_blanks( line, arguments.back( ).m_end );
			}

			return arguments;
		}

		// one token of Valve's KeyValues text: a string or a brace.
		enum class token_kind_t {
			text,
			open,
			close
		};

		struct token_t {
			token_kind_t m_kind;
			std::string  m_text;
		};

		// the character a backslash escape in a KeyValues string stands for.
		char unescape( char value ) noexcept {
			if( value == 'n' )
				return '\n';

			if( value == 't' )
				return '\t';

			return value;
		}

		bool comment_at( const std::string& source, std::size_t position ) noexcept {
			return source.compare( position, 2, "//" ) == 0;
		}

		// a string in quotes, from after the first one on; Steam escapes backslashes and
		// quotes inside.
		std::string read_quoted( const std::string& source, std::size_t& position ) {
			std::string text;
			while( position < source.size( ) && source[ position ] != '"' ) {
				if( source[ position ] == '\\' && position + 1 < source.size( ) ) {
					text += unescape( source[ position + 1 ] );
					position += 2;
					continue;
				}

				text += source[ position++ ];
			}

			// the closing quote.
			++position;
			return text;
		}

		// a string without quotes, up to a blank, a quote or a brace.
		std::string read_bare( const std::string& source, std::size_t& position ) {
			const std::size_t start = position;
			position                = std::min( source.find_first_of( " \t\r\n\"{}", start ), source.size( ) );

			return source.substr( start, position - start );
		}

		std::vector< token_t > tokenize_vdf( const std::string& source ) {
			std::vector< token_t > tokens;
			std::size_t            position = 0;
			while( position < source.size( ) ) {
				const char value = source[ position ];
				if( blank( value ) ) {
					++position;
					continue;
				}

				// a comment runs to the end of the line.
				if( comment_at( source, position ) ) {
					position = std::min( source.find( '\n', position ), source.size( ) );
					continue;
				}

				if( value == '{' || value == '}' ) {
					tokens.push_back( { value == '{' ? token_kind_t::open : token_kind_t::close, {} } );
					++position;
					continue;
				}

				if( value == '"' ) {
					++position;
					tokens.push_back( { token_kind_t::text, read_quoted( source, position ) } );
					continue;
				}

				tokens.push_back( { token_kind_t::text, read_bare( source, position ) } );
			}

			return tokens;
		}

		// calls visit( context, depth, key, value ) for every key with a string
		// value; depth 1 is inside the root section.
		using visit_fn_t = void ( * )( void* context, int depth, const std::string& key, const std::string& value );

		void walk_vdf( const std::string& source, visit_fn_t visit, void* context ) {
			const std::vector< token_t > tokens = tokenize_vdf( source );
			int                          depth  = 0;

			for( std::size_t index = 0; index < tokens.size( ); ++index ) {
				const token_t& token = tokens[ index ];
				if( token.m_kind == token_kind_t::close ) {
					depth = depth > 0 ? depth - 1 : 0;
					continue;
				}

				if( token.m_kind == token_kind_t::open ) {
					++depth;
					continue;
				}

				// a key: its value follows, or the section it names, which the next round opens.
				if( index + 1 < tokens.size( ) && tokens[ index + 1 ].m_kind == token_kind_t::text ) {
					visit( context, depth, token.m_text, tokens[ index + 1 ].m_text );
					++index;
				}
			}
		}

		bool numeric( const std::string& text ) noexcept {
			if( text.empty( ) )
				return false;

			for( const char value : text )
				if( value < '0' || value > '9' )
					return false;

			return true;
		}

		// adds a library folder's path to the list in context, once.
		void add_library( void* context, int depth, const std::string& key, const std::string& value ) {
			// the current format is "libraryfolders" { "0" { "path" "..." } }, the old one
			// "LibraryFolders" { "1" "..." }.
			const bool current = depth == 2 && equal_without_case( key, "path" );
			const bool old     = depth == 1 && numeric( key );
			if( ( !current && !old ) || value.empty( ) )
				return;

			auto& folders = *static_cast< std::vector< std::string >* >( context );
			if( std::find( folders.begin( ), folders.end( ), value ) == folders.end( ) )
				folders.push_back( value );
		}

		// keeps the first "installdir" of the root section in context.
		void keep_install_dir( void* context, int depth, const std::string& key, const std::string& value ) {
			auto& install_dir = *static_cast< std::string* >( context );
			if( depth == 1 && install_dir.empty( ) && equal_without_case( key, "installdir" ) )
				install_dir = value;
		}

		// whether the argument after index can be a switch's value: there, not empty and
		// not a switch itself.
		bool value_follows( const std::vector< std::string >& arguments, std::size_t index ) noexcept {
			if( index + 1 >= arguments.size( ) || arguments[ index + 1 ].empty( ) )
				return false;

			const char first = arguments[ index + 1 ][ 0 ];
			return first != '-' && first != '+';
		}

		// a switch is among the arguments from first on.
		bool switch_among( const std::vector< std::string >& arguments, std::size_t first, const char* name ) {
			for( std::size_t index = first; index < arguments.size( ); ++index )
				if( equal_without_case( arguments[ index ], name ) )
					return true;

			return false;
		}

		void add_word( std::string& line, const std::string& word ) {
			if( !line.empty( ) )
				line += ' ';

			line += word;
		}

		// where the game's start script or its binary stands in a Linux command; command.size( ) without one.
		std::size_t find_linux_game( const std::vector< std::string >& command ) {
			for( std::size_t index = 0; index < command.size( ); ++index )
				for( const char* program : linux_game_programs )
					if( base_name( command[ index ] ) == program )
						return index;

			return command.size( );
		}

		// Steam's container and its runtime's start script are both in folders of such a name.
		bool in_steam_runtime( const std::string& path ) {
			return path.find( "/SteamLinuxRuntime" ) != std::string::npos ||
			       path.find( "/steam-runtime/" ) != std::string::npos;
		}
	}

	std::vector< argument_t > split_command_line( const std::string& command_line ) {
		return split( command_line, true );
	}

	std::vector< argument_t > split_arguments( const std::string& arguments ) {
		return split( arguments, false );
	}

	bool game_executable( const std::string& path ) {
		return equal_without_case( base_name( path ), game_executable_name );
	}

	launch_t parse_launch( const std::string& command_line ) {
		const std::vector< argument_t > arguments = split_command_line( command_line );
		launch_t                        launch{ };

		// arguments[ 0 ] is p2sr.exe itself.
		std::size_t first_game_argument = 1;

		if( arguments.size( ) >= 2 && game_executable( arguments[ 1 ].m_value ) ) {
			launch.m_game_executable = arguments[ 1 ].m_value;
			first_game_argument      = 2;
		}

		if( arguments.size( ) > first_game_argument )
			launch.m_game_arguments = trim( command_line.substr( arguments[ first_game_argument ].m_begin ) );

		return launch;
	}

	bool switch_given( const std::string& arguments, const char* name ) {
		for( const argument_t& argument : split_arguments( arguments ) )
			if( equal_without_case( argument.m_value, name ) )
				return true;

		return false;
	}

	launch_options_t parse_launch_options( const std::vector< std::string >& arguments ) {
		launch_options_t options{ };

		for( std::size_t index = 0; index < arguments.size( ); ++index ) {
			const std::string& argument = arguments[ index ];
			const bool         value    = value_follows( arguments, index );

			if( equal_without_case( argument, "-p2sr_safe" ) )
				options.m_safe = true;
			else if( equal_without_case( argument, "-p2sr_ui_test" ) )
				options.m_ui_test = true;
			else if( equal_without_case( argument, "-p2sr_no_focus_sleep" ) )
				options.m_no_focus_sleep = true;
			else if( equal_without_case( argument, "-p2sr_data" ) && value )
				options.m_data = arguments[ ++index ];
			else if( equal_without_case( argument, "-p2sr_test" ) && value )
				options.m_test_script = arguments[ ++index ];
		}

		return options;
	}

	std::string with_default_switches( const std::string& arguments ) {
		std::string result;

		for( const char* name : default_switches )
			if( !switch_given( arguments, name ) )
				add_word( result, name );

		if( !arguments.empty( ) )
			add_word( result, arguments );

		return result;
	}

	std::string game_command_line( const std::string& game_executable, const std::string& arguments ) {
		std::string       result   = "\"" + game_executable + "\"";
		const std::string switches = with_default_switches( arguments );
		if( !switches.empty( ) )
			result += " " + switches;

		return result;
	}

	std::size_t linux_game_index( const std::vector< std::string >& command ) {
		const std::size_t game = find_linux_game( command );
		if( game != command.size( ) )
			return game;

		// only switches: start the game from Steam's libraries.
		if( command.empty( ) || command[ 0 ][ 0 ] == '-' || command[ 0 ][ 0 ] == '+' )
			return command.size( );

		// a command without the game: the switches go at its end.
		return command.size( ) - 1;
	}

	std::vector< std::string > linux_game_part( const std::vector< std::string >& command ) {
		const std::size_t game = find_linux_game( command );
		if( game == command.size( ) )
			return command;

		return { command.begin( ) + static_cast< std::ptrdiff_t >( game ), command.end( ) };
	}

	void add_linux_game( std::vector< std::string >& command, const std::string& game_folder ) {
		if( !switch_among( command, 0, "-game" ) )
			command.insert( command.begin( ), { "-game", "portal2" } );

		command.insert( command.begin( ), game_folder + "/portal2.sh" );
	}

	bool lacks_steam_runtime( const std::vector< std::string >& command ) {
		const std::size_t game = find_linux_game( command );
		if( game == command.size( ) )
			return false;

		return std::none_of( command.begin( ), command.begin( ) + static_cast< std::ptrdiff_t >( game ), &in_steam_runtime );
	}

	void add_steam_runtime( std::vector< std::string >& command, const std::string& start_script ) {
		command.insert( command.begin( ) + static_cast< std::ptrdiff_t >( find_linux_game( command ) ), start_script );
	}

	void add_default_switches( std::vector< std::string >& command, std::size_t game_index ) {
		std::vector< std::string > missing;

		for( const char* name : default_switches )
			if( !switch_among( command, game_index + 1, name ) )
				missing.emplace_back( name );

		command.insert( command.begin( ) + static_cast< std::ptrdiff_t >( game_index + 1 ), missing.begin( ),
		                missing.end( ) );
	}

	std::string writable_folders( std::string listed, const std::string& client_folder, const std::string& data_folder ) {
		for( const std::string& folder : { client_folder, data_folder } )
			if( !folder.empty( ) && folder.find( ':' ) == std::string::npos )
				listed = os::join_environment_list( listed, folder, ':' );

		return listed;
	}

	std::vector< std::string > steam_library_folders( const std::string& library_folders ) {
		std::vector< std::string > folders;
		walk_vdf( library_folders, &add_library, &folders );

		return folders;
	}

	std::string steam_install_dir( const std::string& manifest ) {
		std::string install_dir;
		walk_vdf( manifest, &keep_install_dir, &install_dir );

		return install_dir;
	}
}
