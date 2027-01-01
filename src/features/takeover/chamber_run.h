#pragma once

#include "recorded_partner/replay.h"
#include "run/ghost.h"
#include "run_loader.h"

#include <cstdint>
#include <string>

// the run a chamber is taken over from: which one it is, how far its demo got, and its timeline. the demo is read on a
// thread of its own. game thread only.
namespace p2sr::takeover {
	struct takeover_sources_t;

	inline constexpr const char* not_a_chamber{ "Takeover is for challenge mode chambers, alone or in Solo Co-op." };

	class ChamberRun {
	public:
		// what says which demo it is; it outlives this.
		void set_sources( const takeover_sources_t* sources ) noexcept {
			m_sources = sources;
		}

		// once a frame while it is wanted: the run on that map (empty for none) with those robots. it is asked for when
		// it is another one or may have changed, and read. true when there is another run now, or none any more.
		bool follow( const std::string& map, const robots_t& robots );

		void clear( );

		bool is( const std::string& map, const robots_t& robots ) const noexcept {
			return m_map == map && m_robots.m_slot == robots.m_slot && m_robots.m_both == robots.m_both;
		}

		// its demo is being read.
		bool busy( ) const noexcept {
			return m_loader.busy( );
		}

		// once, when there is a run: its demos, for what plays them.
		void give( recorded_partner::Replay& own, recorded_partner::Replay& other );

		// why there is none; null when there is one.
		const char* problem( ) const noexcept {
			return m_problem;
		}

		ghost::demo_state_t demo_state( ) const noexcept {
			return m_demo_state;
		}

		const std::string& map( ) const noexcept {
			return m_map;
		}

		const robots_t& robots( ) const noexcept {
			return m_robots;
		}

		// the run from start to end; empty while there is none.
		const run_timeline_t& timeline( ) const noexcept {
			return m_run.m_timeline;
		}

	private:
		bool ask( );
		bool none( const char* why );

		const takeover_sources_t* m_sources{ };
		RunLoader                 m_loader;
		loaded_run_t              m_run;

		// what it is for, and what the last answer about it was.
		std::string         m_map;
		robots_t            m_robots;
		std::string         m_path;  // the demo read, or being read; empty for none
		std::uint32_t       m_revision{ };
		const char*         m_problem{ not_a_chamber };
		ghost::demo_state_t m_demo_state{ };
	};
}
