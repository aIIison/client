#include "srconfigs_routes.h"

#include "cfg_text.h"
#include "import/sar_condition.h"
#include "snap_math.h"
#include "text.h"

#include <cmath>
#include <cstdlib>
#include <map>
#include <utility>

namespace p2sr::viewsnaps {
	namespace {
		bool number( const std::string& word, float& out ) {
			char* end{ };
			out = std::strtof( word.c_str( ), &end );

			return !word.empty( ) && *end == '\0' && std::isfinite( out );
		}

		std::string joined( const std::vector< std::string >& words, std::size_t first ) {
			std::string out;

			for( std::size_t at = first; at < words.size( ); ++at )
				out += ( out.empty( ) ? "" : " " ) + words[ at ];

			return out;
		}

		// the sections' titles: a comment line after a blank one ("// Crazy
		// Box"), by the line it is on (from 1).
		std::vector< std::pair< std::size_t, std::string > > section_titles( const std::string& text ) {
			std::vector< std::pair< std::size_t, std::string > > titles;
			bool                                                 blank = true;
			std::size_t                                          line  = 0;

			for( std::size_t start = 0; start <= text.size( ); ) {
				std::size_t end = text.find( '\n', start );
				if( end == std::string::npos )
					end = text.size( );

				++line;

				std::string current = text.substr( start, end - start );
				while( !current.empty( ) &&
				       ( current.back( ) == '\r' || current.back( ) == ' ' || current.back( ) == '\t' ) )
					current.pop_back( );

				const std::size_t first = current.find_first_not_of( " \t" );
				if( first != std::string::npos && current.compare( first, 2, "//" ) == 0 && blank ) {
					const std::size_t title = current.find_first_not_of( " /", first );
					if( title != std::string::npos )
						titles.emplace_back( line, current.substr( title ) );
				}

				blank = first == std::string::npos;
				start = end + 1;
			}

			return titles;
		}

		// a step's body: its viewsnap, sens_horiz_only_snap or set_sens and
		// the hint __viewsnap_setnext shows. false for one with none of them.
		bool read_step( const std::string& body, snap_step_t& step ) {
			bool found = false;

			for( const cfg_command_t& command : split_cfg( body ) ) {
				const std::vector< std::string >& words = command.m_words;
				const std::string                 word  = lowercase( words[ 0 ] );
				if( word == "viewsnap" && words.size( ) >= 5 ) {
					step.m_kind = snap_kind_t::snap;

					if( !number( words[ 1 ], step.m_from_pitch ) || !number( words[ 2 ], step.m_from_yaw ) ||
					    !number( words[ 3 ], step.m_to_pitch ) || !number( words[ 4 ], step.m_to_yaw ) )
						return false;

					// viewsnap ... [minisnap=0] [minisnap_size=2]: a mini-snap, its
					// size the most pitch a count turns.
					float mini{ };
					if( words.size( ) >= 6 && number( words[ 5 ], mini ) && mini == 1.0f )
						step.m_kind = snap_kind_t::mini;

					if( step.m_kind == snap_kind_t::mini && words.size( ) >= 7 &&
					    ( !number( words[ 6 ], step.m_turn ) || step.m_turn <= 0.0f ) )
						return false;

					// an axis the snap doesn't turn is locked, as srconfigs holds it
					// (sensitivity 0, which the game makes 0.0001, or m_yaw 0). Its
					// mini-snap with no pitch turn leaves pitch free (it takes the
					// counts from the yaw), so only yaw is ever locked there.
					const bool same_pitch = clamp_pitch( step.m_from_pitch ) == clamp_pitch( step.m_to_pitch );
					const bool same_yaw   = yaw_change( step.m_from_yaw, step.m_to_yaw ) == 0.0;
					const bool mini_step  = step.m_kind == snap_kind_t::mini;
					step.m_lock           = same_pitch && !same_yaw && !mini_step ? axis_lock_t::yaw_only
					                        : same_yaw && !same_pitch             ? axis_lock_t::pitch_only
					                                                              : axis_lock_t::both;
					found                 = true;
				}
				else if( word == "sens_horiz_only_snap" || word == "sens_horiz_only" ) {
					// sens_horiz_only_snap [degrees=2]; sens_horiz_only turns as the player's own sensitivity.
					step.m_kind = snap_kind_t::turn;
					step.m_turn = word == "sens_horiz_only" ? 0.0f : 2.0f;
					if( words.size( ) >= 2 && ( !number( words[ 1 ], step.m_turn ) || step.m_turn <= 0.0f ) )
						return false;

					found = true;
				}
				else if( word == "set_sens" && words.size( ) >= 3 ) {
					// set_sens <sensitivity> <m_yaw> [divider]: the divider is the
					// Settings rows', as for every snap.
					float divider{ };
					step.m_kind = snap_kind_t::fixed;

					if( !number( words[ 1 ], step.m_to_pitch ) || !number( words[ 2 ], step.m_to_yaw ) ||
					    step.m_to_pitch < 0.0f || step.m_to_yaw < 0.0f )
						return false;

					if( words.size( ) >= 4 && ( !number( words[ 3 ], divider ) || divider < 1.0f || divider > 1e9f ) )
						return false;

					found = true;
				}
				else if( word == "sar_expand" && words.size( ) >= 4 && equal_without_case( words[ 1 ], "set_sens" ) ) {
					// sar_expand set_sens 0.0001 <m_yaw> $$__tmp, the divider worked
					// out from the player's sensitivity: sens_horiz_only_snap by hand.
					float sensitivity{ };
					float yaw{ };
					if( !number( words[ 2 ], sensitivity ) || !number( words[ 3 ], yaw ) ||
					    sensitivity != held_sensitivity || yaw <= 0.0f )
						return false;

					step.m_kind = snap_kind_t::turn;
					step.m_turn = sensitivity * yaw;
					found       = true;
				}
				else if( word == "__viewsnap_setnext" && words.size( ) >= 4 ) {
					step.m_hint = joined( words, 3 );
				}
			}

			return found;
		}

		// a cond's text: the map and place, or the choice svar it tests.
		bool read_condition( const std::string& text, snap_route_t& route ) {
			sar_import::condition_node_t node;

			if( !sar_import::parse_condition( text, node ) )
				return false;

			if( node.m_kind == sar_import::condition_node_t::kind_t::test && node.m_name.size( ) > 1 &&
			    node.m_name[ 0 ] == '?' ) {
				route.m_choice  = node.m_name.substr( 1 );
				route.m_variant = node.m_value;

				return true;
			}

			const std::map< std::string, std::string > none;
			sar_import::condition_world_t              world;
			sar_import::scope_t                        scope;
			world.m_svars = &none;
			world.m_cvars = &none;

			if( !sar_import::condition_scope( node, world, scope ) )
				return false;

			for( std::string& map : scope.m_maps )
				route.m_places.m_maps.push_back( std::move( map ) );

			route.m_places.m_where |= scope.m_where;

			return true;
		}

		bool same_place( const snap_route_t& left, const snap_route_t& right ) {
			return left.m_places.m_where == right.m_places.m_where && left.m_places.m_maps == right.m_places.m_maps &&
			       left.m_category == right.m_category && left.m_not_category == right.m_not_category &&
			       left.m_choice == right.m_choice && left.m_variant == right.m_variant;
		}
	}

	std::vector< snap_route_t > parse_srconfigs_routes( const std::string& text ) {
		using namespace settings::only_in;
		const auto                  titles = section_titles( text );
		std::vector< snap_route_t > routes;

		for( const cfg_command_t& command : split_cfg( text ) ) {
			const std::vector< std::string >& words = command.m_words;
			if( words.size( ) < 2 || !equal_without_case( words[ 0 ], "sar_on_load" ) )
				continue;

			// where: cond, cm_only, non_cm_only, cat_only and non_cat_only before the command.
			snap_route_t route;
			std::size_t  at = 1;
			bool         ok = true;
			while( ok && at < words.size( ) ) {
				const std::string word = lowercase( words[ at ] );
				if( word == "cond" && at + 1 < words.size( ) ) {
					ok = read_condition( words[ at + 1 ], route );
					at += 2;
				}
				else if( word == "cm_only" || word == "non_cm_only" ) {
					route.m_places.m_where |= word == "cm_only" ? challenge_mode : fullgame;
					++at;
				}
				else if( ( word == "cat_only" || word == "non_cat_only" ) && at + 1 < words.size( ) ) {
					settings::condition_t where{ };
					route.m_category = lowercase( words[ at + 1 ] );

					route.m_not_category = word == "non_cat_only";
					if( !route.m_not_category && sar_import::category_where( route.m_category, where ) )
						route.m_places.m_where |= where;

					at += 2;
				}
				else {
					break;
				}
			}

			if( !ok || route.m_places.m_maps.empty( ) || at >= words.size( ) )
				continue;

			// what: a step (sar_function __viewsnap_<n>), or the load's own
			// commands: no auto-arm and a toast to show instead.
			snap_step_t   step;
			unsigned long index = 0;
			bool          manual{ };
			std::string   intro;

			if( equal_without_case( words[ at ], "sar_function" ) ) {
				const std::string name = lowercase( at + 1 < words.size( ) ? words[ at + 1 ] : std::string{ } );
				if( !starts_with( name, "__viewsnap_" ) || at + 2 >= words.size( ) )
					continue;

				char* end{ };
				index = std::strtoul( name.c_str( ) + 11, &end, 10 );
				if( *end != '\0' || index == 0 || index > 64 || !read_step( cfg_body( words, at + 2 ), step ) )
					continue;
			}
			else {
				for( const cfg_command_t& inner : split_cfg( cfg_body( words, at ) ) ) {
					const std::vector< std::string >& line = inner.m_words;
					if( line.size( ) >= 3 && equal_without_case( line[ 0 ], "svar_set" ) &&
					    equal_without_case( line[ 1 ], "__viewsnap_on_load" ) && line[ 2 ] == "0" )
						manual = true;
					else if( line.size( ) >= 2 && equal_without_case( line[ 0 ], "__viewsnap_toast" ) )
						intro = joined( line, 1 );
				}

				if( !manual && intro.empty( ) )
					continue;
			}

			snap_route_t* into{ };

			for( snap_route_t& existing : routes ) {
				if( same_place( existing, route ) )
					into = &existing;
			}

			if( !into ) {
				for( const auto& [ line, title ] : titles ) {
					if( line <= command.m_line )
						route.m_name = title;
				}

				route.m_builtin = true;
				routes.push_back( std::move( route ) );
				into = &routes.back( );
			}

			if( index ) {
				if( into->m_steps.size( ) < index )
					into->m_steps.resize( index );

				into->m_steps[ index - 1 ] = std::move( step );
			}
			else {
				into->m_auto_arm = into->m_auto_arm && !manual;

				if( !intro.empty( ) )
					into->m_intro = std::move( intro );
			}
		}

		// a load line for a place with no steps is no route.
		std::vector< snap_route_t > out;

		for( snap_route_t& route : routes ) {
			if( !route.m_steps.empty( ) )
				out.push_back( std::move( route ) );
		}

		return out;
	}

	std::string srconfigs_credit( const std::string& commit ) {
		return "Converted from srconfigs' viewsnap.cfg (https://github.com/p2sr/srconfigs, commit " +
		       commit.substr( 0, 7 ) +
		       ") by tools/viewsnaps_import. srconfigs is released under the Unlicense; thanks to its authors and the "
		       "runners who found these snaps.";
	}
}
