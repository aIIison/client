#include "map_triggers.h"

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

		void pick_rule( const rule_t& rule, std::int32_t index, const map_entities_t& entities,
		                std::vector< map_pick_t >& picks ) {
			const bool         by_class = rule.m_target_name.empty( );
			const std::string& target   = by_class ? rule.m_class_name : rule.m_target_name;
			if( target.empty( ) )
				return;

			const auto add = [ & ]( std::size_t entity ) {
				if( !picked( picks, entity ) )
					picks.push_back( { entity, index } );
			};

			// the rule's own entity, when it has a box.
			for( std::size_t entity = 0; entity < entities.m_entities.size( ); ++entity ) {
				const map_entity_t& candidate = entities.m_entities[ entity ];
				if( candidate.m_bounds &&
				    target_matches( target.c_str( ), by_class ? candidate.m_class_name : candidate.m_target_name ) )
					add( entity );
			}

			// the entities whose outputs send the input there: one with a box is
			// what the player touches or uses; one without is followed back.
			std::vector< hop_t > hops{ { target, rule.m_input_name } };
			std::vector< hop_t > seen{ hops };

			for( std::size_t hop = 0; hop < max_hops && !hops.empty( ); ++hop ) {
				std::vector< hop_t > next;

				for( std::size_t entity = 0; entity < entities.m_entities.size( ); ++entity ) {
					const map_entity_t& source = entities.m_entities[ entity ];
					bool                fires{ };
					for( std::uint32_t output = 0; output < source.m_output_count && !fires; ++output ) {
						const map_output_t& sent = entities.m_outputs[ source.m_first_output + output ];

						for( const hop_t& wanted : hops ) {
							if( target_matches( wanted.m_name.c_str( ), sent.m_target ) &&
							    ( wanted.m_input.empty( ) ||
							      equal_without_case( wanted.m_input.c_str( ), sent.m_input ) ) )
								fires = true;
						}
					}

					if( !fires )
						continue;

					if( source.m_bounds )
						add( entity );
					else if( source.m_target_name[ 0 ] ) {
						bool known{ };

						for( const hop_t& before : seen )
							known = known || equal_without_case( before.m_name.c_str( ), source.m_target_name );

						if( !known ) {
							next.push_back( { source.m_target_name, {} } );
							seen.push_back( next.back( ) );
						}
					}
				}

				hops = std::move( next );
			}
		}
	}

	bool target_matches( const char* pattern, const char* name ) noexcept {
		if( !pattern || !name || !pattern[ 0 ] || !name[ 0 ] )
			return false;

		return wildcard_matches( pattern, name ) || wildcard_matches( name, pattern );
	}

	void pick_map_triggers( const trigger_set_t& set, const map_entities_t& entities, bool every,
	                        std::vector< map_pick_t >& picks ) {
		picks.clear( );

		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			if( set.m_rules[ index ].m_kind == rule_kind_t::entity )
				pick_rule( set.m_rules[ index ], static_cast< std::int32_t >( index ), entities, picks );
		}

		if( !every )
			return;

		for( std::size_t entity = 0; entity < entities.m_entities.size( ); ++entity ) {
			const map_entity_t& candidate = entities.m_entities[ entity ];
			if( candidate.m_bounds && std::strncmp( candidate.m_class_name, "trigger_", 8 ) == 0 &&
			    !picked( picks, entity ) )
				picks.push_back( { entity, -1 } );
		}
	}

	bool missing_from_map( const rule_t& rule, const map_entities_t& entities ) noexcept {
		const bool         by_class = rule.m_target_name.empty( );
		const std::string& target   = by_class ? rule.m_class_name : rule.m_target_name;
		if( rule.m_kind != rule_kind_t::entity || target.empty( ) )
			return false;

		for( const map_entity_t& entity : entities.m_entities ) {
			if( target_matches( target.c_str( ), by_class ? entity.m_class_name : entity.m_target_name ) )
				return false;
		}

		if( by_class )
			return true;

		for( const map_output_t& output : entities.m_outputs ) {
			if( target_matches( target.c_str( ), output.m_target ) )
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
			const bool tied   = pick.m_rule >= 0 && static_cast< std::size_t >( pick.m_rule ) < set.m_rules.size( );
			const bool chosen = tied && pick.m_rule == selected;

			// the entity's place in the list and its name: the same from one
			// read of the level to the next, so a redraw keeps its fade.
			const std::uint32_t key =
			    ( text_key( entity.m_target_name[ 0 ] ? entity.m_target_name : entity.m_class_name ) ^
			      ( static_cast< std::uint32_t >( pick.m_entity ) * 2654435761u ) ) |
			    1u;

			if( !draw.add_box( draw_layer_t::triggers, entity.m_center, entity.m_size, entity.m_yaw,
			                   tied ? map_trigger_colour : other_trigger_colour, key, chosen ) )
				return;

			if( !tied )
				continue;

			const vector_t label{ entity.m_center.m_x, entity.m_center.m_y,
			                      entity.m_center.m_z + entity.m_size.m_z / 2.0f };
			if( !draw.add_label( draw_layer_t::triggers, label,
			                     set.m_rules[ static_cast< std::size_t >( pick.m_rule ) ].m_name.c_str( ),
			                     map_trigger_colour, key, chosen ) )
				return;
		}
	}
}
