#pragma once

#include "component.h"
#include "feature.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// a client's components (component.h): makes one of each, and puts them in and takes them out in an order that keeps what each needs.
namespace p2sr {
	// one of each, by name, in no client yet: for what shows them all outside of one (tests, ui_sandbox).
	std::vector< std::unique_ptr< Component > > make_components( );

	// every one's name, which nothing of a mod's may take.
	const std::vector< std::string >& component_names( );

	class Components {
	public:
		explicit Components( Client& client );

		// for tests: other than 0 it mixes what no component says an order for.
		static inline std::uint32_t shuffled{ };

		// a stage's go in, and out in the reverse order.
		void install( stage_t stage );
		void remove( stage_t stage );

		// every feature follows its row and the mode.
		void follow( );

		Component& at( const component_entry_t& entry ) const {
			return *m_all[ entry.m_place ];
		}

		// a row's feature, null for one of feature_table's.
		FeatureBase* feature( feature_t which ) const noexcept;

		// every one of a kind, in install order: of< ScreenBase >( ).
		template < typename kind_t >
		std::vector< kind_t* > of( ) const {
			std::vector< kind_t* > found;

			for( Component* const component : m_order ) {
				if( auto* const one = dynamic_cast< kind_t* >( component ) )
					found.push_back( one );
			}

			return found;
		}

		// the ones that need each other in a circle, or need one of a later stage: they never go in.
		const std::vector< Component* >& misplaced( ) const noexcept {
			return m_misplaced;
		}

	private:
		void install( Component& component );
		void remove( Component& component );
		void put_in_order( );
		bool placed( const std::vector< const component_entry_t* >& others ) const;

		Client&                                     m_client;
		std::vector< std::unique_ptr< Component > > m_all;    // by name
		std::vector< Component* >                   m_order;  // as they go in
		std::vector< Component* >                   m_misplaced;
	};
}
