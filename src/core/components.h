#pragma once

#include "component.h"
#include "feature.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// a client's components: makes one of each, and puts them in and takes them out in an order that keeps what each needs.
namespace p2sr {
	class Components {
	public:
		// a shuffle other than 0 mixes what no component says an order for (tests).
		explicit Components( Client& client, std::uint32_t shuffle = shuffled );

		// what every client is made with; only tests change it.
		static inline std::uint32_t shuffled{ };

		// each stage's go in here and out in the reverse.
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
		void put_in_order( std::uint32_t shuffle );
		bool placed( const std::vector< const component_entry_t* >& others ) const;

		Client&                                     m_client;
		std::vector< std::unique_ptr< Component > > m_all;    // by name
		std::vector< Component* >                   m_order;  // as they go in
		std::vector< Component* >                   m_misplaced;
	};
}
