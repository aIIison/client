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

				// the line, without the space around it.
				std::string current = text.substr( start, end - start );
				current.erase( current.find_last_not_of( "\r \t" ) + 1 );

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

		// the title of the section a line is in; empty above the first.
		std::string title_above( const std::vector< std::pair< std::size_t, std::string > >& titles, std::size_t line ) {
			std::string above;

			for( const auto& [ title_line, title ] : titles ) {
				if( title_line <= line )
					above = title;
			}

			return above;
		}

		// viewsnap <from pitch> <from yaw> <to pitch> <to yaw> [minisnap=0] [minisnap_size=2].
		bool read_snap( const std::vector< std::string >& words, snap_step_t& step ) {
			step.m_kind = snap_kind_t::snap;

			const bool from = number( words[ 1 ], step.m_from_pitch ) && number( words[ 2 ], step.m_from_yaw );
			if( !from || !number( words[ 3 ], step.m_to_pitch ) || !number( words[ 4 ], step.m_to_yaw ) )
				return false;

			// is it a mini-snap? its size is the most pitch a count turns.
			float      mini{ };
			const bool is_mini = words.size( ) >= 6 && number( words[ 5 ], mini ) && mini == 1.0f;
			if( is_mini ) {
				step.m_kind = snap_kind_t::mini;

				const bool sized = words.size( ) >= 7;
				if( sized && ( !number( words[ 6 ], step.m_turn ) || step.m_turn <= 0.0f ) )
					return false;
			}

			// an axis the snap doesn't turn is locked, as srconfigs holds it. a mini-snap that doesn't
			// turn pitch leaves it free (it takes the counts from the yaw), so only yaw is locked there.
			const bool same_pitch = clamp_pitch( step.m_from_pitch ) == clamp_pitch( step.m_to_pitch );
			const bool same_yaw   = yaw_change( step.m_from_yaw, step.m_to_yaw ) == 0.0;

			step.m_lock = axis_lock_t::both;

			if( same_pitch && !same_yaw && !is_mini )
				step.m_lock = axis_lock_t::yaw_only;
			else if( same_yaw && !same_pitch )
				step.m_lock = axis_lock_t::pitch_only;

			return true;
		}

		// sens_horiz_only_snap [degrees=2]; sens_horiz_only turns as the player's own sensitivity.
		bool read_turn( const std::vector< std::string >& words, bool own_speed, snap_step_t& step ) {
			step.m_kind = snap_kind_t::turn;
			step.m_turn = own_speed ? 0.0f : 2.0f;

			return words.size( ) < 2 || ( number( words[ 1 ], step.m_turn ) && step.m_turn > 0.0f );
		}

		// set_sens <sensitivity> <m_yaw> [divider]. The divider only has to make sense: every snap uses
		// the Settings rows'.
		bool read_set_sens( const std::vector< std::string >& words, snap_step_t& step ) {
			step.m_kind = snap_kind_t::fixed;

			if( !number( words[ 1 ], step.m_to_pitch ) || !number( words[ 2 ], step.m_to_yaw ) )
				return false;

			if( step.m_to_pitch < 0.0f || step.m_to_yaw < 0.0f )
				return false;

			if( words.size( ) < 4 )
				return true;

			float divider{ };
			return number( words[ 3 ], divider ) && divider >= 1.0f && divider <= 1e9f;
		}

		// sar_expand set_sens 0.0001 <m_yaw> $$__tmp, the divider worked out from the player's
		// sensitivity: sens_horiz_only_snap by hand.
		bool read_expanded( const std::vector< std::string >& words, snap_step_t& step ) {
			float sensitivity{ };
			float yaw{ };
			if( !number( words[ 2 ], sensitivity ) || !number( words[ 3 ], yaw ) )
				return false;

			if( sensitivity != held_sensitivity || yaw <= 0.0f )
				return false;

			step.m_kind = snap_kind_t::turn;
			step.m_turn = sensitivity * yaw;

			return true;
		}

		// a step's body: what it sets, and the hint __viewsnap_setnext shows. false when it sets nothing
		// or a value can't be read.
		bool read_step( const std::string& body, snap_step_t& step ) {
			bool found = false;

			for( const cfg_command_t& command : split_cfg( body ) ) {
				const std::vector< std::string >& words = command.m_words;
				const std::string                 word  = lowercase( words[ 0 ] );
				bool                              readable{ };

				if( word == "viewsnap" && words.size( ) >= 5 )
					readable = read_snap( words, step );
				else if( word == "sens_horiz_only_snap" || word == "sens_horiz_only" )
					readable = read_turn( words, word == "sens_horiz_only", step );
				else if( word == "set_sens" && words.size( ) >= 3 )
					readable = read_set_sens( words, step );
				else if( word == "sar_expand" && words.size( ) >= 4 && equal_without_case( words[ 1 ], "set_sens" ) )
					readable = read_expanded( words, step );
				else {
					if( word == "__viewsnap_setnext" && words.size( ) >= 4 )
						step.m_hint = joined( words, 3 );

					continue;
				}

				if( !readable )
					return false;

				found = true;
			}

			return found;
		}

		// a cond's text: the map and place, or the choice svar it tests.
		bool read_condition( const std::string& text, snap_route_t& route ) {
			sar_import::condition_node_t node;

			if( !sar_import::parse_condition( text, node ) )
				return false;

			// one test of an svar (?viewsnap_crazy_box=easy) names the route's choice and variant.
			const bool one_test = node.m_kind == sar_import::condition_node_t::kind_t::test;
			if( one_test && node.m_name.size( ) > 1 && node.m_name[ 0 ] == '?' ) {
				route.m_choice  = node.m_name.substr( 1 );
				route.m_variant = node.m_value;

				return true;
			}

			// anything else has to come down to a map and place, whatever the svars and cvars are.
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
			const bool same_maps = left.m_places.m_where == right.m_places.m_where &&
			                       left.m_places.m_maps == right.m_places.m_maps;
			const bool same_category = left.m_category == right.m_category &&
			                           left.m_not_category == right.m_not_category;
			const bool same_choice = left.m_choice == right.m_choice && left.m_variant == right.m_variant;

			return same_maps && same_category && same_choice;
		}

		// where a sar_on_load line is for: cond, cm_only, non_cm_only, cat_only and non_cat_only before
		// its command, which at then points to. false for a cond we can't read, or no map.
		bool read_place( const std::vector< std::string >& words, std::size_t& at, snap_route_t& route ) {
			using namespace settings::only_in;

			while( at < words.size( ) ) {
				const std::string word  = lowercase( words[ at ] );
				const bool        value = at + 1 < words.size( );

				if( word == "cond" && value ) {
					if( !read_condition( words[ at + 1 ], route ) )
						return false;

					at += 2;
				}
				else if( word == "cm_only" || word == "non_cm_only" ) {
					route.m_places.m_where |= word == "cm_only" ? challenge_mode : fullgame;
					++at;
				}
				else if( ( word == "cat_only" || word == "non_cat_only" ) && value ) {
					route.m_category     = lowercase( words[ at + 1 ] );
					route.m_not_category = word == "non_cat_only";

					// a category that is also a place (sp_cm) holds there only.
					settings::condition_t where{ };
					if( !route.m_not_category && sar_import::category_where( route.m_category, where ) )
						route.m_places.m_where |= where;

					at += 2;
				}
				else
					break;
			}

			return !route.m_places.m_maps.empty( ) && at < words.size( );
		}

		// what a sar_on_load line gives its route: a step, or how the load starts.
		struct load_line_t {
			std::size_t m_index{ };  // the step's number, from 1; 0 for a line without one
			snap_step_t m_step;
			bool        m_manual{ };  // the load doesn't arm the first step
			std::string m_intro;      // the toast it shows instead
		};

		// sar_function __viewsnap_<n>: a step.
		bool read_step_line( const std::vector< std::string >& words, std::size_t at, load_line_t& line ) {
			constexpr const char prefix[]{ "__viewsnap_" };

			const std::string name = lowercase( at + 1 < words.size( ) ? words[ at + 1 ] : std::string{ } );
			if( !starts_with( name, prefix ) || at + 2 >= words.size( ) )
				return false;

			// which step is it?
			char*               end{ };
			const unsigned long index = std::strtoul( name.c_str( ) + sizeof( prefix ) - 1, &end, 10 );
			if( *end != '\0' || index == 0 || index > 64 )
				return false;

			line.m_index = index;
			return read_step( cfg_body( words, at + 2 ), line.m_step );
		}

		// the load's own commands: no auto-arm, and a toast to show instead.
		bool read_start_line( const std::vector< std::string >& words, std::size_t at, load_line_t& line ) {
			for( const cfg_command_t& command : split_cfg( cfg_body( words, at ) ) ) {
				const std::vector< std::string >& inner = command.m_words;

				const bool on_load = inner.size( ) >= 3 && equal_without_case( inner[ 0 ], "svar_set" ) &&
				                     equal_without_case( inner[ 1 ], "__viewsnap_on_load" );

				if( on_load && inner[ 2 ] == "0" )
					line.m_manual = true;
				else if( inner.size( ) >= 2 && equal_without_case( inner[ 0 ], "__viewsnap_toast" ) )
					line.m_intro = joined( inner, 1 );
			}

			return line.m_manual || !line.m_intro.empty( );
		}

		void add_line( load_line_t line, snap_route_t& route ) {
			if( line.m_index ) {
				if( route.m_steps.size( ) < line.m_index )
					route.m_steps.resize( line.m_index );

				route.m_steps[ line.m_index - 1 ] = std::move( line.m_step );
				return;
			}

			route.m_auto_arm = route.m_auto_arm && !line.m_manual;

			if( !line.m_intro.empty( ) )
				route.m_intro = std::move( line.m_intro );
		}
	}

	std::vector< snap_route_t > parse_srconfigs_routes( const std::string& text ) {
		const auto                  titles = section_titles( text );
		std::vector< snap_route_t > routes;

		for( const cfg_command_t& command : split_cfg( text ) ) {
			const std::vector< std::string >& words = command.m_words;
			if( words.size( ) < 2 || !equal_without_case( words[ 0 ], "sar_on_load" ) )
				continue;

			// where is it for?
			snap_route_t route;
			std::size_t  at = 1;
			if( !read_place( words, at, route ) )
				continue;

			// what does it do there?
			load_line_t line;
			const bool  step = equal_without_case( words[ at ], "sar_function" );
			if( step ? !read_step_line( words, at, line ) : !read_start_line( words, at, line ) )
				continue;

			// the route of the same place takes it.
			snap_route_t* into{ };

			for( snap_route_t& existing : routes ) {
				if( same_place( existing, route ) )
					into = &existing;
			}

			// none yet: a new one, named by the section title above the line.
			if( !into ) {
				route.m_name    = title_above( titles, command.m_line );
				route.m_builtin = true;
				routes.push_back( std::move( route ) );
				into = &routes.back( );
			}

			add_line( std::move( line ), *into );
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
