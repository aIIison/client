#pragma once

#include <atomic>
#include <cstddef>
#include <mutex>
#include <utility>
#include <vector>

// what the Modpacks page was asked to do (#488). RmlUi runs a page's events
// on the thread that presents, which isn't the game thread while the game
// renders on its own thread (mat_queue_mode 2); everything a click does to
// the modpacks (the switches, the order, a scan, the frame listeners, the
// config) belongs to the game thread. so a click only queues its request
// here, and the game thread runs the requests at its next frame: one atomic
// load a frame while none waits.
namespace p2sr::modpacks {
	enum class page_action_t {
		toggle,  // switch the row's modpack on or off
		move,    // move the row's modpack m_places up (< 0) or down
		watch,   // "Apply changes on their own"
		reload,  // read the folders again
	};

	struct page_request_t {
		page_action_t m_action{ };
		std::size_t   m_index{ };  // the row, for toggle and move
		int           m_places{ };
	};

	class PageRequests {
	public:
		// any thread.
		void push( const page_request_t& request ) {
			const std::lock_guard lock{ m_mutex };
			m_requests.push_back( request );
			m_pending.store( true, std::memory_order_release );
		}

		// the game thread, each frame: whether take( ) has anything.
		bool pending( ) const noexcept {
			return m_pending.load( std::memory_order_acquire );
		}

		// the game thread: every request since the last take, oldest first.
		std::vector< page_request_t > take( ) {
			std::vector< page_request_t > taken;
			const std::lock_guard         lock{ m_mutex };
			taken.swap( m_requests );
			m_pending.store( false, std::memory_order_release );
			return taken;
		}

	private:
		std::mutex                    m_mutex;
		std::vector< page_request_t > m_requests;
		std::atomic_bool              m_pending{ };
	};
}
