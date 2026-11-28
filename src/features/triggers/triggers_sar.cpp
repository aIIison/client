#include "triggers.h"

#include "text.h"

#include <cstdlib>
#include <cstring>
#include <map>

// SAR's category creator commands, as the community's mtriggers set uses them:
//   sar_speedrun_cc_start "<category>" map=<a>|<b> action=<default>
//   sar_speedrun_cc_rule "<rule>" <type> [key=value]...
//   sar_speedrun_cc_finish
//   sar_on_load cond "var:__mtriggers_enable=1 & map=<a>" sar_speedrun_category "<category>"
// read from SAR's documentation (docs/cvars.md) and the set itself.
namespace p2sr::triggers {
	namespace {
		using tokens_t = std::vector< std::string >;

		// the console's rules: blanks separate, quotes group, // starts a
		// comment and ; ends a command outside quotes.
		std::vector< std::pair< std::size_t, tokens_t > > split_commands( const char* text, std::size_t size ) {
			std::vector< std::pair< std::size_t, tokens_t > > commands;
			tokens_t                                          current;
			std::size_t                                       line = 1, command_line = 1;
			std::size_t                                       index = 0;

			const auto finish = [ & ]( ) {
				if( !current.empty( ) )
					commands.emplace_back( command_line, std::move( current ) );
				current.clear( );
			};

			while( index < size ) {
				const char value = text[ index ];
				if( value == '\n' ) {
					finish( );
					++line;
					++index;
					continue;
				}
				if( value == ';' ) {
					finish( );
					++index;
					continue;
				}
				if( value == ' ' || value == '\t' || value == '\r' ) {
					++index;
					continue;
				}
				if( value == '/' && index + 1 < size && text[ index + 1 ] == '/' ) {
					while( index < size && text[ index ] != '\n' )
						++index;
					continue;
				}

				if( current.empty( ) )
					command_line = line;
				std::string token;
				if( value == '"' ) {
					++index;
					while( index < size && text[ index ] != '"' && text[ index ] != '\n' )
						token += text[ index++ ];
					if( index < size && text[ index ] == '"' )
						++index;
				} else {
					while( index < size && text[ index ] != ' ' && text[ index ] != '\t' && text[ index ] != '\r' && text[ index ] != '\n' && text[ index ] != ';' && text[ index ] != '"' )
						token += text[ index++ ];
				}
				current.push_back( std::move( token ) );
			}
			finish( );

			return commands;
		}

		bool read_options( const tokens_t& tokens, std::size_t first, std::map< std::string, std::string >& options, std::string& error ) {
			for( std::size_t index = first; index < tokens.size( ); ++index ) {
				const std::size_t equals = tokens[ index ].find( '=' );
				if( equals == std::string::npos || equals == 0 ) {
					error = "expected key=value, found \"" + tokens[ index ] + "\"";
					return false;
				}
				options[ tokens[ index ].substr( 0, equals ) ] = tokens[ index ].substr( equals + 1 );
			}

			return true;
		}

		std::vector< std::string > split_maps( const std::string& maps ) {
			std::vector< std::string > out;
			std::size_t                start = 0;
			while( start <= maps.size( ) ) {
				const std::size_t bar = maps.find( '|', start );
				const std::string map = maps.substr( start, bar == std::string::npos ? std::string::npos : bar - start );
				if( !map.empty( ) )
					out.push_back( map );
				if( bar == std::string::npos )
					break;
				start = bar + 1;
			}

			return out;
		}

		// SAR writes numbers with a '.' whatever the locale.
		bool read_number( const std::string& text, float& out ) {
			double value{ };
			if( !parse_decimal( text, value ) )
				return false;

			out = static_cast< float >( value );
			return true;
		}

		// "x,y,z"; the ',' only separates, it is never a decimal point.
		bool read_vector( const std::string& text, vector_t& out ) {
			float*      parts[]{ &out.m_x, &out.m_y, &out.m_z };
			std::size_t start = 0;
			for( std::size_t index = 0; index < 3; ++index ) {
				const std::size_t comma = index < 2 ? text.find( ',', start ) : text.size( );
				if( comma == std::string::npos || !read_number( trim( text.substr( start, comma - start ) ), *parts[ index ] ) )
					return false;
				start = comma + 1;
			}

			return true;
		}

		bool read_whole( const std::string& text, std::int32_t& out ) {
			char*      end   = nullptr;
			const long value = std::strtol( text.c_str( ), &end, 10 );
			out              = static_cast< std::int32_t >( value );
			return end != text.c_str( ) && *end == '\0';
		}

		// one sar_speedrun_cc_rule; options already merged with the defaults
		// except map and action, which the set holds.
		bool read_rule( const tokens_t& tokens, const trigger_set_t& set, rule_t& rule, std::string& error ) {
			if( tokens.size( ) < 3 ) {
				error = "a rule needs a name and a type";
				return false;
			}
			rule.m_name = tokens[ 1 ];
			if( !parse_kind( tokens[ 2 ].c_str( ), rule.m_kind, true ) ) {
				error = "unknown rule type \"" + tokens[ 2 ] + "\"";
				return false;
			}

			std::map< std::string, std::string > options;
			if( !read_options( tokens, 3, options, error ) )
				return false;

			for( const auto& [ key, value ] : options ) {
				bool known = true;
				if( key == "action" ) {
					if( !parse_action( value.c_str( ), rule.m_action ) || rule.m_action == action_t::inherit ) {
						error = "unknown action \"" + value + "\"";
						return false;
					}
				} else if( key == "map" ) {
					// our sets hold their maps once; a rule for other maps can't be kept.
					if( split_maps( value ) != set.m_maps ) {
						error = "a rule for other maps than its category's isn't supported";
						return false;
					}
				} else if( key == "player" ) {
					known = read_whole( value, rule.m_player );
				} else if( key == "ccafter" ) {
					rule.m_after = value;
				} else if( key == "after" ) {
					// SAR stores "<category> - <rule>".
					const std::string prefix = set.m_name + " - ";
					rule.m_after             = value.rfind( prefix, 0 ) == 0 ? value.substr( prefix.size( ) ) : value;
				} else if( key == "cycle" ) {
					const std::size_t comma = value.find( ',' );
					known                   = comma != std::string::npos && read_whole( value.substr( 0, comma ), rule.m_cycle_start ) && read_whole( value.substr( comma + 1 ), rule.m_cycle_every );
				} else if( rule.m_kind == rule_kind_t::entity && key == "targetname" ) {
					rule.m_target_name = value;
				} else if( rule.m_kind == rule_kind_t::entity && key == "classname" ) {
					rule.m_class_name = value;
				} else if( rule.m_kind == rule_kind_t::entity && key == "inputname" ) {
					rule.m_input_name = value;
				} else if( rule.m_kind == rule_kind_t::entity && key == "parameter" ) {
					rule.m_parameter     = value;
					rule.m_has_parameter = true;
				} else if( ( rule.m_kind == rule_kind_t::zone || rule.m_kind == rule_kind_t::portal || rule.m_kind == rule_kind_t::jump ) && key == "center" ) {
					known = read_vector( value, rule.m_zone.m_center );
				} else if( ( rule.m_kind == rule_kind_t::zone || rule.m_kind == rule_kind_t::portal || rule.m_kind == rule_kind_t::jump ) && key == "size" ) {
					known = read_vector( value, rule.m_zone.m_size );
				} else if( ( rule.m_kind == rule_kind_t::zone || rule.m_kind == rule_kind_t::portal || rule.m_kind == rule_kind_t::jump ) && key == "angle" ) {
					known = read_number( value, rule.m_zone.m_angle );
				} else if( rule.m_kind == rule_kind_t::portal && key == "portal" ) {
					known         = value == "blue" || value == "orange";
					rule.m_portal = value == "blue" ? 0 : 1;
				} else {
					error = "unknown option \"" + key + "\" for a " + tokens[ 2 ] + " rule";
					return false;
				}

				if( !known ) {
					error = "bad value for " + key + ": \"" + value + "\"";
					return false;
				}
			}

			return true;
		}

		// the hookup: [var:__mtriggers_enable=1 & ](map=a|(map=a|map=b)).
		bool read_hookup( const std::string& condition, trigger_set_t& set, std::string& error ) {
			std::string       rest      = condition;
			const std::string mtriggers = "var:__mtriggers_enable=1 & ";
			const bool        gated     = rest.rfind( mtriggers, 0 ) == 0;
			if( gated )
				rest = rest.substr( mtriggers.size( ) );
			if( rest.size( ) > 2 && rest.front( ) == '(' && rest.back( ) == ')' )
				rest = rest.substr( 1, rest.size( ) - 2 );

			std::vector< std::string > maps;
			for( const std::string& part : split_maps( rest ) ) {
				if( part.rfind( "map=", 0 ) != 0 ) {
					error = "unsupported load condition \"" + condition + "\"";
					return false;
				}
				maps.push_back( part.substr( 4 ) );
			}
			if( maps != set.m_maps ) {
				error = "the load condition names other maps than the category";
				return false;
			}

			// mtriggers only switch on in challenge mode (unless forced).
			if( gated )
				set.m_conditions.m_categories = { "cm" };

			return true;
		}

		std::string quote_if_needed( const std::string& token ) {
			return token.find_first_of( " \t;" ) == std::string::npos ? token : "\"" + token + "\"";
		}

		std::string vector_option( const char* key, const vector_t& vector ) {
			return std::string( " " ) + key + "=" + format_decimal( vector.m_x ) + "," + format_decimal( vector.m_y ) + "," + format_decimal( vector.m_z );
		}

		std::string join_maps( const std::vector< std::string >& maps, const char* prefix ) {
			std::string out;
			for( std::size_t index = 0; index < maps.size( ); ++index )
				out += ( index ? "|" : "" ) + std::string( prefix ) + maps[ index ];

			return out;
		}
	}

	bool import_sar( const char* text, std::size_t size, std::vector< trigger_set_t >& sets, std::string& error ) {
		sets.clear( );
		trigger_set_t current;
		bool          open = false;

		for( const auto& [ line, tokens ] : split_commands( text, size ) ) {
			const std::string  where   = "line " + std::to_string( line ) + ": ";
			const std::string& command = tokens[ 0 ];

			if( command == "sar_speedrun_cc_start" ) {
				if( open || tokens.size( ) < 2 || tokens[ 1 ].empty( ) ) {
					error = where + ( open ? "a category starts before the last one finished" : "a category needs a name" );
					return false;
				}
				std::map< std::string, std::string > defaults;
				if( !read_options( tokens, 2, defaults, error ) ) {
					error = where + error;
					return false;
				}

				current        = { };
				current.m_name = tokens[ 1 ];
				for( const auto& [ key, value ] : defaults ) {
					if( key == "map" ) {
						current.m_maps = split_maps( value );
					} else if( key == "action" ) {
						if( !parse_action( value.c_str( ), current.m_default_action ) || current.m_default_action == action_t::inherit ) {
							error = where + "unknown action \"" + value + "\"";
							return false;
						}
					} else {
						error = where + "unsupported category default \"" + key + "\"";
						return false;
					}
				}
				open = true;
			} else if( command == "sar_speedrun_cc_rule" ) {
				rule_t rule;
				if( !open ) {
					error = where + "a rule outside a category";
					return false;
				}
				if( !read_rule( tokens, current, rule, error ) ) {
					error = where + error;
					return false;
				}
				current.m_rules.push_back( std::move( rule ) );
			} else if( command == "sar_speedrun_cc_finish" ) {
				if( !open ) {
					error = where + "a finish without a category";
					return false;
				}
				if( !validate( current, error ) ) {
					error = where + error;
					return false;
				}
				sets.push_back( current );
				open = false;
			} else if( command == "sar_on_load" && tokens.size( ) == 5 && tokens[ 1 ] == "cond" && tokens[ 3 ] == "sar_speedrun_category" ) {
				trigger_set_t* target = nullptr;
				for( trigger_set_t& set : sets )
					target = set.m_name == tokens[ 4 ] ? &set : target;
				if( !target ) {
					error = where + "a load hookup for an unknown category \"" + tokens[ 4 ] + "\"";
					return false;
				}
				if( !read_hookup( tokens[ 2 ], *target, error ) ) {
					error = where + error;
					return false;
				}
			} else {
				error = where + "unknown command \"" + command + "\"";
				return false;
			}
		}

		if( open ) {
			error = "the last category never finished";
			return false;
		}

		return true;
	}

	std::string export_sar( const trigger_set_t& set ) {
		std::string out = "sar_speedrun_cc_start \"" + set.m_name + "\" map=" + join_maps( set.m_maps, "" ) + " action=" + action_name( set.m_default_action ) + "\n\n";

		for( const rule_t& rule : set.m_rules ) {
			std::string line = "sar_speedrun_cc_rule \"" + rule.m_name + "\" " + sar_kind_name( rule.m_kind );
			switch( rule.m_kind ) {
			case rule_kind_t::entity:
				if( !rule.m_target_name.empty( ) )
					line += " " + quote_if_needed( "targetname=" + rule.m_target_name );
				if( !rule.m_class_name.empty( ) )
					line += " " + quote_if_needed( "classname=" + rule.m_class_name );
				line += " " + quote_if_needed( "inputname=" + rule.m_input_name );
				if( rule.m_has_parameter )
					line += " " + quote_if_needed( "parameter=" + rule.m_parameter );
				break;
			case rule_kind_t::zone:
			case rule_kind_t::portal:
			case rule_kind_t::jump:
				line += vector_option( "center", rule.m_zone.m_center ) + vector_option( "size", rule.m_zone.m_size ) + " angle=" + format_decimal( rule.m_zone.m_angle );
				if( rule.m_portal != -1 )
					line += rule.m_portal == 0 ? " portal=blue" : " portal=orange";
				break;
			default:
				break;
			}

			if( rule.m_player != -1 )
				line += " player=" + std::to_string( rule.m_player );
			if( !rule.m_after.empty( ) )
				line += " " + quote_if_needed( "ccafter=" + rule.m_after );
			if( rule.m_cycle_every != 0 )
				line += " cycle=" + std::to_string( rule.m_cycle_start ) + "," + std::to_string( rule.m_cycle_every );
			if( rule.m_action != action_t::inherit )
				line += std::string( " action=" ) + action_name( rule.m_action );
			out += line + "\n";
		}

		out += "\nsar_speedrun_cc_finish\n\n";

		const bool        gated = set.m_conditions.m_categories.size( ) == 1 && set.m_conditions.m_categories[ 0 ] == "cm";
		const std::string maps  = set.m_maps.size( ) == 1 ? "map=" + set.m_maps[ 0 ] : "(" + join_maps( set.m_maps, "map=" ) + ")";
		out += "sar_on_load cond \"" + std::string( gated ? "var:__mtriggers_enable=1 & " : "" ) + maps + "\" sar_speedrun_category \"" + set.m_name + "\"\n";

		return out;
	}
}
