#pragma once

#include "config.h"
#include "run_points.h"

#include <cstddef>
#include <vector>

// a run's points as the choices of the Take over at row: "Your point", then "3.42 Blue portal" and so on. the config
// reads the list live, so it stays where it is and changes in place; it ends at the first null id.
namespace p2sr::takeover {
	inline constexpr const char* own_point_id{ "own" };
	inline constexpr const char* own_point_name{ "Your point" };

	class PointList {
	public:
		PointList( );
		PointList( const PointList& )            = delete;
		PointList& operator=( const PointList& ) = delete;

		void set( std::vector< run_point_t > points );

		// the point a choice's id names; null for the player's own, or for one of another run.
		const run_point_t* find( const char* id ) const noexcept;

		const setting_choice_t* choices( ) const noexcept {
			return m_choices.data( );
		}

		static constexpr std::size_t choice_count{ max_points + 1 };

	private:
		// a time and a name.
		static constexpr std::size_t label_size{ max_store_split_name + 16 };

		struct label_t {
			char m_text[ label_size ];
		};

		// never resized: the choices point into the labels. a choice's id is its label, so a saved one is found again
		// whenever its run is.
		std::vector< run_point_t >      m_points;
		std::vector< label_t >          m_labels;
		std::vector< setting_choice_t > m_choices;
	};
}
