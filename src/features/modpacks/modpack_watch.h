#pragma once

#include <chrono>
#include <cstdint>

// the folder watch's debounce (#417): one reload once the watched folders
// were quiet for a moment, however many saves came before. fed the
// watcher's change count (os/folder_watch.h) on the game thread.
namespace p2sr::modpacks {
	using watch_clock_t = std::chrono::steady_clock;

	class WatchDebounce {
	public:
		static constexpr std::chrono::milliseconds quiet{ 500 };

		// start from the count the watch has now: what came before is
		// not a change.
		void reset( std::uint64_t changes ) noexcept {
			m_seen    = changes;
			m_pending = false;
		}

		// whether the clock needs reading at all: the count moved, or a
		// reload waits for the quiet to end. false costs one comparison.
		bool active( std::uint64_t changes ) const noexcept {
			return m_pending || changes != m_seen;
		}

		// true once per burst: the moment to reload.
		bool update( std::uint64_t changes, watch_clock_t::time_point now ) noexcept {
			if( changes != m_seen ) {
				m_seen    = changes;
				m_last    = now;
				m_pending = true;
				return false;
			}
			if( !m_pending || now - m_last < quiet )
				return false;

			m_pending = false;
			return true;
		}

		bool pending( ) const noexcept {
			return m_pending;
		}

	private:
		std::uint64_t             m_seen{ };
		watch_clock_t::time_point m_last{ };
		bool                      m_pending{ };
	};
}
