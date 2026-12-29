#pragma once

#include "component.h"
#include "job_queue.h"
#include "map_index.h"
#include "map_names.h"
#include "render/ui_image.h"
#include "workshop_maps.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

// the workshop maps on this PC, with the names Steam gave them. A worker reads the folders when asked to, and tick( )
// takes what it found; nothing runs by itself. Everything else on the game thread.
namespace p2sr::workshop {
	class WorkshopScreen;

	// a map on this PC, for one player or for two.
	struct workshop_map_t {
		std::uint64_t m_number{ };  // its file's, the one in its path
		std::uint64_t m_item{ };    // its page on the Workshop; 0 while unknown
		std::uint64_t m_author_id{ };
		std::int64_t  m_size{ };  // in bytes
		std::int64_t  m_last_played{ };
		std::string   m_name;    // Steam's, else its file's name
		std::string   m_author;  // empty while unknown, like the picture's address
		std::string   m_picture;
		std::string   m_file;      // "workshop/<number>/<file>", as the game starts it
		bool          m_named{ };  // m_name is Steam's
		bool          m_coop{ };
		bool          m_ours{ };  // the client downloaded it; else the game did, and it is never changed
	};

	class LocalMaps : public SelfAdding< LocalMaps, Component > {
	public:
		LocalMaps( );
		~LocalMaps( ) override;

		void first_frame( ) override;
		void remove( ) override;

		// when the player last played a file, in seconds since 1970; 0 for never.
		using last_played_fn_t = std::int64_t ( * )( void* context, const std::string& file );

		// the page hears of changes. game_folder holds the game's maps, user_data the client's own and the
		// index, which is read here.
		void connect( WorkshopScreen& page, const std::string& game_folder, const std::string& user_data );
		void set_last_played( last_played_fn_t last_played, void* context ) noexcept;

		// -- the maps --

		// last played first, then by name, as of the page's last look. empty until the folders were read once.
		const std::vector< workshop_map_t >& maps( ) const noexcept {
			return m_maps;
		}

		// moves whenever the maps or their names change. 0: the folders weren't read yet.
		std::uint32_t revision( ) const noexcept {
			return m_revision;
		}

		// "workshop/<number>/<file>"; empty when it isn't on this PC.
		std::string file( std::uint64_t number ) const;

		// whether it is one of the client's own, so it can be deleted.
		bool ours( std::uint64_t number ) const;

		// deletes one of the client's own maps with its picture. the page hears how it went. false for any other map.
		bool delete_map( std::uint64_t number );

		// the folder a map on this PC is in; empty when it isn't here.
		std::string folder( std::uint64_t number ) const;

		// the name Steam gave the map the game calls "workshop/<number>/<file>"; empty while it gave none. known from
		// connect on, without the folders.
		std::string name_of( const char* map ) const;

		// who made it, known the same way.
		std::string author_of( const char* map ) const;

		// all that is known of it: its name, author, picture and page.
		map_t about( const char* map ) const;

		// the same as file( ), but from the disk now: a map that just came counts, one that was deleted doesn't.
		std::string file_now( std::uint64_t number ) const;

		// whether it is a map for two players. reads the file of one the folders' last look didn't have.
		bool coop( const char* map ) const;

		// -- what the rest of the client asks (local_maps_client.cpp) --

		// the names, for what shows a map's.
		map_names_t names( ) const;

		// a workshop map's picture for the loading screen, from the disk. false for a map without one.
		bool picture( const char* map, image_t& behind ) const;

		// whether the map is on this PC, by its name as the game starts it.
		bool here( const char* map ) const;

		// one of the game's coop maps, or a workshop map known to be for two players.
		bool for_two( const char* map ) const;

		// has the folders read again.
		void refresh( );

		// -- what the page asks (page_sources_t) --

		// its list On this PC. the answer comes once the folders were read.
		bool ask( const request_t& request );

		// each frame while the page is open: takes what the worker found.
		void tick( );

		// the page closed: what Steam told is saved.
		void stop( );

		// -- the names Steam gives --

		// the pages on the Workshop of the maps without one, at most this many. each is given out once.
		std::vector< std::uint64_t > take_unnamed( std::size_t most );

		// these weren't answered, so they may be given out again.
		void give_back( const std::vector< std::uint64_t >& items );

		// every version of the item gets them.
		void learn( const map_t& map );
		void learn_author( std::uint64_t author, const std::string& name );

		// a map was downloaded: what the page knew of it is kept, and the folders are read again.
		void arrived( const map_t& map );

	private:
		// what the worker found.
		struct scan_t {
			std::vector< workshop_map_t > m_maps;
			index_t                       m_index;
		};

		// how the worker's last deletion went, until tick( ) tells it.
		enum class deletion_t : std::uint8_t {
			none,
			done,
			failed
		};

		const workshop_map_t* find( std::uint64_t number ) const noexcept;

		void scan( index_t known );
		void scan_again( );
		void take( scan_t found );
		void answer( );
		void sort( );
		void changed( );

		std::int64_t last_played( const std::string& file ) const;

		// the rows of the page.
		std::vector< map_t > rows( ) const;

		WorkshopScreen*  m_page{ };
		last_played_fn_t m_last_played{ };
		void*            m_context{ };
		std::string      m_game_folder;
		std::string      m_own_folder;
		std::string      m_index_file;

		// the maps, and what is known of them and of earlier ones.
		std::vector< workshop_map_t > m_maps;
		index_t                       m_index;
		std::uint32_t                 m_revision{ };
		bool                          m_unsaved{ };
		bool                          m_told{ };  // Steam told a name since the last tick
		std::vector< std::uint64_t >  m_given_out;
		std::vector< map_t >          m_early;  // what is known of maps the next scan finds

		// the page's request that waits for the folders; 0 for none.
		std::uint32_t m_asked{ };

		// the worker, and what it left to take.
		JobQueue         m_worker;
		std::atomic_bool m_cancel{ };
		bool             m_scanning{ };
		bool             m_again{ };  // a map arrived or went while it scanned
		std::atomic_bool m_found{ };  // m_scan holds what a scan found
		std::mutex       m_mutex;
		scan_t           m_scan;

		std::atomic< deletion_t > m_deletion{ deletion_t::none };
	};
}
