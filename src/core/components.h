#pragma once

#include "component.h"
#include "feature.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// a client's components (component.h): makes one of each, and puts them in and takes them out in an order
// that keeps what each needs.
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

		// what each of them works with.
		services_t services( ) const noexcept;

		// those of a stage go in, or of every stage from the first to the last; and out, in the reverse order.
		void install( stage_t first, stage_t last );
		void remove( stage_t first, stage_t last );

		void install( stage_t stage ) {
			install( stage, stage );
		}

		void remove( stage_t stage ) {
			remove( stage, stage );
		}

		// one of them goes in, when what it needs works. it goes out with its stage.
		void install( Component& component );

		// the game runs: each that went in hears it once.
		void first_frame( );

		// every feature follows its row and the mode.
		void follow( );

		// what each is really doing now.
		void report( Report& report ) const;

		Component& at( const component_entry_t& entry ) const {
			return *m_all[ entry.m_place ];
		}

		// a row's feature, null for no row.
		FeatureBase* feature( feature_t which ) const noexcept;

		// every one, as they go in.
		const std::vector< Component* >& in_order( ) const noexcept {
			return m_order;
		}

		// the ones that need each other in a circle, or need one of a later stage: they never go in.
		const std::vector< Component* >& misplaced( ) const noexcept {
			return m_misplaced;
		}

	private:
		void remove( Component& component );
		void put_in_order( );
		bool placed( const std::vector< const component_entry_t* >& others ) const;

		Client&                                     m_client;
		std::vector< std::unique_ptr< Component > > m_all;    // by name
		std::vector< Component* >                   m_order;  // as they go in
		std::vector< Component* >                   m_misplaced;
	};
}
