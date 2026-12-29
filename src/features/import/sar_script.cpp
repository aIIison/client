#include "sar_script.h"

#include "cfg_text.h"
#include "sar_condition.h"
#include "sar_tables.h"
#include "text.h"

#include <algorithm>
#include <cmath>

namespace p2sr::sar_import {
	namespace {
		// SAR's commands that only show something (HUD text, toasts, the
		// console): nothing to carry over, nothing lost.
		bool cosmetic( const std::string& name ) {
			for( const char* prefix :
			     { "sar_hud_set_text", "sar_hud_show_text", "sar_hud_hide_text", "sar_toast_", "sar_ihud_modify",
			       "sar_echo", "sar_about", "sar_con_filter", "sar_update", "sar_import_stats", "sar_export_stats",
			       "sar_speedrun_result", "sar_speedrun_autoreset_", "sar_demo_overwrite_bak" } ) {
				if( starts_with( name, prefix ) )
					return true;
			}

			return false;
		}

		// the game's own commands that change nothing a player set up.
		bool harmless( const std::string& name ) {
			for( const char* known : { "echo", "clear", "version", "plugin_load", "plugin_unload", "nop", "help",
			                           "sm_about", "stop", "record", "find", "cvarlist" } ) {
				if( name == known )
					return true;
			}

			return false;
		}

		bool add_number( std::string& value, const std::string& by, double sign ) {
			double left{ }, right{ };
			if( !parse_decimal( value.empty( ) ? std::string{ "0" } : value, left ) || !parse_decimal( by, right ) )
				return false;

			const double sum = left + sign * right;
			value            = std::floor( sum ) == sum && std::fabs( sum ) < 1e9
			                       ? std::to_string( static_cast< long long >( sum ) )
			                       : format_decimal( static_cast< float >( sum ) );

			return true;
		}

		// a character an svar's name can have after a $.
		bool svar_character( char value ) noexcept {
			return letter_or_digit( value ) || value == '_' || value == '-';
		}

		// the number written at at, which is left past it.
		std::size_t read_number( const std::string& body, std::size_t& at ) noexcept {
			std::size_t number = 0;
			while( at < body.size( ) && decimal_digit( body[ at ] ) )
				number = number * 10 + static_cast< std::size_t >( body[ at++ ] - '0' );

			return number;
		}

		void cvar_names( const condition_node_t& node, std::vector< std::string >& names ) {
			if( node.m_kind == condition_node_t::kind_t::test ) {
				if( node.m_name[ 0 ] == '#' )
					names.push_back( lowercase( node.m_name.substr( 1 ) ) );

				if( node.m_value.size( ) > 1 && node.m_value[ 0 ] == '#' )
					names.push_back( lowercase( node.m_value.substr( 1 ) ) );
			}

			for( const condition_node_t& child : node.m_children )
				cvar_names( child, names );
		}
	}

	namespace {
		std::string without_returns( std::string text ) {
			text.erase( std::remove( text.begin( ), text.end( ), '\r' ), text.end( ) );
			return text;
		}
	}

	bool srconfigs_file( const std::string& name ) noexcept {
		return starts_without_case( name.c_str( ), "srconfigs/" );
	}

	std::string cfg_name( const std::string& name ) {
		std::string out = name;

		// forward slashes, no leading one, and the extension.
		for( char& value : out ) {
			if( value == '\\' )
				value = '/';
		}
		while( !out.empty( ) && out[ 0 ] == '/' )
			out.erase( 0, 1 );

		if( out.size( ) < 4 || !equal_without_case( out.substr( out.size( ) - 4 ), ".cfg" ) )
			out += ".cfg";

		return out;
	}

	std::string expand_function( const std::string& body, const std::vector< std::string >& arguments,
	                             const std::map< std::string, std::string >& svars ) {
		std::string out;
		const auto  count = arguments.size( );

		// $ and what follows it stand for something; the rest is copied.
		for( std::size_t index = 0; index < body.size( ); ++index ) {
			const char value = body[ index ];
			if( value != '$' || index + 1 >= body.size( ) ) {
				out += value;
				continue;
			}

			const char next = body[ index + 1 ];

			// the quoting and counting forms.
			if( next == '$' ) {
				out += '$';
				++index;
			}
			else if( next == '\'' ) {
				out += '"';
				++index;
			}
			else if( next == '-' )
				++index;
			else if( next == '#' ) {
				out += std::to_string( count );
				++index;
			}
			else if( next == '+' && index + 2 < body.size( ) && decimal_digit( body[ index + 2 ] ) ) {
				std::size_t       at     = index + 2;
				const std::size_t number = read_number( body, at );

				if( number >= 1 && number <= count )
					out += join_cfg_words( arguments, number - 1 );

				index = at - 1;
			}
			else if( decimal_digit( next ) ) {
				std::size_t       at     = index + 1;
				const std::size_t number = read_number( body, at );

				if( number >= 1 && number <= count )
					out += arguments[ number - 1 ];

				index = at - 1;
			}
			else {
				// or else an svar's name; a lone $ stays.
				std::size_t at = index + 1;
				while( at < body.size( ) && svar_character( body[ at ] ) )
					++at;

				if( at == index + 1 ) {
					out += '$';
					continue;
				}

				const auto found = svars.find( body.substr( index + 1, at - index - 1 ) );
				if( found != svars.end( ) )
					out += found->second;

				index = at - 1;
			}
		}

		return out;
	}

	Interpreter::Interpreter( script_t& script, const reader_t& reader ) : m_script( script ), m_reader( reader ) {
	}

	// the community sets srconfigs runs from mtriggers/ ship with the
	// client, and srconfigs' own chapter categories are its fullgame splits.
	bool Interpreter::shipped_triggers( const frame_t& frame ) noexcept {
		return frame.m_srconfigs || starts_without_case( frame.m_origin.m_file.c_str( ), "mtriggers/" );
	}

	void Interpreter::exec( const std::string& name ) {
		m_steps = 0;
		run_file( name, frame_t{ } );
	}

	std::vector< effect_t > Interpreter::press( const std::string& line ) {
		std::vector< effect_t > effects;
		m_effects  = &effects;
		m_steps    = 0;
		m_used_sar = false;
		frame_t frame;
		frame.m_origin.m_file = "bind";
		run_line( line, frame );
		m_effects = nullptr;

		return effects;
	}

	// a player may have unpacked srconfigs next to its folder too: the same file there, whatever its line ends.
	bool Interpreter::copied_from_srconfigs( const std::string& file, const std::string& text ) const {
		std::string original;
		if( srconfigs_file( file ) || !m_reader.m_read( m_reader.m_context, "srconfigs/" + file, original ) )
			return false;

		return without_returns( original ) == without_returns( text );
	}

	bool Interpreter::read_already( const std::string& file ) const {
		for( const file_read_t& read : m_script.m_files ) {
			if( equal_without_case( read.m_name, file.c_str( ) ) )
				return true;
		}

		return false;
	}

	void Interpreter::run_file( const std::string& name, const frame_t& frame, bool optional ) {
		const std::string file = cfg_name( name );
		const std::string key  = lowercase( file );

		for( const std::string& running : m_running ) {
			if( running == key ) {
				skip( "exec " + file, "An exec loop: the file is running already, so it stops here.", frame );

				// already running further up?
				return;
			}
		}

		if( frame.m_depth > max_depth )
			return;

		// read it, and note it once.
		std::string text;
		const bool  found = m_reader.m_read && m_reader.m_read( m_reader.m_context, file, text );
		const bool  copy  = found && copied_from_srconfigs( file, text );

		if( !read_already( file ) && ( found || !optional ) )
			m_script.m_files.push_back( { file, found, srconfigs_file( file ), frame.m_origin.m_file, copy } );

		if( !found )
			return;

		// a copy run after the original would only put the player's own svars back to srconfigs' defaults.
		if( copy && read_already( "srconfigs/" + file ) )
			return;

		// run its lines.
		const bool srconfigs = copy || srconfigs_file( file );
		m_script.m_srconfigs = m_script.m_srconfigs || srconfigs;
		m_running.push_back( key );

		for( const cfg_command_t& command : split_cfg( text ) ) {
			frame_t inner;
			inner.m_origin    = { file, command.m_line };
			inner.m_sar       = frame.m_sar;
			inner.m_srconfigs = srconfigs;
			inner.m_depth     = frame.m_depth + 1;
			run( command.m_words, inner );
		}

		m_running.pop_back( );
	}

	void Interpreter::run_line( const std::string& line, const frame_t& frame ) {
		if( frame.m_depth > max_depth )
			return;

		frame_t inner = frame;
		++inner.m_depth;

		for( const cfg_command_t& command : split_cfg( line ) )
			run( command.m_words, inner );
	}

	void Interpreter::skip( const std::string& what, const char* reason, const frame_t& frame ) {
		// a key press that does something the import can't follow keeps it
		// as the command, which the conversion then refuses.
		if( m_effects ) {
			m_effects->push_back( { effect_t::kind_t::command, what, {} } );
			return;
		}

		m_script.m_skipped.push_back( { what, reason, frame.m_origin, frame.m_srconfigs } );
	}

	std::string Interpreter::cvar_value( const std::string& name ) {
		const std::string key   = lowercase( name );
		const auto        found = m_script.m_cvars.find( key );
		if( found != m_script.m_cvars.end( ) )
			return found->second;

		std::string value;

		if( m_reader.m_cvar && m_reader.m_cvar( m_reader.m_context, key, value ) )
			m_script.m_cvars[ key ] = value;

		return value;
	}

	std::string Interpreter::expand_svars( const std::string& text ) const {
		// sar_expand: only $svar, $$ and the quote forms; no arguments.
		return expand_function( text, { }, m_script.m_svars );
	}

	bool Interpreter::holds( const std::string& condition, const frame_t& frame ) {
		condition_node_t node;

		// read it first, to fill in the cvars it names.
		if( !parse_condition( condition, node ) ) {
			skip( "cond \"" + condition + "\"", "SAR couldn't read this condition either.", frame );
			return false;
		}

		std::vector< std::string > names;
		cvar_names( node, names );

		for( const std::string& name : names )
			cvar_value( name );

		// a key press can come anywhere: which way it goes isn't known.
		if( m_effects && names_place( node ) ) {
			m_effects->push_back( { effect_t::kind_t::place, condition, {} } );
			return false;
		}

		// then ask whether it holds.
		condition_world_t world;
		world.m_svars = &m_script.m_svars;
		world.m_cvars = &m_script.m_cvars;
		world.m_menu  = m_effects == nullptr;

		return condition_holds( node, world );
	}

	void Interpreter::set_cvar( const std::string& name, const std::string& value, const frame_t& frame ) {
		const std::string key   = lowercase( name );
		m_script.m_cvars[ key ] = value;

		if( m_effects ) {
			m_effects->push_back( { effect_t::kind_t::cvar, key, value } );
			return;
		}

		m_script.m_cvar_lines.push_back( { key, value, frame.m_origin, frame.m_sar, frame.m_srconfigs } );
	}

	void Interpreter::call( const definition_t& definition, const std::vector< std::string >& words,
	                        const frame_t& frame ) {
		std::string body;

		// the body: a function's takes the words as arguments.
		if( definition.m_function ) {
			const std::vector< std::string > arguments( words.begin( ) + 1, words.end( ) );
			body = expand_function( definition.m_body, arguments, m_script.m_svars );
		}
		else if( definition.m_sar && words.size( ) > 1 ) {
			// a SAR alias passes what follows its name on; the game's drops it.
			body = definition.m_body + " " + join_cfg_words( words, 1 );
		}
		else
			body = definition.m_body;

		m_used_sar    = m_used_sar || definition.m_sar;
		frame_t inner = frame;
		inner.m_sar   = frame.m_sar || definition.m_sar;
		run_line( body, inner );
	}

	void Interpreter::define( const std::string& name, const std::vector< std::string >& words, const frame_t& frame ) {
		definition_t& definition = m_script.m_definitions[ lowercase( words[ 1 ] ) ];
		definition               = { cfg_body( words, 2 ), name != "alias", name == "sar_function", frame.m_srconfigs,
		                             frame.m_origin };
	}

	// the first pair whose condition holds, or else the last word on its own.
	void Interpreter::run_conds( const std::vector< std::string >& words, const frame_t& frame, const frame_t& sar ) {
		std::size_t index = 1;

		for( ; index + 1 < words.size( ); index += 2 ) {
			if( holds( words[ index ], frame ) ) {
				run_line( words[ index + 1 ], sar );
				return;
			}
		}

		if( index < words.size( ) )
			run_line( words[ index ], sar );
	}

	// what decides which lines run: exec, aliases, conditions and waits.
	bool Interpreter::run_flow( const std::string& name, const std::vector< std::string >& words,
	                            const frame_t& frame ) {
		frame_t sar = frame;
		sar.m_sar   = true;

		// another file.
		if( name == "exec" || name == "execifexists" ) {
			if( words.size( ) >= 2 )
				run_file( words[ 1 ], frame, name == "execifexists" );

			return true;
		}

		// a new alias or function.
		if( name == "alias" || name == "sar_alias" || name == "sar_function" ) {
			if( words.size( ) >= 3 )
				define( name, words, frame );

			return true;
		}

		if( name == "cond" ) {
			if( words.size( ) >= 3 && holds( words[ 1 ], frame ) )
				run_line( cfg_body( words, 2 ), sar );

			return true;
		}

		if( name == "conds" ) {
			run_conds( words, frame, sar );
			return true;
		}

		// SAR's ways of running a line.
		if( name == "sar_expand" ) {
			run_line( expand_svars( cfg_body( words, 1 ) ), sar );
			return true;
		}

		// SAR's waits run their command a little later; here at once.
		if( name == "hwait" || name == "wait_to" || name == "wait_for" ) {
			if( words.size( ) >= 3 )
				run_line( cfg_body( words, 2 ), sar );

			return true;
		}

		if( name == "wait" )
			return true;

		return false;
	}

	bool Interpreter::run_svar( const std::string& name, const std::vector< std::string >& words,
	                            const frame_t& frame ) {
		if( name == "svar_set" ) {
			if( words.size( ) >= 2 ) {
				m_script.m_svars[ words[ 1 ] ] = cfg_body( words, 2 );

				if( !frame.m_srconfigs )
					m_script.m_player_svars.insert( words[ 1 ] );
			}

			return true;
		}

		if( name == "svar_from_cvar" ) {
			if( words.size( ) >= 3 )
				m_script.m_svars[ words[ 1 ] ] = cvar_value( words[ 2 ] );

			return true;
		}

		if( name == "svar_add" || name == "svar_sub" ) {
			if( words.size( ) >= 3 ) {
				const auto  found = m_script.m_svars.find( words[ 2 ] );
				std::string by    = found != m_script.m_svars.end( ) ? found->second : words[ 2 ];
				add_number( m_script.m_svars[ words[ 1 ] ], by, name == "svar_add" ? 1.0 : -1.0 );
			}

			return true;
		}

		// these change no svar.
		const bool stores = name == "svar_persist" || name == "svar_no_persist";
		const bool prints = name == "svar_get" || name == "svar_count";

		if( stores || prints )
			return true;

		if( starts_with( name, "svar_" ) ) {
			skip( name, "An svar computed this way can't be followed outside SAR.", frame );
			return true;
		}

		return false;
	}

	// SAR's events, and the trigger sets of its speedrun timer.
	bool Interpreter::run_event( const std::string& name, const std::vector< std::string >& words,
	                             const frame_t& frame ) {
		frame_t sar = frame;
		sar.m_sar   = true;

		if( name == "sar_on_load" ) {
			if( words.size( ) < 2 )
				return true;

			// a trigger set's hookup goes with its set.
			if( words.size( ) == 5 && lowercase( words[ 1 ] ) == "cond" &&
			    lowercase( words[ 3 ] ) == "sar_speedrun_category" ) {
				if( !shipped_triggers( frame ) ) {
					m_script.m_triggers += "sar_on_load " + join_cfg_words( words, 1 ) + "\n";
					m_script.m_trigger_files.insert( frame.m_origin.m_file );
				}

				return true;
			}

			// any other load runs at each load.
			m_script.m_loads.push_back( { cfg_body( words, 1 ), frame.m_origin, frame.m_srconfigs } );
			return true;
		}

		if( name == "sar_on_config_exec" ) {
			run_line( cfg_body( words, 1 ), sar );
			return true;
		}

		if( name == "sar_on_exit" ) {
			skip( cfg_body( words, 1 ),
			      "Runs as the game quits; the client puts back what its own rows change by itself.", frame );

			return true;
		}

		if( starts_with( name, "sar_on_" ) ) {
			skip( join_cfg_words( words ), "Runs on a SAR event the client has no rule for.", frame );
			return true;
		}

		// trigger sets are kept as cfg lines.
		if( starts_with( name, "sar_speedrun_cc_" ) ) {
			if( shipped_triggers( frame ) )
				return true;

			m_script.m_triggers += join_cfg_words( words ) + "\n";
			m_script.m_trigger_files.insert( frame.m_origin.m_file );
			return true;
		}

		if( name == "sar_speedrun_category" )
			return true;

		return false;
	}

	bool Interpreter::run_bind( const std::string& name, const std::vector< std::string >& words,
	                            const frame_t& frame ) {
		// one key's bind.
		if( name == "bind" || name == "unbind" ) {
			const bool bind = name == "bind";
			if( words.size( ) < ( bind ? 3u : 2u ) )
				return true;

			const std::string command = bind ? cfg_body( words, 2 ) : std::string{ };

			// a key press that rebinds a key changes what that key does, not the start's binds.
			if( m_effects )
				m_effects->push_back( { effect_t::kind_t::rebind, lowercase( words[ 1 ] ), command } );
			else
				m_script.m_binds[ lowercase( words[ 1 ] ) ] = { command, frame.m_origin };

			return true;
		}

		// all of them.
		if( name == "unbindall" ) {
			m_script.m_binds.clear( );
			m_script.m_unbind_all = true;

			return true;
		}

		return false;
	}

	void Interpreter::run( const std::vector< std::string >& words, const frame_t& frame ) {
		if( words.empty( ) || words[ 0 ].empty( ) )
			return;

		// a script that runs itself ends here.
		if( ++m_steps > max_steps || frame.m_depth > max_depth )
			return;

		const std::string name = lowercase( words[ 0 ] );

		// did SAR have a part in this?
		const bool sar_command = starts_with( name, "sar_" ) || starts_with( name, "svar_" );
		const bool condition   = name == "cond" || name == "conds";

		if( frame.m_sar || sar_command || condition )
			m_used_sar = true;

		// the commands the reader knows by name.
		if( run_flow( name, words, frame ) || run_svar( name, words, frame ) || run_event( name, words, frame ) ||
		    run_bind( name, words, frame ) )
			return;

		// a pressed do_reset stays that word: it is the client's Restart, whatever this category makes of it.
		const bool reset = m_effects && name == reset_word;

		// an alias or a function by this name runs its body.
		const auto definition = m_script.m_definitions.find( name );
		if( !reset && definition != m_script.m_definitions.end( ) ) {
			const definition_t called = definition->second;
			call( called, words, frame );

			return;
		}

		if( !harmless( name ) && !cosmetic( name ) )
			run_other( name, words, frame );
	}

	// what nothing else claimed: a SAR cvar or command, or the game's own.
	void Interpreter::run_other( const std::string& name, const std::vector< std::string >& words,
	                             const frame_t& frame ) {
		if( starts_with( name, "sar_" ) ) {
			frame_t sar = frame;
			sar.m_sar   = true;

			if( words.size( ) == 2 )
				set_cvar( name, words[ 1 ], sar );
			else
				skip( join_cfg_words( words ), "A SAR command the client has nothing like.", frame );

			return;
		}

		if( starts_with( name, "ghost_" ) ) {
			skip( join_cfg_words( words ), "Ghost servers are SAR's; the client's Ghost races the run you compare against.", frame );
			return;
		}

		// the game's own: a cvar with its value, or a command.
		if( words.size( ) == 2 && name[ 0 ] != '+' && name[ 0 ] != '-' ) {
			set_cvar( name, words[ 1 ], frame );
			return;
		}

		if( m_effects )
			m_effects->push_back( { effect_t::kind_t::command, name, cfg_body( words, 1 ) } );
	}
}
