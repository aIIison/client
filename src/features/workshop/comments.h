#pragma once

#include "http.h"
#include "job_queue.h"
#include "map_details.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

// a map's newest comments, from Steam's web address for them (docs/re/steam_ugc.md). it isn't in Valve's public
// documentation, so whatever goes wrong only means that no comments come. nothing about the player is sent. Everything
// but the request itself on the game thread.
namespace p2sr::workshop {
	class Comments {
	public:
		// ten long comments take about 50 KB.
		static constexpr std::size_t max_answer_size{ 128 * 1024 };

		// performs one request; tests replace it.
		using transport_fn_t = os::http_response_t ( * )( void* context, const os::http_post_t& post );

		Comments( ) = default;
		~Comments( );
		Comments( const Comments& )            = delete;
		Comments& operator=( const Comments& ) = delete;

		// null: os::http_post. before the first request.
		void set_transport( transport_fn_t transport, void* context ) noexcept;

		// one request at a time: an earlier one is given up. owner is the SteamID of the item's author.
		void ask( std::uint64_t item, std::uint64_t owner );

		// true once, when the comments came; costs one atomic load otherwise.
		bool take( map_comments_t& comments );

		// no answer is wanted any more.
		void stop( );

		// stop( ), and ends the worker.
		void remove( );

	private:
		// the worker.
		void fetch( std::uint32_t request, std::uint64_t item, std::uint64_t owner );

		transport_fn_t m_transport{ };
		void*          m_transport_context{ };

		// the number of the request that is wanted; any other one ends without an answer.
		std::atomic_uint32_t m_wanted{ };
		std::atomic_bool     m_cancel{ };

		std::atomic_bool m_arrived{ };  // m_answer is a new one
		std::mutex       m_mutex;
		std::uint32_t    m_answered{ };  // the number of the request m_answer is for
		map_comments_t   m_answer;

		// last: it ends before what its jobs use.
		JobQueue m_worker;
	};
}
