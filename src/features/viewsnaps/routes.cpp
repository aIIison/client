#include "routes.h"

#include "files.h"
#include "folders.h"
#include "json.h"
#include "snap_math.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <system_error>

namespace p2sr::viewsnaps {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* kind_words[]{ "snap", "turn", "fixed", "mini" };
		constexpr const char* lock_words[]{ "both", "yaw", "pitch" };

		std::string number_text( double value ) {
			char text[ 32 ];
			std::snprintf( text, sizeof( text ), "%.9g", value );

			return text;
		}

		// reads a step's kind and lock. false for a kind nobody wrote.
		bool parse_kind( const std::string& word, const std::string& lock, snap_step_t& out ) noexcept {
			out.m_lock = axis_lock_t::both;

			for( std::size_t index = 0; index < std::size( lock_words ); ++index ) {
				if( lock == lock_words[ index ] )
					out.m_lock = static_cast< axis_lock_t >( index );
			}

			for( std::size_t index = 0; index < std::size( kind_words ); ++index ) {
				if( word != kind_words[ index ] )
					continue;

				// a kind that takes no lock drops the one written.
				out.m_kind = static_cast< snap_kind_t >( index );
				if( !kind_locks( out.m_kind ) )
					out.m_lock = axis_lock_t::both;

				return true;
			}

			// version 2's kinds: a snap, two of them with a lock.
			out.m_kind = snap_kind_t::snap;

			if( word == "pitch_only" || word == "yaw_only" )
				out.m_lock = word == "pitch_only" ? axis_lock_t::pitch_only : axis_lock_t::yaw_only;

			return word == "full" || word == "pitch_only" || word == "yaw_only";
		}

		float finite_number( const json::value_t& object, const char* key ) noexcept {
			const double value = json::number( object, key );
			return std::isfinite( value ) ? static_cast< float >( value ) : 0.0f;
		}
	}

	bool route_holds( const snap_route_t& route, const settings::here_t& here, const std::string& category ) noexcept {
		if( !settings::place_holds( route.m_places, here ) )
			return false;

		return route.m_category.empty( ) || ( category == route.m_category ) != route.m_not_category;
	}

	// -- routes as JSON --

	namespace {
		std::string step_text( const snap_step_t& step ) {
			return "{ \"kind\": " + json::quoted( kind_words[ static_cast< std::size_t >( step.m_kind ) ] ) +
			       ", \"lock\": " + json::quoted( lock_words[ static_cast< std::size_t >( step.m_lock ) ] ) +
			       ", \"from_pitch\": " + number_text( step.m_from_pitch ) +
			       ", \"from_yaw\": " + number_text( step.m_from_yaw ) +
			       ", \"to_pitch\": " + number_text( step.m_to_pitch ) +
			       ", \"to_yaw\": " + number_text( step.m_to_yaw ) + ", \"turn\": " + number_text( step.m_turn ) +
			       ", \"hint\": " + json::quoted( step.m_hint ) + " }";
		}

		std::string route_text( const snap_route_t& route ) {
			// its name and where it is for.
			std::string out = "{ \"name\": " + json::quoted( route.m_name ) +
			                  ", \"only_in\": " + json::quoted( settings::condition_words( route.m_places.m_where ) ) +
			                  ", \"maps\": [";

			for( std::size_t index = 0; index < route.m_places.m_maps.size( ); ++index )
				out += ( index ? ", " : "" ) + json::quoted( route.m_places.m_maps[ index ] );

			// which choice it is, and how it starts.
			out += "], \"category\": " + json::quoted( route.m_category ) +
			       ", \"not_category\": " + ( route.m_not_category ? "true" : "false" ) +
			       ", \"choice\": " + json::quoted( route.m_choice ) +
			       ", \"variant\": " + json::quoted( route.m_variant ) +
			       ", \"intro\": " + json::quoted( route.m_intro ) +
			       ", \"auto_arm\": " + ( route.m_auto_arm ? "true" : "false" ) + ", \"steps\": [";

			for( std::size_t index = 0; index < route.m_steps.size( ); ++index )
				out += ( index ? ", " : "" ) + step_text( route.m_steps[ index ] );

			return out + "] }";
		}

		// one route per line, each after indent; the closing bracket sits two spaces further left.
		std::string route_lines( const std::vector< snap_route_t >& routes, const char* indent ) {
			if( routes.empty( ) )
				return "[]";

			std::string out = "[";

			for( std::size_t index = 0; index < routes.size( ); ++index )
				out += std::string{ index ? ",\n" : "\n" } + indent + route_text( routes[ index ] );

			return out + "\n" + std::string( indent, std::strlen( indent ) - 2 ) + "]";
		}

		// the items of an object's list; none when it has no such list.
		const std::vector< json::value_t >& list_items( const json::value_t& object, const char* key ) {
			static const std::vector< json::value_t > none;
			const json::value_t*                      list = json::member( object, key );

			return list && list->m_type == json::type_t::array ? list->m_items : none;
		}

		bool parse_step( const json::value_t& item, snap_step_t& step ) {
			if( !parse_kind( json::text( item, "kind" ), json::text( item, "lock" ), step ) )
				return false;

			step.m_from_pitch = finite_number( item, "from_pitch" );
			step.m_from_yaw   = finite_number( item, "from_yaw" );
			step.m_to_pitch   = finite_number( item, "to_pitch" );
			step.m_to_yaw     = finite_number( item, "to_yaw" );
			step.m_turn       = finite_number( item, "turn" );
			step.m_hint       = json::text( item, "hint" );

			// before the mini kind, a full step with "mini" set was a minisnap.
			if( step.m_kind == snap_kind_t::snap && finite_number( item, "mini" ) > 0.0f )
				step.m_kind = snap_kind_t::mini;

			return true;
		}

		// the routes in a list. whole: none of them, and none of their snaps, had to be left out.
		std::vector< snap_route_t > parse_route_items( const json::value_t& root, bool& whole ) {
			std::vector< snap_route_t > routes;
			whole = true;

			for( const json::value_t& item : root.m_items ) {
				if( routes.size( ) >= max_player_routes || item.m_type != json::type_t::object )
					break;

				// its name and where it is for.
				snap_route_t route;
				route.m_name           = json::text( item, "name" );
				route.m_places.m_where = settings::parse_condition( json::text( item, "only_in" ).c_str( ) );

				for( const json::value_t& map : list_items( item, "maps" ) ) {
					if( map.m_type == json::type_t::string && !map.m_text.empty( ) )
						route.m_places.m_maps.push_back( route_map( map.m_text ) );
				}

				route.m_category     = json::text( item, "category" );
				route.m_not_category = json::boolean( item, "not_category" );

				// which choice it is, and how it starts.
				route.m_choice   = json::text( item, "choice" );
				route.m_variant  = json::text( item, "variant" );
				route.m_intro    = json::text( item, "intro" );
				route.m_auto_arm = json::boolean( item, "auto_arm", true );

				// its steps, those that can be read.
				const std::vector< json::value_t >& steps = list_items( item, "steps" );

				for( const json::value_t& each : steps ) {
					snap_step_t step;

					if( route.m_steps.size( ) < max_steps && parse_step( each, step ) )
						route.m_steps.push_back( std::move( step ) );
				}

				whole = whole && route.m_steps.size( ) == steps.size( );

				// a route names a map: one for no map would hold nowhere.
				if( !route.m_name.empty( ) && !route.m_places.m_maps.empty( ) )
					routes.push_back( std::move( route ) );
			}

			whole = whole && routes.size( ) == root.m_items.size( );
			return routes;
		}

		// a map name that is a plain file name.
		bool file_name_safe( const std::string& map ) noexcept {
			if( map.empty( ) || map.size( ) > 128 || map == "." || map == ".." )
				return false;

			return map.find_first_of( "/\\:*?\"<>|" ) == std::string::npos;
		}

		// the file a map's routes are in.
		std::string route_path( const std::string& folder, const std::string& map ) {
			return ( fs::u8path( folder ) / fs::u8path( map + route_extension ) ).u8string( );
		}

		// the map a file is for; empty when it isn't a route file.
		std::string map_of( const fs::path& path ) {
			const std::string name   = path_text( path.filename( ) );
			const std::size_t length = std::strlen( route_extension );

			if( name.size( ) <= length || name.compare( name.size( ) - length, length, route_extension ) != 0 )
				return { };

			return name.substr( 0, name.size( ) - length );
		}
	}

	std::string routes_text( const std::vector< snap_route_t >& routes ) {
		return route_lines( routes, "  " );
	}

	std::vector< snap_route_t > parse_routes( const char* text ) {
		json::value_t root;

		if( !text || !json::parse( text, std::strlen( text ), root ) || root.m_type != json::type_t::array )
			return { };

		bool whole{ };
		return parse_route_items( root, whole );
	}

	std::string route_file_text( const std::vector< snap_route_t >& routes, const std::string& credit ) {
		return "{\n  \"version\": " + std::to_string( file_version ) + ",\n  \"credit\": " + json::quoted( credit ) +
		       ",\n  \"routes\": " + route_lines( routes, "    " ) + "\n}\n";
	}

	namespace {
		// false, with the reason, when the file can't be used.
		bool parse_file( const std::string& text, route_file_t& file, std::string& error ) {
			file.m_routes.clear( );

			// one JSON object.
			json::value_t root;
			std::string   parse_error;

			if( !json::parse( text.data( ), text.size( ), root, &parse_error ) ) {
				error = "not valid JSON (" + parse_error + ")";
				return false;
			}

			if( root.m_type != json::type_t::object ) {
				error = "the file must hold one object";
				return false;
			}

			// a file from a newer client may hold what this one can't keep.
			file.m_version = json::integer( root, "version" );
			if( file.m_version > file_version ) {
				error = "made by a newer client (version " + std::to_string( file.m_version ) + ")";
				return false;
			}

			const json::value_t* items = json::member( root, "routes" );
			if( !items || items->m_type != json::type_t::array ) {
				error = "it has no list of routes";
				return false;
			}

			file.m_routes = parse_route_items( *items, file.m_whole );
			return true;
		}
	}

	bool parse_route_file( const std::string& text, std::vector< snap_route_t >& routes ) {
		route_file_t file;
		std::string  error;
		const bool   parsed = parse_file( text, file, error );
		routes              = std::move( file.m_routes );

		return parsed;
	}

	// -- the files --

	std::string broken_text( const broken_file_t& file ) {
		return file.m_map + route_extension + " can't be read, so it isn't used: " + file.m_reason + ".";
	}

	std::string route_map( const std::string& map ) {
		const std::string file = base_name( map );
		if( file == map )
			return map;

		// a map of the game's has a name of its own.
		const bool chamber = settings::map_label( file ) != file;
		return chamber ? "workshop_" + file : file;
	}

	std::vector< std::string > route_maps( const std::string& folder ) {
		std::vector< std::string > maps;
		std::error_code            error_code;

		for( fs::directory_iterator it{ fs::u8path( folder ), error_code }, end; !error_code && it != end;
		     it.increment( error_code ) ) {
			std::string map = map_of( it->path( ) );
			if( !map.empty( ) )
				maps.push_back( std::move( map ) );
		}

		// sorted, so routes come in the same order on every OS.
		std::sort( maps.begin( ), maps.end( ) );
		return maps;
	}

	own_file_t read_route_file( const std::string& folder, route_file_t& file, std::string& error, bool waits ) {
		if( !file_name_safe( file.m_map ) )
			return own_file_t::missing;

		// is it there, and does it open?
		const std::string path = route_path( folder, file.m_map );
		std::error_code   error_code;
		own_file_t        found = own_file_t::read;

		if( waits ) {
			found = read_own_file( path, file.m_text );
		}
		else if( !read_file( path, file.m_text ) ) {
			const bool there = fs::exists( fs::u8path( path ), error_code ) || error_code;
			found            = there ? own_file_t::locked : own_file_t::missing;
		}

		if( found == own_file_t::locked )
			error = "the file can't be opened";

		if( found != own_file_t::read || !parse_file( file.m_text, file, error ) )
			return found;

		// the routes are for the map the file is named after, also when a player gave it that name.
		for( snap_route_t& route : file.m_routes )
			set_file_map( route, file.m_map );

		return found;
	}

	std::vector< route_file_t > read_route_files( const std::string& folder, bool builtin ) {
		std::vector< route_file_t > files;

		for( const std::string& map : route_maps( folder ) ) {
			route_file_t file;
			std::string  error;
			file.m_map = map;

			if( read_route_file( folder, file, error, false ) != own_file_t::read || !error.empty( ) )
				continue;

			for( snap_route_t& route : file.m_routes )
				route.m_builtin = builtin;

			files.push_back( std::move( file ) );
		}

		return files;
	}

	const std::string& file_map( const snap_route_t& route ) noexcept {
		static const std::string none;
		return route.m_places.m_maps.empty( ) ? none : route.m_places.m_maps.front( );
	}

	void set_file_map( snap_route_t& route, const std::string& map ) {
		std::vector< std::string >& maps = route.m_places.m_maps;

		// it may be there already, further on or in other letters.
		const auto others = std::remove_if( maps.begin( ), maps.end( ), [ & ]( const std::string& each ) {
			return equal_without_case( each, map.c_str( ) );
		} );

		// a route that didn't name it was for another map: the player gave its file this map's name.
		maps.erase( others == maps.end( ) ? maps.begin( ) : others, maps.end( ) );
		maps.insert( maps.begin( ), map );
	}

	bool write_route_file( const std::string& folder, route_file_t& file ) {
		if( !file_name_safe( file.m_map ) )
			return false;

		std::error_code error_code;
		fs::create_directories( fs::u8path( folder ), error_code );

		const std::string text = route_file_text( file.m_routes, { } );
		if( !write_file( route_path( folder, file.m_map ), text ) )
			return false;

		file.m_text = text;
		return true;
	}

	bool remove_route_file( const std::string& folder, const std::string& map ) {
		if( !file_name_safe( map ) )
			return false;

		std::error_code error_code;
		fs::remove( fs::u8path( route_path( folder, map ) ), error_code );

		return !error_code;
	}

	bool write_route_folder( const std::string& folder, const std::vector< snap_route_t >& routes,
	                         const std::string& credit ) {
		std::error_code error_code;
		fs::create_directories( fs::u8path( folder ), error_code );

		std::vector< std::string > maps;
		bool                       all_done = true;

		for( const snap_route_t& route : routes ) {
			// did a route before this one write the map's file?
			const std::string& map = file_map( route );
			if( !file_name_safe( map ) || std::find( maps.begin( ), maps.end( ), map ) != maps.end( ) )
				continue;

			maps.push_back( map );

			// the map's routes, in the order the player keeps them.
			std::vector< snap_route_t > on_map;

			for( const snap_route_t& each : routes ) {
				if( file_map( each ) == map )
					on_map.push_back( each );
			}

			all_done = write_file( route_path( folder, map ), route_file_text( on_map, credit ) ) && all_done;
		}

		// the files of maps with no routes left go.
		for( const std::string& map : route_maps( folder ) ) {
			if( std::find( maps.begin( ), maps.end( ), map ) == maps.end( ) )
				all_done = remove_route_file( folder, map ) && all_done;
		}

		return all_done;
	}

	// -- steps in words --

	snap_step_t recorded_step( float from_pitch, float from_yaw, float to_pitch, float to_yaw ) noexcept {
		snap_step_t step;
		step.m_from_pitch = clamp_pitch( from_pitch );
		step.m_from_yaw   = wrap_yaw( from_yaw );
		step.m_to_pitch   = clamp_pitch( to_pitch );
		step.m_to_yaw     = wrap_yaw( to_yaw );
		step.m_kind       = snap_kind_t::snap;
		step.m_hint       = direction_hint( step );

		return step;
	}

	std::string direction_hint( const snap_step_t& step ) {
		snap_values_t values;

		// these turn as far as the player moves; only the route's hint knows how far.
		if( step.m_kind == snap_kind_t::turn || step.m_kind == snap_kind_t::fixed )
			return "Move the mouse";

		if( !snap_values( step, 1.0f, 1, values ) )
			return "Move the mouse";

		// a mini-snap is aimed by eye, at the player's own speed.
		if( step.m_kind == snap_kind_t::mini )
			return mini_hint( step );

		const std::int32_t right = values.m_counts_x;
		const std::int32_t down  = values.m_counts_y;
		std::string        hint;

		if( down != 0 )
			hint = std::to_string( std::abs( down ) ) + ( down < 0 ? " up" : " down" );

		if( right != 0 )
			hint += ( hint.empty( ) ? "" : " " ) + std::to_string( std::abs( right ) ) +
			        ( right < 0 ? " left" : " right" );

		return hint.empty( ) ? "Hold still" : hint;
	}

	const char* lock_hint( const snap_step_t& step ) noexcept {
		if( step.m_kind == snap_kind_t::turn )
			return "Pitch locked";

		if( !kind_locks( step.m_kind ) || step.m_lock == axis_lock_t::both )
			return "";

		return step.m_lock == axis_lock_t::yaw_only ? "Pitch locked" : "Yaw locked";
	}

	std::string mini_hint( const snap_step_t& step ) {
		return "Mini-snap \xC2\xB7 " + mini_aim( step );
	}

	std::string mini_aim( const snap_step_t& step ) {
		const view_t turn          = step_turn( step );
		const double pitch         = turn.m_pitch;
		const double yaw           = turn.m_yaw;
		const long   pitch_degrees = std::lround( std::fabs( pitch ) );
		const long   yaw_degrees   = std::lround( std::fabs( yaw ) );

		// only an axis that turns half a degree or more is worth naming.
		std::string aim;

		if( pitch_degrees > 0 )
			aim = std::to_string( pitch_degrees ) + "\xC2\xB0" + ( pitch < 0.0 ? " up" : " down" );

		if( yaw_degrees > 0 )
			aim += ( aim.empty( ) ? "" : " " ) + std::to_string( yaw_degrees ) + "\xC2\xB0" +
			       ( yaw < 0.0 ? " right" : " left" );

		return ( aim.empty( ) ? std::string{ "aim by eye" } : "about " + aim ) + " \xC2\xB7 keep moving";
	}

	const char* kind_label( snap_kind_t kind ) noexcept {
		for( const kind_info_t& info : kind_infos ) {
			if( info.m_kind == kind )
				return info.m_label;
		}

		return "Snap";
	}

	bool kind_pickable( snap_kind_t kind ) noexcept {
		for( const kind_info_t& info : kind_infos ) {
			if( info.m_kind == kind )
				return info.m_pickable;
		}

		return false;
	}

	// -- the pick each map keeps, and a route's name --

	std::string pick_key( const snap_route_t& route ) {
		if( !route.m_choice.empty( ) )
			return "srconfigs:" + route.m_choice + "=" + route.m_variant;

		return ( route.m_builtin ? "srconfigs:" : "yours:" ) + route.m_name;
	}

	bool pick_matches( const snap_route_t& route, const std::string& key ) {
		return key.find( ':' ) != std::string::npos && route_choice_id( key ) == route_choice_id( pick_key( route ) );
	}

	std::string route_choice_id( const std::string& key ) {
		const std::size_t at = key.find( ':' );
		return at == std::string::npos ? key : key.substr( at + 1 );
	}

	std::string route_label( const snap_route_t& route ) {
		if( route.m_variant.empty( ) )
			return route.m_name.empty( ) ? "Route" : route.m_name;

		// the first letter in capitals, or all of a short one ("CM").
		std::string       label    = route.m_variant;
		const std::size_t capitals = label.size( ) <= 2 ? label.size( ) : 1;

		for( std::size_t at = 0; at < capitals; ++at ) {
			if( label[ at ] >= 'a' && label[ at ] <= 'z' )
				label[ at ] = static_cast< char >( label[ at ] - 'a' + 'A' );
		}

		return label;
	}

	namespace {
		bool name_used( const std::vector< snap_route_t >& set, const std::string& name ) {
			return std::any_of( set.begin( ), set.end( ),
			                    [ & ]( const snap_route_t& route ) { return route.m_name == name; } );
		}

		// whether two places may hold at once: in no group do they ask for something else. Practice goes with either
		// mode of a chamber.
		bool places_meet( settings::condition_t left, settings::condition_t right ) noexcept {
			namespace only_in = settings::only_in;

			if( ( left | right ) & only_in::practice )
				left &= ~only_in::modes;

			for( const settings::condition_t group : { only_in::players, only_in::colours, only_in::modes } ) {
				const bool both = ( left & group ) && ( right & group );
				if( both && !( left & right & group ) )
					return false;
			}

			return true;
		}

		// the same for their srconfigs categories, of which one holds at a time.
		bool categories_meet( const snap_route_t& left, const snap_route_t& right ) noexcept {
			if( left.m_category.empty( ) || right.m_category.empty( ) )
				return true;

			// both say what it must not be: there are others.
			if( left.m_not_category && right.m_not_category )
				return true;

			const bool same = left.m_category == right.m_category;
			return same == ( left.m_not_category == right.m_not_category );
		}
	}

	std::string free_route_name( const std::vector< snap_route_t >& set ) {
		std::string name = "My route";

		for( std::size_t number = 2; name_used( set, name ); ++number )
			name = "My route " + std::to_string( number );

		return name;
	}

	bool route_name_taken( const std::vector< snap_route_t >& set, std::size_t index, const std::string& name ) {
		if( index >= set.size( ) )
			return false;

		// the name it has already stays, also where an older set has it twice.
		const snap_route_t& renamed = set[ index ];
		if( !renamed.m_choice.empty( ) || renamed.m_name == name )
			return false;

		for( std::size_t other = 0; other < set.size( ); ++other ) {
			const snap_route_t& route = set[ other ];
			if( other == index || route_choice_id( pick_key( route ) ) != name )
				continue;

			if( places_meet( renamed.m_places.m_where, route.m_places.m_where ) && categories_meet( renamed, route ) )
				return true;
		}

		return false;
	}
}
