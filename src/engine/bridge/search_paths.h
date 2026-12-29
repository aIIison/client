#pragma once

#include "filesystem/file_system.h"
#include "mounted_content.h"

#include <cstddef>

namespace p2sr {
	struct game_state_t;

	// the client's own folders among the game's search paths: demos are recorded into one, run saves are kept in one, and
	// maps are found in one. the paths are the game's (os::game_path). game thread only.
	class SearchPaths {
	public:
		// null takes back what was given; remove( ) first.
		void connect( sdk::IFileSystem* files ) noexcept {
			m_files = files;
		}

		void remove( );

		// the file system writes only under a search path (docs/re/engine_events.md). false when the folder's path is
		// too long. one folder of each kind at a time: the previous one goes.
		bool record_into( const char* folder );
		bool save_into( const char* folder );
		void drop_saves( );

		// the folder demos are recorded into, for a savestate; set_recorded( ) brings a saved one back.
		const char* recorded( ) const noexcept {
			return m_demos;
		}

		void set_recorded( const char* folder ) noexcept;

		// what the game's own search paths and VPKs are now. false when the file system doesn't say.
		bool mounted( mounted_content_t& content ) const;

		// -- workshop maps --

		// a folder whose maps the game finds too, behind its own. in coop it is a search path only for a workshop map: the
		// official maps' files have to be both players' (docs/re/coop.md). false when its path is too long.
		bool use_workshop( const char* folder );

		// whether the matchmaking has a coop session, from its lobby on. the game's state only shows one in a map.
		void set_coop_session( bool coop );

		// a coop session is about to change to this map, which the game looks for before its load begins.
		void change_level( const char* map );

		// a load began; official_coop: of one of the game's coop maps. split screen has no session, and shows only once its
		// map is in.
		void load_began( const char* level, bool official_coop );
		void load_ended( );

		// the game's state, every frame. offline: no map, and none on its way.
		void follow( const game_state_t& state, bool offline );

		// a savestate brought back the list of search paths as it was then.
		void savestate_loaded( );

	private:
		static constexpr std::size_t longest_path{ 260 };

		using path_t = char[ longest_path ];

		bool put( path_t& kept, const char* id, const char* folder );
		void take_out( path_t& kept, const char* id );
		void place_workshop( );

		sdk::IFileSystem* m_files{ };
		path_t            m_demos{ };
		path_t            m_saves{ };
		path_t            m_workshop{ };
		bool              m_workshop_found{ };  // it is a search path now
		bool              m_coop_session{ };
		bool              m_coop_load{ };
		bool              m_own_next{ };  // a workshop map comes next, until it is in
		bool              m_in_coop{ };   // on a map that isn't a workshop map
		bool              m_loading{ };
	};
}
