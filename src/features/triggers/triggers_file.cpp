#include "json.h"
#include "text.h"
#include "triggers.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace p2sr::triggers {
	namespace {
		// ---- reading ----

		bool read_string( const json::value_t& object, const char* key, std::string& out, bool required, std::string& error ) {
			const json::value_t* value = json::member( object, key );
			if( !value || value->m_type == json::type_t::null ) {
				if( required )
					error = std::string( "missing \"" ) + key + "\"";
				return !required;
			}
			if( value->m_type != json::type_t::string ) {
				error = std::string( "\"" ) + key + "\" must be text";
				return false;
			}
			out = value->m_text;
			return true;
		}

		bool read_vector( const json::value_t& object, const char* key, vector_t& out, std::string& error ) {
			const json::value_t* value = json::member( object, key );
			if( !value || value->m_type != json::type_t::array || value->m_items.size( ) != 3 ) {
				error = std::string( "\"" ) + key + "\" must be three numbers";
				return false;
			}
			float* parts[]{ &out.m_x, &out.m_y, &out.m_z };
			for( std::size_t index = 0; index < 3; ++index ) {
				if( value->m_items[ index ].m_type != json::type_t::number ) {
					error = std::string( "\"" ) + key + "\" must be three numbers";
					return false;
				}
				*parts[ index ] = static_cast< float >( value->m_items[ index ].m_number );
			}
			return true;
		}

		bool read_integer( const json::value_t& object, const char* key, std::int32_t& out, std::string& error ) {
			const json::value_t* value = json::member( object, key );
			if( !value )
				return true;
			if( value->m_type != json::type_t::number || !value->m_integral ) {
				error = std::string( "\"" ) + key + "\" must be a whole number";
				return false;
			}
			out = static_cast< std::int32_t >( value->m_integer );
			return true;
		}

		bool read_rule( const json::value_t& object, rule_t& rule, std::string& error ) {
			if( object.m_type != json::type_t::object ) {
				error = "a rule must be an object";
				return false;
			}

			std::string kind, action;
			if( !read_string( object, "name", rule.m_name, true, error ) || !read_string( object, "kind", kind, true, error ) || !read_string( object, "action", action, false, error ) )
				return false;
			if( !parse_kind( kind.c_str( ), rule.m_kind ) ) {
				error = "unknown kind \"" + kind + "\"";
				return false;
			}
			if( !action.empty( ) && ( !parse_action( action.c_str( ), rule.m_action ) || rule.m_action == action_t::inherit ) ) {
				error = "unknown action \"" + action + "\"";
				return false;
			}
			if( !read_integer( object, "player", rule.m_player, error ) || !read_string( object, "after", rule.m_after, false, error ) )
				return false;

			if( const json::value_t* cycle = json::member( object, "cycle" ) ) {
				if( cycle->m_type != json::type_t::array || cycle->m_items.size( ) != 2 || !cycle->m_items[ 0 ].m_integral || !cycle->m_items[ 1 ].m_integral ) {
					error = "\"cycle\" must be [start, every]";
					return false;
				}
				rule.m_cycle_start = static_cast< std::int32_t >( cycle->m_items[ 0 ].m_integer );
				rule.m_cycle_every = static_cast< std::int32_t >( cycle->m_items[ 1 ].m_integer );
			}

			switch( rule.m_kind ) {
			case rule_kind_t::entity:
				if( !read_string( object, "target_name", rule.m_target_name, false, error ) || !read_string( object, "class_name", rule.m_class_name, false, error ) ||
				    !read_string( object, "input", rule.m_input_name, true, error ) || !read_string( object, "parameter", rule.m_parameter, false, error ) )
					return false;
				rule.m_has_parameter = json::member( object, "parameter" ) != nullptr;
				break;

			case rule_kind_t::portal:
			case rule_kind_t::zone:
			case rule_kind_t::jump: {
				if( !read_vector( object, "center", rule.m_zone.m_center, error ) || !read_vector( object, "size", rule.m_zone.m_size, error ) )
					return false;
				const json::value_t* angle = json::member( object, "angle" );
				if( angle && angle->m_type != json::type_t::number ) {
					error = "\"angle\" must be a number";
					return false;
				}
				rule.m_zone.m_angle = angle ? static_cast< float >( angle->m_number ) : 0.0f;

				std::string portal;
				if( !read_string( object, "portal", portal, false, error ) )
					return false;
				if( !portal.empty( ) ) {
					if( portal != "blue" && portal != "orange" ) {
						error = "\"portal\" must be \"blue\" or \"orange\"";
						return false;
					}
					rule.m_portal = portal == "blue" ? 0 : 1;
				}
				break;
			}

			default:
				break;
			}

			return true;
		}

		// ---- writing ----

		std::string quoted( const std::string& text ) {
			std::string out = "\"";
			for( const char character : text ) {
				const auto byte = static_cast< unsigned char >( character );
				if( character == '"' || character == '\\' ) {
					out += '\\';
					out += character;
				} else if( byte < 0x20 ) {
					char escape[ 8 ];
					std::snprintf( escape, sizeof( escape ), "\\u%04x", byte );
					out += escape;
				} else {
					out += character;
				}
			}

			return out + "\"";
		}

		std::string vector_text( const vector_t& vector ) {
			return "[ " + format_decimal( vector.m_x ) + ", " + format_decimal( vector.m_y ) + ", " + format_decimal( vector.m_z ) + " ]";
		}

		std::string read_text_file( const std::string& path, bool& exists ) {
			std::ifstream file( std::filesystem::u8path( path ), std::ios::binary );
			exists = static_cast< bool >( file );
			std::ostringstream text;
			if( exists )
				text << file.rdbuf( );

			return text.str( );
		}

		std::string set_file( const char* user_data, const char* folder, const char* map ) {
			return std::string( user_data ? user_data : "" ) + "/triggers/" + folder + "/" + ( map ? map : "" ) + ".triggers.json";
		}
	}

	bool read_set( const char* text, std::size_t size, trigger_set_t& set, std::string& error ) {
		set = { };
		json::value_t root;
		std::string   parse_error;
		if( !json::parse( text, size, root, &parse_error ) ) {
			error = "not valid JSON: " + parse_error;
			return false;
		}
		if( root.m_type != json::type_t::object ) {
			error = "the file must hold one object";
			return false;
		}

		set.m_version = 0;
		if( !read_integer( root, "version", set.m_version, error ) || !read_string( root, "name", set.m_name, true, error ) )
			return false;
		if( set.m_version > format_version ) {
			error = "made by a newer client (version " + std::to_string( set.m_version ) + ")";
			return false;
		}

		const json::value_t* maps = json::member( root, "maps" );
		if( !maps || maps->m_type != json::type_t::array ) {
			error = "\"maps\" must be a list of map names";
			return false;
		}
		for( const json::value_t& map : maps->m_items ) {
			if( map.m_type != json::type_t::string || map.m_text.empty( ) ) {
				error = "\"maps\" must be a list of map names";
				return false;
			}
			set.m_maps.push_back( map.m_text );
		}

		std::string action = "split";
		if( !read_string( root, "default_action", action, false, error ) )
			return false;
		if( !parse_action( action.c_str( ), set.m_default_action ) ) {
			error = "unknown default action \"" + action + "\"";
			return false;
		}

		if( const json::value_t* conditions = json::member( root, "conditions" ) ) {
			if( const json::value_t* coop = json::member( *conditions, "coop" ) ) {
				if( coop->m_type != json::type_t::boolean ) {
					error = "\"coop\" must be true or false";
					return false;
				}
				set.m_conditions.m_coop = coop->m_boolean ? 1 : 0;
			}
			if( const json::value_t* categories = json::member( *conditions, "categories" ) ) {
				for( const json::value_t& category : categories->m_items ) {
					if( category.m_type != json::type_t::string ) {
						error = "\"categories\" must be a list of names";
						return false;
					}
					set.m_conditions.m_categories.push_back( category.m_text );
				}
			}
		}

		if( const json::value_t* source = json::member( root, "source" ) ) {
			if( !read_string( *source, "upstream", set.m_source.m_upstream, false, error ) || !read_string( *source, "commit", set.m_source.m_commit, false, error ) ||
			    !read_string( *source, "file", set.m_source.m_file, false, error ) )
				return false;
		}

		const json::value_t* rules = json::member( root, "rules" );
		if( !rules || rules->m_type != json::type_t::array ) {
			error = "\"rules\" must be a list";
			return false;
		}
		for( std::size_t index = 0; index < rules->m_items.size( ); ++index ) {
			rule_t rule;
			if( !read_rule( rules->m_items[ index ], rule, error ) ) {
				error = "rule " + std::to_string( index + 1 ) + ": " + error;
				return false;
			}
			set.m_rules.push_back( std::move( rule ) );
		}

		return validate( set, error );
	}

	std::string write_set( const trigger_set_t& set ) {
		std::string out = "{\n";
		out += "  \"version\": " + std::to_string( set.m_version ) + ",\n";
		out += "  \"name\": " + quoted( set.m_name ) + ",\n";
		out += "  \"maps\": [";
		for( std::size_t index = 0; index < set.m_maps.size( ); ++index )
			out += ( index ? ", " : " " ) + quoted( set.m_maps[ index ] ) + ( index + 1 == set.m_maps.size( ) ? " " : "" );
		out += "],\n";
		out += "  \"default_action\": " + quoted( action_name( set.m_default_action ) ) + ",\n";

		const bool has_conditions = set.m_conditions.m_coop != -1 || !set.m_conditions.m_categories.empty( );
		if( has_conditions ) {
			out += "  \"conditions\": {";
			bool first = true;
			if( set.m_conditions.m_coop != -1 ) {
				out += std::string( " \"coop\": " ) + ( set.m_conditions.m_coop ? "true" : "false" );
				first = false;
			}
			if( !set.m_conditions.m_categories.empty( ) ) {
				out += std::string( first ? " " : ", " ) + "\"categories\": [";
				for( std::size_t index = 0; index < set.m_conditions.m_categories.size( ); ++index )
					out += ( index ? ", " : " " ) + quoted( set.m_conditions.m_categories[ index ] ) + ( index + 1 == set.m_conditions.m_categories.size( ) ? " " : "" );
				out += "]";
			}
			out += " },\n";
		}

		if( !set.m_source.m_upstream.empty( ) || !set.m_source.m_commit.empty( ) || !set.m_source.m_file.empty( ) )
			out += "  \"source\": { \"upstream\": " + quoted( set.m_source.m_upstream ) + ", \"commit\": " + quoted( set.m_source.m_commit ) + ", \"file\": " + quoted( set.m_source.m_file ) + " },\n";

		out += "  \"rules\": [\n";
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const rule_t& rule = set.m_rules[ index ];
			out += "    { \"name\": " + quoted( rule.m_name ) + ", \"kind\": " + quoted( kind_name( rule.m_kind ) );
			if( rule.m_action != action_t::inherit )
				out += ", \"action\": " + quoted( action_name( rule.m_action ) );

			switch( rule.m_kind ) {
			case rule_kind_t::entity:
				if( !rule.m_target_name.empty( ) )
					out += ", \"target_name\": " + quoted( rule.m_target_name );
				if( !rule.m_class_name.empty( ) )
					out += ", \"class_name\": " + quoted( rule.m_class_name );
				out += ", \"input\": " + quoted( rule.m_input_name );
				if( rule.m_has_parameter )
					out += ", \"parameter\": " + quoted( rule.m_parameter );
				break;
			case rule_kind_t::zone:
			case rule_kind_t::portal:
			case rule_kind_t::jump:
				out += ", \"center\": " + vector_text( rule.m_zone.m_center ) + ", \"size\": " + vector_text( rule.m_zone.m_size ) + ", \"angle\": " + format_decimal( rule.m_zone.m_angle );
				if( rule.m_portal != -1 )
					out += std::string( ", \"portal\": " ) + ( rule.m_portal == 0 ? "\"blue\"" : "\"orange\"" );
				break;
			default:
				break;
			}

			if( rule.m_player != -1 )
				out += ", \"player\": " + std::to_string( rule.m_player );
			if( !rule.m_after.empty( ) )
				out += ", \"after\": " + quoted( rule.m_after );
			if( rule.m_cycle_every != 0 )
				out += ", \"cycle\": [ " + std::to_string( rule.m_cycle_start ) + ", " + std::to_string( rule.m_cycle_every ) + " ]";
			out += index + 1 == set.m_rules.size( ) ? " }\n" : " },\n";
		}
		out += "  ]\n}\n";

		return out;
	}

	std::string base_path( const char* user_data, const char* map ) {
		return set_file( user_data, "base", map );
	}

	std::string user_path( const char* user_data, const char* map ) {
		return set_file( user_data, "user", map );
	}

	bool load_for_map( const char* user_data, const char* map, trigger_set_t& set, std::string& error ) {
		error.clear( );
		if( !user_data || !user_data[ 0 ] || !map || !map[ 0 ] )
			return false;

		// the player's own file wins over the base set for this map.
		for( const std::string& path : { user_path( user_data, map ), base_path( user_data, map ) } ) {
			bool              exists = false;
			const std::string text   = read_text_file( path, exists );
			if( !exists )
				continue;

			if( !read_set( text.data( ), text.size( ), set, error ) ) {
				error = path + ": " + error;
				return false;
			}
			return true;
		}

		return false;
	}
}
