#pragma once

#include "http.h"
#include "menus/chamber_backdrop.h"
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

// the maps' pictures on the Workshop page: a small copy of each the list shows, and a large one of the marked map's for
// the background. workers fetch them from Steam's picture servers and make them ready; the game thread only hands them to
// the UI. One that is missing, too large or not a picture stays away. Everything but the workers on the game thread.
namespace p2sr::workshop {
	// the address of a small copy of a picture, or of one as large as a background needs. a picture that is smaller comes
	// as it is. empty when it isn't one of Steam's picture servers over HTTPS.
	std::string small_picture( const std::string& address );
	std::string large_picture( const std::string& address );

	// a map's picture in the sizes the page shows: the first two come from the small copy, the last from the large one.
	struct picture_sizes_t {
		image_t m_for_row;
		image_t m_for_card;
		image_t m_behind;  // behind the whole page
	};

	// decodes a small copy of a stranger's picture and cuts it to 16:9 for the row and the card. false for anything that
	// isn't a picture or has too many pixels.
	bool read_picture( const std::string& file, picture_sizes_t& sizes );

	class Pictures {
	public:
		// the small ones Steam sends are 5 to 35 KB, the originals up to a few MB.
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

		static constexpr std::size_t worker_count{ 8 };

		// performs one request; tests replace it.
		using transport_fn_t = os::http_response_t ( * )( void* context, const os::http_request_t& request );

		struct wanted_t {
			std::uint64_t m_id;
			std::string   m_address;
			bool          m_marked{ };  // it is the background too
		};

		Pictures( ) = default;
		~Pictures( );
		Pictures( const Pictures& )            = delete;
		Pictures& operator=( const Pictures& ) = delete;

		// the file at a small_picture or large_picture address, on a worker; empty when it couldn't be fetched or is larger
		// than max_size. null: os::http_get.
		static std::string fetch_file( transport_fn_t transport, void* context, const std::string& address,
		                               std::size_t max_size, const std::atomic_bool& cancel );

		// the backdrop that shows the large ones: what it shows stays when another map is marked. null: none.
		void set_backdrop( const ChamberBackdrop* backdrop ) noexcept {
			m_backdrop = backdrop;
		}

		// null: os::http_get. before the first request.
		void set_transport( transport_fn_t transport, void* context ) noexcept;

		// the client's own workshop folder: a large picture replaces the one saved beside its map there. before the first
		// request.
		void set_own_folder( std::string folder );

		// the maps in view, the most wanted first. the ones that wait from an earlier call are forgotten.
		void request( const std::vector< wanted_t >& wanted );

		// true when a picture became ready; costs one atomic load otherwise.
		bool tick( );

		// what an img shows; empty until the picture is there.
		const char* for_row( std::uint64_t id ) const noexcept;
		const char* for_card( std::uint64_t id ) const noexcept;
		const char* behind( std::uint64_t id ) const noexcept;

		// whether none will come: it couldn't be fetched, or its address isn't one of Steam's.
		bool missing( const wanted_t& map ) const;

		// the page closes: stops the transfers and frees every picture. take the sources off the rows first.
		void release( );

		// release( ), and ends the workers.
		void remove( );

	private:
		// one of a map's two copies.
		struct copy_t {
			std::uint64_t m_id;
			bool          m_large;

			bool operator==( const copy_t& other ) const noexcept {
				return m_id == other.m_id && m_large == other.m_large;
			}
		};

		struct job_t {
			copy_t        m_copy;
			std::uint32_t m_opening;  // the m_opening it was asked in
			std::string   m_address;
		};

		struct result_t {
			copy_t          m_copy;
			std::uint32_t   m_opening;
			picture_sizes_t m_sizes;  // empty ones: there is no picture
		};

		// a copy that was fetched, or couldn't be.
		struct entry_t {
			copy_t        m_copy;
			std::uint32_t m_wanted;  // the request that last wanted it
			char          m_for_row[ 48 ];
			char          m_for_card[ 48 ];
			char          m_behind[ 48 ];
		};

		const entry_t* find( const copy_t& copy ) const noexcept;
		static void    remove_pictures( const entry_t& entry );

		void start( );
		void want( const copy_t& copy, std::string address );
		void add( result_t result );
		void free_backgrounds( );
		void free_unwanted( );

		// the workers'.
		void work( );
		void fetch( const job_t& job, picture_sizes_t& sizes ) const;

		// the game thread's.
		std::vector< entry_t > m_entries;
		std::uint32_t          m_requests{ };
		std::uint64_t          m_marked{ };  // the map of the last request whose large picture is wanted
		const ChamberBackdrop* m_backdrop{ };

		// where the files come from.
		transport_fn_t m_transport{ };
		void*          m_transport_context{ };
		std::string    m_own_folder;

		// shared, under the mutex.
		std::array< std::thread, worker_count > m_workers;
		std::mutex                              m_mutex;
		std::condition_variable                 m_wake;
		std::deque< job_t >                     m_waiting;
		std::vector< copy_t >                   m_fetching;  // of this opening, until tick( ) took it
		std::vector< result_t >                 m_results;
		std::uint32_t                           m_opening{ };  // counts the page's openings
		bool                                    m_stop{ };

		std::atomic_bool m_arrived{ };  // m_results has something
		std::atomic_bool m_cancel{ };   // the page is closed: transfers stop
	};
}
