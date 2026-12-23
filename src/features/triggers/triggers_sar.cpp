#include "triggers.h"

#include "cfg_text.h"
#include "text.h"

#include <algorithm>
#include <map>

// clang-format off
// SAR's category creator commands, read and written, as the community's mtriggers set uses them:
//   sar_speedrun_cc_start "<category>" map=<a>|<b> action=<default>
//   sar_speedrun_cc_rule "<rule>" <type> [key=value]...
//   sar_speedrun_cc_finish
//   sar_on_load cond "var:__mtriggers_enable=1 & map=<a>" sar_speedrun_category "<category>"
// from SAR's documentation (docs/cvars.md) and the set itself.
// clang-format on
namespace p2sr::triggers {
	namespace {
		using tokens_t  = std::vector< std::string >;
		using options_t = std::map< std::string, std::string >;

		// the key=value words after the first ones of a command.
		bool read_options( const tokens_t& tokens, std::size_t first, options_t& options, std::string& error ) {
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

		// "a|b|c"; empty names are left out.
		std::vector< std::string > split_maps( const std::string& maps ) {
			std::vector< std::string > out;
			std::size_t                start = 0;

			while( start <= maps.size( ) ) {
				const std::size_t end = std::min( maps.find( '|', start ), maps.size( ) );
				if( end > start )
					out.push_back( maps.substr( start, end - start ) );

				start = end + 1;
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
				if( comma == std::string::npos ||
				    !read_number( trim( text.substr( start, comma - start ) ), *parts[ index ] ) )
					return false;

				start = comma + 1;
			}

			return true;
		}

		bool read_action( const std::string& text, action_t& action, std::string& error ) {
			if( parse_action( text.c_str( ), action ) && action != action_t::inherit )
				return true;

			error = "unknown action \"" + text + "\"";
			return false;
		}

		// "start,every"
		bool read_cycle( const std::string& text, rule_t& rule ) {
			const std::size_t comma = text.find( ',' );
			if( comma == std::string::npos )
				return false;

			return parse_whole( text.substr( 0, comma ).c_str( ), rule.m_cycle_start ) &&
			       parse_whole( text.substr( comma + 1 ).c_str( ), rule.m_cycle_every );
		}

		// what became of one option of a rule.
		enum class option_t : std::uint8_t {
			read,
			bad_value,
			unknown
		};

		option_t read_or_bad( bool read ) noexcept {
			return read ? option_t::read : option_t::bad_value;
		}

		option_t read_entity_option( const std::string& key, const std::string& value, rule_t& rule ) {
			if( key == "targetname" )
				rule.m_target_name = value;
			else if( key == "classname" )
				rule.m_class_name = value;
			else if( key == "inputname" )
				rule.m_input_name = value;
			else if( key == "parameter" ) {
				rule.m_parameter     = value;
				rule.m_has_parameter = true;
			}
			else
				return option_t::unknown;

			return option_t::read;
		}

		option_t read_zone_option( const std::string& key, const std::string& value, rule_t& rule ) {
			if( key == "center" )
				return read_or_bad( read_vector( value, rule.m_zone.m_center ) );

			if( key == "size" )
				return read_or_bad( read_vector( value, rule.m_zone.m_size ) );

			if( key == "angle" )
				return read_or_bad( read_number( value, rule.m_zone.m_angle ) );

			if( rule.m_kind != rule_kind_t::portal || key != "portal" )
				return option_t::unknown;

			rule.m_portal = value == "blue" ? 0 : 1;
			return read_or_bad( value == "blue" || value == "orange" );
		}

		option_t read_option( const std::string& key, const std::string& value, const trigger_set_t& set,
		                      rule_t& rule ) {
			if( key == "player" )
				return read_or_bad( parse_whole( value.c_str( ), rule.m_player ) );

			if( key == "cycle" )
				return read_or_bad( read_cycle( value, rule ) );

			if( key == "ccafter" ) {
				rule.m_after = value;
				return option_t::read;
			}

			// SAR stores "<category> - <rule>".
			if( key == "after" ) {
				const std::string prefix = set.m_name + " - ";
				rule.m_after             = value.rfind( prefix, 0 ) == 0 ? value.substr( prefix.size( ) ) : value;

				return option_t::read;
			}

			// the rest is about what the rule watches.
			if( rule.m_kind == rule_kind_t::entity )
				return read_entity_option( key, value, rule );

			return uses_zone( rule.m_kind ) ? read_zone_option( key, value, rule ) : option_t::unknown;
		}

		// one sar_speedrun_cc_rule of the category set.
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

			options_t options;

			if( !read_options( tokens, 3, options, error ) )
				return false;

			for( const auto& [ key, value ] : options ) {
				if( key == "action" ) {
					if( !read_action( value, rule.m_action, error ) )
						return false;

					continue;
				}

				// our sets hold their maps once; a rule for other maps can't be kept.
				if( key == "map" ) {
					if( split_maps( value ) != set.m_maps ) {
						error = "a rule for other maps than its category's isn't supported";
						return false;
					}

					continue;
				}

				const option_t result = read_option( key, value, set, rule );
				if( result == option_t::unknown ) {
					error = "unknown option \"" + key + "\" for a " + tokens[ 2 ] + " rule";
					return false;
				}

				if( result == option_t::bad_value ) {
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

			// does it wait for the mtriggers switch?
			const bool gated = rest.rfind( mtriggers, 0 ) == 0;
			if( gated )
				rest = rest.substr( mtriggers.size( ) );

			// which maps?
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

		std::string vector_option( const char* key, const vector_t& vector ) {
			return std::string( " " ) + key + "=" + format_decimal( vector.m_x ) + "," + format_decimal( vector.m_y ) +
			       "," + format_decimal( vector.m_z );
		}

		std::string join_maps( const std::vector< std::string >& maps, const char* prefix ) {
			std::string out;

			for( std::size_t index = 0; index < maps.size( ); ++index )
				out += ( index ? "|" : "" ) + std::string( prefix ) + maps[ index ];

			return out;
		}

		// the sets of a cfg, a command at a time. each command returns false with
		// an error when it can't be understood.
		struct importer_t {
			std::vector< trigger_set_t >& m_sets;
			trigger_set_t                 m_current;  // the category being read
			bool                          m_open{ };  // it started and hasn't finished

			bool read( const tokens_t& tokens, std::string& error ) {
				const std::string& command = tokens[ 0 ];

				if( command == "sar_speedrun_cc_start" )
					return start( tokens, error );

				if( command == "sar_speedrun_cc_rule" )
					return rule( tokens, error );

				if( command == "sar_speedrun_cc_finish" )
					return finish( error );

				const bool condition = command == "sar_on_load" && tokens.size( ) == 5 && tokens[ 1 ] == "cond";
				if( condition && tokens[ 3 ] == "sar_speedrun_category" )
					return hookup( tokens, error );

				error = "unknown command \"" + command + "\"";
				return false;
			}

			bool start( const tokens_t& tokens, std::string& error ) {
				if( m_open ) {
					error = "a category starts before the last one finished";
					return false;
				}

				if( tokens.size( ) < 2 || tokens[ 1 ].empty( ) ) {
					error = "a category needs a name";
					return false;
				}

				options_t defaults;

				if( !read_options( tokens, 2, defaults, error ) )
					return false;

				m_current        = { };
				m_current.m_name = tokens[ 1 ];

				// its maps, and what its rules do when they don't say.
				for( const auto& [ key, value ] : defaults ) {
					if( key == "map" )
						m_current.m_maps = split_maps( value );
					else if( key != "action" ) {
						error = "unsupported category default \"" + key + "\"";
						return false;
					}
					else if( !read_action( value, m_current.m_default_action, error ) )
						return false;
				}

				m_open = true;
				return true;
			}

			bool rule( const tokens_t& tokens, std::string& error ) {
				if( !m_open ) {
					error = "a rule outside a category";
					return false;
				}

				rule_t rule;
				if( !read_rule( tokens, m_current, rule, error ) )
					return false;

				m_current.m_rules.push_back( std::move( rule ) );
				return true;
			}

			bool finish( std::string& error ) {
				if( !m_open ) {
					error = "a finish without a category";
					return false;
				}

				if( !validate( m_current, error ) )
					return false;

				m_sets.push_back( m_current );
				m_open = false;

				return true;
			}

			// says when a category that finished is used.
			bool hookup( const tokens_t& tokens, std::string& error ) {
				trigger_set_t* target = nullptr;

				for( trigger_set_t& set : m_sets )
					target = set.m_name == tokens[ 4 ] ? &set : target;

				if( !target ) {
					error = "a load hookup for an unknown category \"" + tokens[ 4 ] + "\"";
					return false;
				}

				return read_hookup( tokens[ 2 ], *target, error );
			}
		};

		// what the rule watches.
		std::string watched_text( const rule_t& rule ) {
			std::string out;

			if( rule.m_kind == rule_kind_t::entity ) {
				if( !rule.m_target_name.empty( ) )
					out += " " + cfg_word( "targetname=" + rule.m_target_name );

				if( !rule.m_class_name.empty( ) )
					out += " " + cfg_word( "classname=" + rule.m_class_name );

				out += " " + cfg_word( "inputname=" + rule.m_input_name );

				if( rule.m_has_parameter )
					out += " " + cfg_word( "parameter=" + rule.m_parameter );
			}
			else if( uses_zone( rule.m_kind ) ) {
				out += vector_option( "center", rule.m_zone.m_center );
				out += vector_option( "size", rule.m_zone.m_size );
				out += " angle=" + format_decimal( rule.m_zone.m_angle );

				if( rule.m_portal != -1 )
					out += rule.m_portal == 0 ? " portal=blue" : " portal=orange";
			}

			return out;
		}

		std::string rule_text( const rule_t& rule ) {
			std::string out = "sar_speedrun_cc_rule \"" + rule.m_name + "\" " + sar_kind_name( rule.m_kind );
			out += watched_text( rule );

			// when it may fire.
			if( rule.m_player != -1 )
				out += " player=" + std::to_string( rule.m_player );

			if( !rule.m_after.empty( ) )
				out += " " + cfg_word( "ccafter=" + rule.m_after );

			if( rule.m_cycle_every != 0 )
				out += " cycle=" + std::to_string( rule.m_cycle_start ) + "," + std::to_string( rule.m_cycle_every );

			if( rule.m_action != action_t::inherit )
				out += std::string( " action=" ) + action_name( rule.m_action );

			return out;
		}
	}

	bool import_sar( const char* text, std::size_t size, std::vector< trigger_set_t >& sets, std::string& error ) {
		sets.clear( );
		importer_t importer{ sets, {} };

		for( const cfg_command_t& command : split_cfg( text, size ) ) {
			if( !importer.read( command.m_words, error ) ) {
				error = "line " + std::to_string( command.m_line ) + ": " + error;
				return false;
			}
		}

		if( importer.m_open ) {
			error = "the last category never finished";
			return false;
		}

		return true;
	}

	std::string export_sar( const trigger_set_t& set ) {
		std::string out = "sar_speedrun_cc_start \"" + set.m_name + "\" map=" + join_maps( set.m_maps, "" ) +
		                  " action=" + action_name( set.m_default_action ) + "\n\n";

		for( const rule_t& rule : set.m_rules )
			out += rule_text( rule ) + "\n";

		out += "\nsar_speedrun_cc_finish\n\n";

		// the hookup: on which maps, and only with mtriggers on for a challenge mode set.
		const std::vector< std::string >& categories = set.m_conditions.m_categories;
		const bool                        gated      = categories.size( ) == 1 && categories[ 0 ] == "cm";

		std::string condition = join_maps( set.m_maps, "map=" );
		if( set.m_maps.size( ) != 1 )
			condition = "(" + condition + ")";

		if( gated )
			condition = "var:__mtriggers_enable=1 & " + condition;

		out += "sar_on_load cond \"" + condition + "\" sar_speedrun_category \"" + set.m_name + "\"\n";

		return out;
	}
}
