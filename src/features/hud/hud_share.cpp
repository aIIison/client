#include "hud_share.h"

#include "hud_options.h"
#include "text.h"

#include <utility>

namespace p2sr::hud {
	std::string write_shared( const shared_layout_t& layout ) {
		// one line for the name: a line break in it would start an element.
		std::string out;

		for( const char character : layout.m_name )
			out += character == '\n' || character == '\r' ? ' ' : character;

		out += '\n';

		for( const shared_element_t& element : layout.m_elements )
			out += element.m_id + " " + element.m_setting + "\n";

		return out;
	}

	bool read_shared( const std::string& payload, shared_layout_t& out, std::string& error ) {
		// read whole or not at all.
		out = { };
		shared_layout_t layout;
		std::size_t     line_number{ };
		std::size_t     start{ };
		while( start <= payload.size( ) ) {
			std::size_t end = payload.find( '\n', start );
			if( end == std::string::npos )
				end = payload.size( );

			std::string line = payload.substr( start, end - start );
			start            = end + 1;

			if( !line.empty( ) && line.back( ) == '\r' )
				line.pop_back( );

			if( ++line_number == 1 ) {
				layout.m_name = trim( line );
				continue;
			}

			if( line.empty( ) )
				continue;

			const std::size_t space = line.find( ' ' );
			shared_element_t  element{ line.substr( 0, space ),
                                      space == std::string::npos ? std::string{ } : line.substr( space + 1 ) };
			placement_t       placement{ };
			option_values_t   values{ };

			if( !valid_identifier( element.m_id, 1, 32 ) ||
			    !parse_setting( element.m_setting.c_str( ), { }, placement, values ) ) {
				error = "line " + std::to_string( line_number ) + " isn't an element's place";
				return false;
			}

			for( const shared_element_t& other : layout.m_elements ) {
				if( other.m_id == element.m_id ) {
					error = "it names " + element.m_id + " twice";
					return false;
				}
			}

			if( layout.m_elements.size( ) >= max_shared_elements ) {
				error = "it holds more than " + std::to_string( max_shared_elements ) + " elements";
				return false;
			}

			layout.m_elements.push_back( std::move( element ) );
		}

		if( layout.m_elements.empty( ) ) {
			error = "it holds no elements";
			return false;
		}

		out = std::move( layout );
		return true;
	}

	shared_layout_t share_layout( const HudRegistry& registry, layout_id_t layout, const std::string& name ) {
		shared_layout_t shared{ name, {} };

		for( std::size_t index = 0; index < registry.count( ); ++index ) {
			const hud_element_t* element = registry.element( index );
			shared.m_elements.push_back(
			    { element->m_id, format_setting( registry.placement( index, layout ), registry.options( index ),
			                                     registry.values( index, layout ) ) } );
		}

		return shared;
	}

	shared_import_t import_layout( HudRegistry& registry, layout_id_t layout, const shared_layout_t& shared ) {
		shared_import_t result;

		for( const shared_element_t& element : shared.m_elements ) {
			std::size_t index = registry.count( );

			for( std::size_t at = 0; at < registry.count( ); ++at ) {
				if( registry.element( at )->m_id == element.m_id )
					index = at;
			}

			if( index == registry.count( ) ) {
				++result.m_unknown;
				continue;
			}

			// the element's own table reads its options; ones it doesn't
			// have are skipped and stay at their defaults.
			placement_t     placement = registry.placement( index, layout );
			option_values_t values    = registry.values( index, layout );
			if( !parse_setting( element.m_setting.c_str( ), registry.options( index ), placement, values ) )
				continue;

			// Run mode never shows a practice-only element.
			if( placement.m_visible && registry.element( index )->m_practice_only && layout != layout_id_t::practice ) {
				placement.m_visible = false;
				++result.m_held;
			}
			else if( placement.m_visible )
				++result.m_shown;

			registry.set_placement( index, layout, placement );
			registry.set_values( index, layout, values );
			++result.m_placed;
		}

		return result;
	}
}
