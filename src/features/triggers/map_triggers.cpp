#include "map_triggers.h"

#include "hash.h"
#include "text.h"

#include <cstring>
#include <string>

namespace p2sr::triggers {
	namespace {
		// pattern, with a trailing '*' for any rest, names name; no case.
		bool wildcard_matches( const char* pattern, const char* name ) noexcept {
			const std::size_t length = std::strlen( pattern );
			if( length == 0 || pattern[ length - 1 ] != '*' )
				return equal_without_case( pattern, name );

			return starts_without_case( name, pattern, length - 1 );
		}

		bool picked( const std::vector< map_pick_t >& picks, std::size_t entity ) noexcept {
			for( const map_pick_t& pick : picks ) {
				if( pick.m_entity == entity )
					return true;
			}

			return false;
		}

		// one name an input is followed back to, and the input (empty: any).
		struct hop_t {
			std::string m_name;
			std::string m_input;
		};

		void pick( std::vector< map_pick_t >& picks, std::size_t entity, std::int32_t rule ) {
			if( !picked( picks, entity ) )
				picks.push_back( { entity, rule } );
		}

		// the entity a rule watches: named by its target name, else by its class.
		struct watched_t {
			const std::string& m_name;
			bool               m_by_class;

			explicit watched_t( const rule_t& rule ) noexcept
			    : m_name{ rule.m_target_name.empty( ) ? rule.m_class_name : rule.m_target_name },
			      m_by_class{ rule.m_target_name.empty( ) } {
			}

			bool is( const map_entity_t& entity ) const noexcept {
				return target_matches( m_name.c_str( ), m_by_class ? entity.m_class_name : entity.m_target_name );
			}
		};

		// whether one of the entity's outputs goes where one of the hops waits.
		bool sends_to( const map_entity_t& source, const map_entities_t& entities, const std::vector< hop_t >& hops ) {
			for( std::uint32_t output = 0; output < source.m_output_count; ++output ) {
				const map_output_t& sent = entities.m_outputs[ source.m_first_output + output ];

				for( const hop_t& wanted : hops ) {
					if( !target_matches( wanted.m_name.c_str( ), sent.m_target ) )
						continue;

					if( wanted.m_input.empty( ) || equal_without_case( wanted.m_input.c_str( ), sent.m_input ) )
						return true;
				}
			}

			return false;
		}

		bool followed( const std::vector< hop_t >& seen, const char* name ) noexcept {
			for( const hop_t& before : seen ) {
				if( equal_without_case( before.m_name.c_str( ), name ) )
					return true;
			}

			return false;
		}

		void pick_rule( const rule_t& rule, std::int32_t index, const map_entities_t& entities,
		                std::vector< map_pick_t >& picks ) {
			const watched_t watched{ rule };
			if( watched.m_name.empty( ) )
				return;

			// the rule's own entity, when it has a box.
			for( std::size_t entity = 0; entity < entities.m_entities.size( ); ++entity ) {
				const map_entity_t& candidate = entities.m_entities[ entity ];
				if( candidate.m_bounds && watched.is( candidate ) )
					pick( picks, entity, index );
			}

			// then the entities whose outputs send the input there, a hop at a time.
			std::vector< hop_t > hops{ { watched.m_name, rule.m_input_name } };
			std::vector< hop_t > seen{ hops };

			for( std::size_t hop = 0; hop < max_hops && !hops.empty( ); ++hop ) {
				std::vector< hop_t > next;

				for( std::size_t entity = 0; entity < entities.m_entities.size( ); ++entity ) {
					const map_entity_t& source = entities.m_entities[ entity ];
					if( !sends_to( source, entities, hops ) )
						continue;

					// one with a box is what the player touches or uses.
					if( source.m_bounds ) {
						pick( picks, entity, index );
						continue;
					}

					// one without is followed back, once.
					if( source.m_target_name[ 0 ] && !followed( seen, source.m_target_name ) ) {
						next.push_back( { source.m_target_name, {} } );
						seen.push_back( next.back( ) );
					}
				}

				hops = std::move( next );
			}
		}
	}

	bool target_matches( const char* pattern, const char* name ) noexcept {
		if( !pattern || !name || !pattern[ 0 ] || !name[ 0 ] )
			return false;

		// either side may be the pattern.
		return wildcard_matches( pattern, name ) || wildcard_matches( name, pattern );
	}

	void pick_map_triggers( const trigger_set_t& set, const map_entities_t& entities, bool every,
	                        std::vector< map_pick_t >& picks ) {
		picks.clear( );

		// what the set's rules are tied to.
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			if( set.m_rules[ index ].m_kind == rule_kind_t::entity )
				pick_rule( set.m_rules[ index ], static_cast< std::int32_t >( index ), entities, picks );
		}

		// and every other trigger, when asked.
		if( !every )
			return;

		for( std::size_t entity = 0; entity < entities.m_entities.size( ); ++entity ) {
			const map_entity_t& candidate = entities.m_entities[ entity ];
			if( candidate.m_bounds && std::strncmp( candidate.m_class_name, "trigger_", 8 ) == 0 )
				pick( picks, entity, -1 );
		}
	}

	bool missing_from_map( const rule_t& rule, const map_entities_t& entities ) noexcept {
		const watched_t watched{ rule };
		if( rule.m_kind != rule_kind_t::entity || watched.m_name.empty( ) )
			return false;

		// is it in the level?
		for( const map_entity_t& entity : entities.m_entities ) {
			if( watched.is( entity ) )
				return false;
		}

		if( watched.m_by_class )
			return true;

		// not listed, but does some output send to it?
		for( const map_output_t& output : entities.m_outputs ) {
			if( target_matches( watched.m_name.c_str( ), output.m_target ) )
				return false;
		}

		return true;
	}

	void draw_map_triggers( WorldDraw& draw, const trigger_set_t& set, const map_entities_t& entities,
	                        const std::vector< map_pick_t >& picks, std::int32_t selected ) noexcept {
		for( const map_pick_t& pick : picks ) {
			if( pick.m_entity >= entities.m_entities.size( ) )
				continue;

			const map_entity_t& entity = entities.m_entities[ pick.m_entity ];
			const bool          tied   = pick.m_rule >= 0 && static_cast< std::size_t >( pick.m_rule ) < set.m_rules.size( );
			const bool          chosen = tied && pick.m_rule == selected;

			// the entity's place in the list and its name: the same from one
			// read of the level to the next, so a redraw keeps its fade.
			const char*         name  = entity.m_target_name[ 0 ] ? entity.m_target_name : entity.m_class_name;
			const std::uint32_t place = spread( static_cast< std::uint32_t >( pick.m_entity ) );
			const std::uint32_t key   = ( text_key( name ) ^ place ) | 1u;

			if( !draw.add_box( draw_layer_t::triggers, { entity.m_center, entity.m_size, entity.m_yaw },
			                   tied ? map_trigger_colour : other_trigger_colour, key, chosen ) )
				return;

			// a rule's box has the rule's name on top.
			if( !tied )
				continue;

			const float    top = entity.m_center.m_z + entity.m_size.m_z / 2.0f;
			const vector_t label{ entity.m_center.m_x, entity.m_center.m_y, top };
			const rule_t&  rule = set.m_rules[ static_cast< std::size_t >( pick.m_rule ) ];
			if( !draw.add_label( draw_layer_t::triggers, label, rule.m_name.c_str( ), map_trigger_colour, key,
			                     chosen ) )
				return;
		}
	}
}
