#pragma once

#include "http.h"
#include "render/ui_image.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// the maps' pictures on the Workshop page. workers fetch the ones the list shows from Steam's picture servers, decode
// and shrink them; the game thread only hands a ready one to the UI. A picture that is missing, too large or not a
// picture stays away, and the row keeps its plain box. Everything but the workers on the game thread.
namespace p2sr::workshop {
	// the address of a small copy of a picture; empty when it isn't one of Steam's picture servers over HTTPS.
	std::string small_picture( const std::string& address );

	// decodes a picture of a stranger and cuts it to 16:9, once for its row and once for the card. false for anything
	// that isn't a picture or has too many pixels.
	bool read_picture( const std::string& file, image_t& for_row, image_t& for_card );

	class Pictures {
	public:
		// the small ones Steam sends are 5 to 25 KB, the originals up to a few MB.
		static constexpr std::size_t max_file_size{ 128 * 1024 };

		// the largest side a picture may have; small_picture asks for less.
		static constexpr std::int32_t max_side{ 512 };

		// twice what a row and the card take at 1080p, or the same.
		static constexpr std::int32_t row_width{ 160 };
		static constexpr std::int32_t row_height{ 90 };
		static constexpr std::int32_t card_width{ 256 };
		static constexpr std::int32_t card_height{ 144 };

		// the pictures kept: the rows bound, and some that were scrolled past.
		static constexpr std::size_t capacity{ 64 };

		static constexpr std::size_t worker_count{ 4 };

		// performs one request; tests replace it.
		using transport_fn_t = os::http_response_t ( * )( void* context, const os::http_request_t& request );

		struct wanted_t {
			std::uint64_t m_id;
			std::string   m_address;
		};

		Pictures( ) = default;
		~Pictures( );
		Pictures( const Pictures& )            = delete;
		Pictures& operator=( const Pictures& ) = delete;

		// null: os::http_get. before the first request.
		void set_transport( transport_fn_t transport, void* context ) noexcept;

		// the maps in view, the most wanted first. the ones that wait from an earlier call are forgotten.
		void request( const std::vector< wanted_t >& wanted );

		// true when a picture became ready; costs one atomic load otherwise.
		bool tick( );

		// what an img shows; empty until the picture is there.
		const char* for_row( std::uint64_t id ) const noexcept;
		const char* for_card( std::uint64_t id ) const noexcept;

		// the page closes: stops the transfers and frees every picture. take the sources off the rows first.
		void release( );

		// release( ), and ends the workers.
		void remove( );

	private:
		struct job_t {
			std::uint64_t m_id;
			std::uint32_t m_opening;  // the m_opening it was asked in
			std::string   m_address;
		};

		struct result_t {
			std::uint64_t m_id;
			std::uint32_t m_opening;
			image_t       m_for_row;  // both empty: there is no picture
			image_t       m_for_card;
		};

		// a map whose picture was fetched, or couldn't be.
		struct entry_t {
			std::uint64_t m_id;
			std::uint32_t m_wanted;  // the request that last wanted it
			char          m_for_row[ 48 ];
			char          m_for_card[ 48 ];
		};

		const entry_t* find( std::uint64_t id ) const noexcept;

		void start( );
		void add( const result_t& result );
		void free_unwanted( );

		// the workers.
		void work( );
		void fetch( const job_t& job, result_t& result ) const;

		// the game thread's.
		std::vector< entry_t > m_entries;
		std::uint32_t          m_requests{ };

		// where the files come from.
		transport_fn_t m_transport{ };
		void*          m_transport_context{ };

		// shared, under the mutex.
		std::array< std::thread, worker_count > m_workers;
		std::mutex                              m_mutex;
		std::condition_variable                 m_wake;
		std::deque< job_t >                     m_waiting;
		std::vector< std::uint64_t >            m_fetching;  // of this opening, until tick( ) took it
		std::vector< result_t >                 m_results;
		std::uint32_t                           m_opening{ };  // counts the page's openings
		bool                                    m_stop{ };

		std::atomic_bool m_arrived{ };  // m_results has something
		std::atomic_bool m_cancel{ };   // the page is closed: transfers stop
	};
}
