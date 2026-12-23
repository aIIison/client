#include "routes.h"

#include "files.h"
#include "json.h"
#include "snap_math.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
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

		// a step's kind and lock; version 2's full, pitch_only and yaw_only
		// kinds are a snap with that lock.
		bool parse_kind( const std::string& word, const std::string& lock, snap_step_t& out ) noexcept {
			out.m_lock = axis_lock_t::both;

			for( std::size_t index = 0; index < std::size( lock_words ); ++index ) {
				if( lock == lock_words[ index ] )
					out.m_lock = static_cast< axis_lock_t >( index );
			}

			for( std::size_t index = 0; index < std::size( kind_words ); ++index ) {
				if( word == kind_words[ index ] ) {
					out.m_kind = static_cast< snap_kind_t >( index );
					if( !kind_locks( out.m_kind ) )
						out.m_lock = axis_lock_t::both;

					return true;
				}
			}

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

	namespace {
		std::string route_text( const snap_route_t& route ) {
			std::string out = "{ \"name\": " + json::quoted( route.m_name ) +
			                  ", \"only_in\": " + json::quoted( settings::condition_words( route.m_places.m_where ) ) +
			                  ", \"maps\": [";

			for( std::size_t index = 0; index < route.m_places.m_maps.size( ); ++index )
				out += ( index ? ", " : "" ) + json::quoted( route.m_places.m_maps[ index ] );

			out += "], \"category\": " + json::quoted( route.m_category ) +
			       ", \"not_category\": " + ( route.m_not_category ? "true" : "false" ) +
			       ", \"choice\": " + json::quoted( route.m_choice ) +
			       ", \"variant\": " + json::quoted( route.m_variant ) +
			       ", \"intro\": " + json::quoted( route.m_intro ) +
			       ", \"auto_arm\": " + ( route.m_auto_arm ? "true" : "false" ) + ", \"steps\": [";

			for( std::size_t index = 0; index < route.m_steps.size( ); ++index ) {
				const snap_step_t& step = route.m_steps[ index ];
				out += std::string{ index ? ", " : "" } +
				       "{ \"kind\": " + json::quoted( kind_words[ static_cast< std::size_t >( step.m_kind ) ] ) +
				       ", \"lock\": " + json::quoted( lock_words[ static_cast< std::size_t >( step.m_lock ) ] ) +
				       ", \"from_pitch\": " + number_text( step.m_from_pitch ) +
				       ", \"from_yaw\": " + number_text( step.m_from_yaw ) +
				       ", \"to_pitch\": " + number_text( step.m_to_pitch ) +
				       ", \"to_yaw\": " + number_text( step.m_to_yaw ) + ", \"turn\": " + number_text( step.m_turn ) +
				       ", \"hint\": " + json::quoted( step.m_hint ) + " }";
			}

			return out + "] }";
		}

		// one route per line, each indented by indent.
		std::string route_lines( const std::vector< snap_route_t >& routes, const char* indent ) {
			std::string out = "[";

			for( std::size_t index = 0; index < routes.size( ); ++index )
				out += std::string{ index ? ",\n" : "\n" } + indent + route_text( routes[ index ] );

			return out + ( routes.empty( ) ? "]" : "\n" + std::string( indent, std::strlen( indent ) - 2 ) + "]" );
		}

		std::vector< snap_route_t > parse_route_items( const json::value_t& root, std::size_t most ) {
			std::vector< snap_route_t > routes;

			for( const json::value_t& item : root.m_items ) {
				if( routes.size( ) >= most || item.m_type != json::type_t::object )
					break;

				snap_route_t route;
				route.m_name              = json::text( item, "name" );
				route.m_places.m_where    = settings::parse_condition( json::text( item, "only_in" ).c_str( ) );
				const json::value_t* maps = json::member( item, "maps" );

				for( std::size_t index = 0;
				     maps && maps->m_type == json::type_t::array && index < maps->m_items.size( ); ++index ) {
					if( maps->m_items[ index ].m_type == json::type_t::string &&
					    !maps->m_items[ index ].m_text.empty( ) )
						route.m_places.m_maps.push_back( maps->m_items[ index ].m_text );
				}

				route.m_category     = json::text( item, "category" );
				route.m_not_category = json::boolean( item, "not_category" );
				route.m_choice       = json::text( item, "choice" );
				route.m_variant      = json::text( item, "variant" );
				route.m_intro        = json::text( item, "intro" );
				route.m_auto_arm     = json::boolean( item, "auto_arm", true );

				const json::value_t* steps = json::member( item, "steps" );
				for( std::size_t index = 0; steps && steps->m_type == json::type_t::array &&
				                            index < steps->m_items.size( ) && route.m_steps.size( ) < max_steps;
				     ++index ) {
					const json::value_t& each = steps->m_items[ index ];
					snap_step_t          step;

					if( !parse_kind( json::text( each, "kind" ), json::text( each, "lock" ), step ) )
						continue;

					step.m_from_pitch = finite_number( each, "from_pitch" );
					step.m_from_yaw   = finite_number( each, "from_yaw" );
					step.m_to_pitch   = finite_number( each, "to_pitch" );
					step.m_to_yaw     = finite_number( each, "to_yaw" );

					// before the mini kind, a full step with "mini" set was a minisnap.
					if( step.m_kind == snap_kind_t::snap && finite_number( each, "mini" ) > 0.0f )
						step.m_kind = snap_kind_t::mini;

					step.m_turn = finite_number( each, "turn" );
					step.m_hint = json::text( each, "hint" );
					route.m_steps.push_back( std::move( step ) );
				}

				// a route names a map: one for no map would hold nowhere.
				if( !route.m_name.empty( ) && !route.m_places.m_maps.empty( ) )
					routes.push_back( std::move( route ) );
			}

			return routes;
		}

		// a map name that is a plain file name.
		bool file_name_safe( const std::string& map ) noexcept {
			return !map.empty( ) && map.size( ) <= 128 && map.find_first_of( "/\\:*?\"<>|" ) == std::string::npos &&
			       map != "." && map != "..";
		}

		std::string map_of( const fs::path& path ) {
			const std::string name   = path.filename( ).u8string( );
			const std::size_t length = std::strlen( route_extension );

			return name.size( ) > length && name.compare( name.size( ) - length, length, route_extension ) == 0
			           ? name.substr( 0, name.size( ) - length )
			           : std::string{ };
		}

		std::vector< fs::path > route_files( const fs::path& folder ) {
			std::vector< fs::path > files;
			std::error_code         error_code;

			for( fs::directory_iterator it{ folder, error_code }, end; !error_code && it != end;
			     it.increment( error_code ) ) {
				if( !map_of( it->path( ) ).empty( ) )
					files.push_back( it->path( ) );
			}

			// sorted, so routes come in the same order on every OS.
			std::sort( files.begin( ), files.end( ) );
			return files;
		}
	}

	std::string routes_text( const std::vector< snap_route_t >& routes ) {
		return route_lines( routes, "  " );
	}

	std::vector< snap_route_t > parse_routes( const char* text ) {
		json::value_t root;

		if( !text || !json::parse( text, std::strlen( text ), root ) || root.m_type != json::type_t::array )
			return { };

		return parse_route_items( root, max_player_routes );
	}

	std::string route_file_text( const std::vector< snap_route_t >& routes, const std::string& credit ) {
		return "{\n  \"version\": " + std::to_string( file_version ) + ",\n  \"credit\": " + json::quoted( credit ) +
		       ",\n  \"routes\": " + route_lines( routes, "    " ) + "\n}\n";
	}

	namespace {
		bool parse_file( const std::string& text, std::vector< snap_route_t >& routes, std::int64_t& version ) {
			routes.clear( );
			json::value_t root;

			if( !json::parse( text.data( ), text.size( ), root ) || root.m_type != json::type_t::object )
				return false;

			version = json::integer( root, "version" );
			if( version > file_version )
				return false;

			const json::value_t* items = json::member( root, "routes" );
			if( items && items->m_type == json::type_t::array )
				routes = parse_route_items( *items, max_player_routes );

			return true;
		}
	}

	bool parse_route_file( const std::string& text, std::vector< snap_route_t >& routes ) {
		std::int64_t version{ };
		return parse_file( text, routes, version );
	}

	std::vector< route_file_t > read_route_files( const std::string& folder, bool builtin ) {
		std::vector< route_file_t > files;

		for( const fs::path& path : route_files( fs::u8path( folder ) ) ) {
			std::string  text;
			route_file_t file;
			file.m_map = map_of( path );

			if( !read_file( path.u8string( ), text ) || !parse_file( text, file.m_routes, file.m_version ) )
				continue;

			for( snap_route_t& route : file.m_routes )
				route.m_builtin = builtin;

			files.push_back( std::move( file ) );
		}

		return files;
	}

	std::vector< snap_route_t > read_route_folder( const std::string& folder, bool builtin ) {
		std::vector< snap_route_t > routes;

		for( route_file_t& file : read_route_files( folder, builtin ) ) {
			for( snap_route_t& route : file.m_routes )
				routes.push_back( std::move( route ) );
		}

		return routes;
	}

	const std::string& file_map( const snap_route_t& route ) noexcept {
		static const std::string none;
		return route.m_places.m_maps.empty( ) ? none : route.m_places.m_maps.front( );
	}

	bool write_route_file( const std::string& folder, const std::string& map,
	                       const std::vector< snap_route_t >& routes ) {
		if( !file_name_safe( map ) )
			return false;

		std::error_code error_code;
		fs::create_directories( fs::u8path( folder ), error_code );

		return write_file( ( fs::u8path( folder ) / fs::u8path( map + route_extension ) ).u8string( ),
		                   route_file_text( routes, { } ) );
	}

	bool remove_route_file( const std::string& folder, const std::string& map ) {
		if( !file_name_safe( map ) )
			return false;

		std::error_code error_code;
		fs::remove( fs::u8path( folder ) / fs::u8path( map + route_extension ), error_code );

		return !error_code;
	}

	bool write_route_folder( const std::string& folder, const std::vector< snap_route_t >& routes,
	                         const std::string& credit ) {
		const fs::path  root = fs::u8path( folder );
		std::error_code error_code;
		fs::create_directories( root, error_code );

		// each map's routes, in the order the player keeps them.
		std::vector< std::string > maps;
		bool                       ok = true;

		for( const snap_route_t& route : routes ) {
			const std::string& map = route.m_places.m_maps.empty( ) ? std::string{ } : route.m_places.m_maps.front( );
			if( !file_name_safe( map ) || std::find( maps.begin( ), maps.end( ), map ) != maps.end( ) )
				continue;

			maps.push_back( map );

			std::vector< snap_route_t > on_map;

			for( const snap_route_t& each : routes ) {
				if( !each.m_places.m_maps.empty( ) && each.m_places.m_maps.front( ) == map )
					on_map.push_back( each );
			}

			ok = write_file( ( root / fs::u8path( map + route_extension ) ).u8string( ),
			                 route_file_text( on_map, credit ) ) &&
			     ok;
		}

		for( const fs::path& path : route_files( root ) ) {
			if( std::find( maps.begin( ), maps.end( ), map_of( path ) ) == maps.end( ) )
				ok = fs::remove( path, error_code ) && ok;
		}

		return ok;
	}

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

		if( step.m_kind == snap_kind_t::turn || step.m_kind == snap_kind_t::fixed ||
		    !snap_values( step, 1.0f, 1, values ) )
			return "Move the mouse";

		// a mini-snap is aimed by eye, at the player's own speed.
		if( step.m_kind == snap_kind_t::mini )
			return mini_hint( step );

		std::string hint;

		if( values.m_counts_y != 0 )
			hint = std::to_string( values.m_counts_y < 0 ? -values.m_counts_y : values.m_counts_y ) +
			       ( values.m_counts_y < 0 ? " up" : " down" );

		if( values.m_counts_x != 0 )
			hint += ( hint.empty( ) ? "" : " " ) +
			        std::to_string( values.m_counts_x < 0 ? -values.m_counts_x : values.m_counts_x ) +
			        ( values.m_counts_x < 0 ? " left" : " right" );

		return hint.empty( ) ? "Hold still" : hint;
	}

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

	std::string picks_set( const std::string& text, const std::string& map, const std::string& key ) {
		std::string result;
		std::size_t at = 0;
		while( at < text.size( ) ) {
			std::size_t end = text.find( '\n', at );
			if( end == std::string::npos )
				end = text.size( );

			const std::string line = text.substr( at, end - at );
			if( !line.empty( ) && line.compare( 0, map.size( ) + 1, map + " " ) != 0 )
				result += line + "\n";

			at = end + 1;
		}

		if( !map.empty( ) && !key.empty( ) )
			result += map + " " + key + "\n";

		return result;
	}

	std::string picks_get( const std::string& text, const std::string& map ) {
		std::size_t at = 0;
		while( !map.empty( ) && at < text.size( ) ) {
			std::size_t end = text.find( '\n', at );
			if( end == std::string::npos )
				end = text.size( );

			if( text.compare( at, map.size( ) + 1, map + " " ) == 0 )
				return text.substr( at + map.size( ) + 1, end - at - map.size( ) - 1 );

			at = end + 1;
		}

		return { };
	}

	std::string used_pick( const std::vector< snap_route_t >& routes, const std::string& pick ) {
		if( routes.empty( ) )
			return { };

		const bool held = !pick.empty( ) &&
		                  std::any_of( routes.begin( ), routes.end( ),
		                               [ & ]( const snap_route_t& route ) { return pick_matches( route, pick ); } );

		return held ? pick : pick_key( routes.front( ) );
	}

	std::string route_label( const snap_route_t& route ) {
		if( route.m_variant.empty( ) )
			return route.m_name.empty( ) ? "Route" : route.m_name;

		std::string label = route.m_variant;
		for( std::size_t at = 0; at < label.size( ); ++at ) {
			if( ( at == 0 || label.size( ) <= 2 ) && label[ at ] >= 'a' && label[ at ] <= 'z' )
				label[ at ] = static_cast< char >( label[ at ] - 'a' + 'A' );
		}

		return label;
	}

	const char* lock_hint( const snap_step_t& step ) noexcept {
		if( step.m_kind == snap_kind_t::turn || ( kind_locks( step.m_kind ) && step.m_lock == axis_lock_t::yaw_only ) )
			return "Pitch locked";

		return kind_locks( step.m_kind ) && step.m_lock == axis_lock_t::pitch_only ? "Yaw locked" : "";
	}

	std::string mini_hint( const snap_step_t& step ) {
		return "Mini-snap \xC2\xB7 " + mini_aim( step );
	}

	std::string mini_aim( const snap_step_t& step ) {
		const view_t turn  = step_turn( step );
		const double pitch = turn.m_pitch;
		const double yaw   = turn.m_yaw;
		std::string  aim;

		if( std::lround( std::fabs( pitch ) ) > 0 )
			aim = std::to_string( std::lround( std::fabs( pitch ) ) ) + "\xC2\xB0" + ( pitch < 0.0 ? " up" : " down" );

		if( std::lround( std::fabs( yaw ) ) > 0 )
			aim += ( aim.empty( ) ? "" : " " ) + std::to_string( std::lround( std::fabs( yaw ) ) ) + "\xC2\xB0" +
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
}
