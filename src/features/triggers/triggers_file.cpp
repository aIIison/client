#include "files.h"
#include "json.h"
#include "text.h"
#include "triggers.h"

#include <algorithm>

// the <map>.triggers.json format: reading a set, writing one, and finding the set for a map.
namespace p2sr::triggers {
	namespace {
		// ---- reading ----

		bool read_string( const json::value_t& object, const char* key, std::string& out, bool required,
		                  std::string& error ) {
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

		bool read_cycle( const json::value_t& object, rule_t& rule, std::string& error ) {
			const json::value_t* cycle = json::member( object, "cycle" );
			if( !cycle )
				return true;

			const bool pair = cycle->m_type == json::type_t::array && cycle->m_items.size( ) == 2;
			if( !pair || !cycle->m_items[ 0 ].m_integral || !cycle->m_items[ 1 ].m_integral ) {
				error = "\"cycle\" must be [start, every]";
				return false;
			}

			rule.m_cycle_start = static_cast< std::int32_t >( cycle->m_items[ 0 ].m_integer );
			rule.m_cycle_every = static_cast< std::int32_t >( cycle->m_items[ 1 ].m_integer );

			return true;
		}

		// what an entity rule holds: which entity, and what it is told.
		bool read_entity( const json::value_t& object, rule_t& rule, std::string& error ) {
			rule.m_has_parameter = json::member( object, "parameter" ) != nullptr;

			return read_string( object, "target_name", rule.m_target_name, false, error ) &&
			       read_string( object, "class_name", rule.m_class_name, false, error ) &&
			       read_string( object, "input", rule.m_input_name, true, error ) &&
			       read_string( object, "parameter", rule.m_parameter, false, error );
		}

		// what a zone, portal or jump rule holds: its box, and the portal's colour.
		bool read_zone( const json::value_t& object, rule_t& rule, std::string& error ) {
			if( !read_vector( object, "center", rule.m_zone.m_center, error ) ||
			    !read_vector( object, "size", rule.m_zone.m_size, error ) )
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

			// either colour when it names none.
			if( portal.empty( ) )
				return true;

			if( portal != "blue" && portal != "orange" ) {
				error = "\"portal\" must be \"blue\" or \"orange\"";
				return false;
			}

			rule.m_portal = portal == "blue" ? 0 : 1;
			return true;
		}

		bool read_rule( const json::value_t& object, rule_t& rule, std::string& error ) {
			if( object.m_type != json::type_t::object ) {
				error = "a rule must be an object";
				return false;
			}

			// what every rule has: a name, a kind and maybe an action.
			std::string kind, action;

			if( !read_string( object, "name", rule.m_name, true, error ) ||
			    !read_string( object, "kind", kind, true, error ) ||
			    !read_string( object, "action", action, false, error ) )
				return false;

			if( !parse_kind( kind.c_str( ), rule.m_kind ) ) {
				error = "unknown kind \"" + kind + "\"";
				return false;
			}

			if( !action.empty( ) ) {
				const bool known = parse_action( action.c_str( ), rule.m_action );
				if( !known || rule.m_action == action_t::inherit ) {
					error = "unknown action \"" + action + "\"";
					return false;
				}
			}

			// when it may fire.
			if( !read_integer( object, "player", rule.m_player, error ) ||
			    !read_string( object, "after", rule.m_after, false, error ) || !read_cycle( object, rule, error ) )
				return false;

			// what it watches.
			if( rule.m_kind == rule_kind_t::entity )
				return read_entity( object, rule, error );

			return !uses_zone( rule.m_kind ) || read_zone( object, rule, error );
		}

		bool read_maps( const json::value_t& root, trigger_set_t& set, std::string& error ) {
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

			return true;
		}

		// when the set applies; always, when the file doesn't say.
		bool read_conditions( const json::value_t& root, conditions_t& out, std::string& error ) {
			const json::value_t* conditions = json::member( root, "conditions" );
			if( !conditions )
				return true;

			// coop, single player or both.
			if( const json::value_t* coop = json::member( *conditions, "coop" ) ) {
				if( coop->m_type != json::type_t::boolean ) {
					error = "\"coop\" must be true or false";
					return false;
				}

				out.m_coop = coop->m_boolean ? 1 : 0;
			}

			// which categories.
			const json::value_t* categories = json::member( *conditions, "categories" );
			if( !categories )
				return true;

			for( const json::value_t& category : categories->m_items ) {
				if( category.m_type != json::type_t::string ) {
					error = "\"categories\" must be a list of names";
					return false;
				}

				out.m_categories.push_back( category.m_text );
			}

			return true;
		}

		bool read_source( const json::value_t& root, source_t& out, std::string& error ) {
			const json::value_t* source = json::member( root, "source" );
			if( !source )
				return true;

			return read_string( *source, "upstream", out.m_upstream, false, error ) &&
			       read_string( *source, "commit", out.m_commit, false, error ) &&
			       read_string( *source, "file", out.m_file, false, error );
		}

		bool read_rules( const json::value_t& root, trigger_set_t& set, std::string& error ) {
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

			return true;
		}

		// ---- writing ----

		std::string vector_text( const vector_t& vector ) {
			return "[ " + format_decimal( vector.m_x ) + ", " + format_decimal( vector.m_y ) + ", " +
			       format_decimal( vector.m_z ) + " ]";
		}

		// [ "one", "two" ]
		std::string list_text( const std::vector< std::string >& items ) {
			std::string out = "[";

			for( std::size_t index = 0; index < items.size( ); ++index )
				out += ( index ? ", " : " " ) + json::quoted( items[ index ] );

			return out + ( items.empty( ) ? "]" : " ]" );
		}

		// one key and its text inside a rule: , "key": "text"
		std::string text_field( const char* key, const std::string& text ) {
			return std::string( ", \"" ) + key + "\": " + json::quoted( text );
		}

		std::string conditions_text( const conditions_t& conditions ) {
			std::string out = "{";

			if( conditions.m_coop != -1 )
				out += std::string( " \"coop\": " ) + ( conditions.m_coop ? "true" : "false" );

			if( !conditions.m_categories.empty( ) ) {
				out += conditions.m_coop != -1 ? ", " : " ";
				out += "\"categories\": " + list_text( conditions.m_categories );
			}

			return out + " }";
		}

		// what the rule watches.
		std::string watched_text( const rule_t& rule ) {
			std::string out;

			if( rule.m_kind == rule_kind_t::entity ) {
				if( !rule.m_target_name.empty( ) )
					out += text_field( "target_name", rule.m_target_name );

				if( !rule.m_class_name.empty( ) )
					out += text_field( "class_name", rule.m_class_name );

				out += text_field( "input", rule.m_input_name );

				if( rule.m_has_parameter )
					out += text_field( "parameter", rule.m_parameter );
			}
			else if( uses_zone( rule.m_kind ) ) {
				out += ", \"center\": " + vector_text( rule.m_zone.m_center );
				out += ", \"size\": " + vector_text( rule.m_zone.m_size );
				out += ", \"angle\": " + format_decimal( rule.m_zone.m_angle );

				if( rule.m_portal != -1 )
					out += text_field( "portal", rule.m_portal == 0 ? "blue" : "orange" );
			}

			return out;
		}

		std::string rule_text( const rule_t& rule ) {
			std::string out = "{ \"name\": " + json::quoted( rule.m_name );
			out += text_field( "kind", kind_name( rule.m_kind ) );

			if( rule.m_action != action_t::inherit )
				out += text_field( "action", action_name( rule.m_action ) );

			out += watched_text( rule );

			// when it may fire.
			if( rule.m_player != -1 )
				out += ", \"player\": " + std::to_string( rule.m_player );

			if( !rule.m_after.empty( ) )
				out += text_field( "after", rule.m_after );

			if( rule.m_cycle_every != 0 )
				out += ", \"cycle\": [ " + std::to_string( rule.m_cycle_start ) + ", " +
				       std::to_string( rule.m_cycle_every ) + " ]";

			return out + " }";
		}

		std::string set_file( const char* user_data, const char* folder, const char* map ) {
			const std::string root = user_data ? user_data : "";
			const std::string name = map ? map : "";

			return root + "/triggers/" + folder + "/" + name + std::string{ set_extension };
		}
	}

	bool read_set( const char* text, std::size_t size, trigger_set_t& set, std::string& error ) {
		set = { };

		// one JSON object.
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

		// who made it?
		set.m_version = 0;
		if( !read_integer( root, "version", set.m_version, error ) ||
		    !read_string( root, "name", set.m_name, true, error ) )
			return false;

		if( set.m_version > format_version ) {
			error = "made by a newer client (version " + std::to_string( set.m_version ) + ")";
			return false;
		}

		if( !read_maps( root, set, error ) )
			return false;

		// what its rules do when they don't say.
		std::string action = "split";
		if( !read_string( root, "default_action", action, false, error ) )
			return false;

		if( !parse_action( action.c_str( ), set.m_default_action ) ) {
			error = "unknown default action \"" + action + "\"";
			return false;
		}

		if( !read_conditions( root, set.m_conditions, error ) || !read_source( root, set.m_source, error ) ||
		    !read_rules( root, set, error ) )
			return false;

		return validate( set, error );
	}

	std::string write_set( const trigger_set_t& set ) {
		std::string out = "{\n";
		out += "  \"version\": " + std::to_string( set.m_version ) + ",\n";
		out += "  \"name\": " + json::quoted( set.m_name ) + ",\n";
		out += "  \"maps\": " + list_text( set.m_maps ) + ",\n";
		out += "  \"default_action\": " + json::quoted( action_name( set.m_default_action ) ) + ",\n";

		// when it applies and where it came from, when it says.
		if( set.m_conditions.m_coop != -1 || !set.m_conditions.m_categories.empty( ) )
			out += "  \"conditions\": " + conditions_text( set.m_conditions ) + ",\n";

		const source_t& source = set.m_source;
		if( !source.m_upstream.empty( ) || !source.m_commit.empty( ) || !source.m_file.empty( ) ) {
			out += "  \"source\": { \"upstream\": " + json::quoted( source.m_upstream );
			out += text_field( "commit", source.m_commit );
			out += text_field( "file", source.m_file ) + " },\n";
		}

		// a line for each rule.
		out += "  \"rules\": [\n";

		for( std::size_t index = 0; index < set.m_rules.size( ); ++index )
			out += "    " + rule_text( set.m_rules[ index ] ) + ( index + 1 == set.m_rules.size( ) ? "\n" : ",\n" );

		out += "  ]\n}\n";

		return out;
	}

	std::string map_of_file( const std::string& file_name ) {
		const std::size_t length = file_name.size( ) - std::min( file_name.size( ), set_extension.size( ) );
		if( length == 0 || file_name.compare( length, std::string::npos, set_extension ) != 0 )
			return { };

		return file_name.substr( 0, length );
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
			std::string text;

			if( !read_file( path, text ) )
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
