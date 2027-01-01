#pragma once

#include "component.h"
#include "fullgame/run_demos.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// the recorded partner's All Main Courses run, one pair of demos per level or hub load.
namespace p2sr::recorded_partner {
	struct replay_demo_t;
}

namespace p2sr::partner_sets {
	// the shipped list, in play order. both names are from the same run, as run_demos saved them.
	struct segment_t {
		std::string  m_map;
		std::int32_t m_visit{ };  // 0 outside the hub, 1 to 5 in it, 6 for the Hub 5 restart
		std::string  m_run_id;
		std::string  m_blue;
		std::string  m_orange;
		std::int32_t m_ticks{ };  // level time, which can include an earlier load
	};

	// one download can supply several levels. the run's comment holds the runners' links.
	struct download_t {
		speedrun::run_t m_run;
		std::uint64_t   m_bytes{ };
	};

	struct sources_t {
		std::string               m_user_data;
		std::vector< segment_t >  m_segments;
		std::vector< download_t > m_downloads;

		// the folder holding bin, for the maps' own files. asked as a level is read: the client starts before the engine.
		std::string ( *m_game_root )( ){ };

		// tests answer the requests themselves.
		run_demos::transport_fn_t m_transport{ };
		void*                     m_transport_context{ };
	};

	enum class phase_t : std::uint8_t {
		off,
		checking,
		idle,
		downloading,
		cancelled,
	};

	struct state_t {
		phase_t       m_phase{ phase_t::off };
		std::size_t   m_levels{ };
		std::size_t   m_downloaded{ };  // complete pairs, including those already on disk
		std::uint64_t m_bytes{ };       // size of the runs still needed, fixed during a download
		std::size_t   m_runs{ };
		std::size_t   m_finished{ };  // runs tried in this download, in the list's order

		// the link of the run after those, in bytes or in files for a folder. zero total when unknown.
		std::uint64_t m_received{ };
		std::uint64_t m_total{ };
	};

	// a lookup borrows the list and the reason until remove. an unknown map or visit has no segment.
	struct level_t {
		const segment_t*       m_segment{ };
		const speedrun::run_t* m_run{ };  // names both runners, even before the download
		const char*            m_problem{ };
		bool                   m_downloaded{ };
		bool                   m_ready{ };  // both replays can be taken

		// a try to download them failed. demos that are there but can't be read keep their level.
		bool failed( ) const noexcept {
			return m_problem && !m_downloaded;
		}
	};

	class PartnerSets : public SelfAdding< PartnerSets, Component > {
	public:
		PartnerSets( );
		~PartnerSets( ) override;

		void install( ) override;
		void remove( ) override;

		// checking the local pairs, downloading and reading replays all run on the loader.
		bool install( sources_t sources );

		state_t state( ) const noexcept;
		bool    download( );  // only the runs with missing pairs
		void    cancel( ) noexcept;

		level_t level( const char* map, std::int32_t visit = 0 ) const noexcept;

		// prepare this level and the one after it. false for an unknown or missing pair.
		bool read_ahead( const char* map, std::int32_t visit = 0 );

		// swap both prepared replays into the session without waiting. read_ahead prepares a restart too.
		bool take( const char* map, std::int32_t visit, recorded_partner::replay_demo_t& blue,
		           recorded_partner::replay_demo_t& orange );

		// the session is over: the prepared replays leave the memory.
		void forget( );

	private:
		class Loader;
		std::unique_ptr< Loader > m_loader;
	};
}
