#pragma once

#include "partner_sets/partner_sets.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// one candidate per level and run. the two loads of the Hub 5 skip compete together.
namespace p2sr::picker {
	inline constexpr std::size_t board_depth{ 10 };

	struct deaths_t {
		std::size_t m_blue{ };
		std::size_t m_orange{ };

		std::size_t total( ) const noexcept {
			return m_blue + m_orange;
		}
	};

	struct load_t {
		partner_sets::segment_t m_pair;
		deaths_t                m_deaths;
		bool                    m_played{ };  // an interaction before a restart
	};

	struct choice_t {
		partner_sets::segment_t m_first;
		partner_sets::segment_t m_restart;
		deaths_t                m_deaths;

		std::int64_t ticks( ) const noexcept {
			return static_cast< std::int64_t >( m_first.m_ticks ) + m_restart.m_ticks;
		}
	};

	struct candidate_t {
		partner_sets::download_t m_download;
		std::vector< choice_t >  m_choices;  // zero ticks for an ineligible level
	};

	struct level_t {
		const char*  m_map;
		std::int32_t m_visit;
	};

	bool                   transient_failure( const os::http_response_t& response ) noexcept;
	bool                   reaches_exit( const std::uint8_t* data, std::size_t size, std::int32_t exit_tick );
	std::vector< level_t > route( );
	bool                   matches_board( const std::vector< load_t >& loads, std::int64_t milliseconds );
	bool                   group_levels( const std::vector< load_t >& loads, candidate_t& run );
	bool                   read_run( const std::vector< run_demos::demo_t >& demos, candidate_t& run );

	// an empty set when even all the downloads together leave a gap.
	struct list_t {
		std::vector< partner_sets::download_t > m_downloads;
		std::vector< choice_t >                 m_levels;
	};

	list_t      choose( const std::vector< candidate_t >& runs, bool report = false );
	std::string source( const list_t& list );
}
