#include "search_paths.h"

#include "console.h"
#include "game_state.h"
#include "text.h"
#include "tier0/memory.h"
#include "user_data.h"
#include "workshop_map.h"

#include <algorithm>
#include <cstring>

namespace p2sr {
	namespace {
		constexpr const char* demo_id{ "P2SR_DEMOS" };
		constexpr const char* save_id{ "P2SR_SAVES" };

		// where the game looks for maps.
		constexpr const char* game_id{ "GAME" };

		bool fits( const char* folder, std::size_t size ) noexcept {
			return folder && folder[ 0 ] && std::strlen( folder ) < size;
		}
	}

	void SearchPaths::remove( ) {
		take_out( m_demos, demo_id );
		drop_saves( );

		if( m_workshop_found )
			take_out( m_workshop, game_id );

		m_workshop[ 0 ]  = '\0';
		m_workshop_found = false;
	}

	// -- where the game writes --

	bool SearchPaths::record_into( const char* folder ) {
		return put( m_demos, demo_id, folder );
	}

	bool SearchPaths::save_into( const char* folder ) {
		return put( m_saves, save_id, folder );
	}

	void SearchPaths::drop_saves( ) {
		take_out( m_saves, save_id );
	}

	void SearchPaths::set_recorded( const char* folder ) noexcept {
		copy_text( m_demos, folder );
	}

	bool SearchPaths::put( path_t& kept, const char* id, const char* folder ) {
		if( !m_files || !fits( folder, sizeof( kept ) ) )
			return false;

		if( std::strcmp( folder, kept ) == 0 )
			return true;

		// at the tail: the game's own files are found first.
		take_out( kept, id );
		m_files->AddSearchPath( folder, id, sdk::PATH_ADD_TO_TAIL );
		copy_text( kept, folder );

		return true;
	}

	void SearchPaths::take_out( path_t& kept, const char* id ) {
		if( m_files && kept[ 0 ] )
			m_files->RemoveSearchPath( kept, id );

		kept[ 0 ] = '\0';
	}

	// -- what is mounted --

	namespace {
		// the directory file of a VPK the file system names without it.
		std::string directory_file( const std::string& name ) {
			return ends_with( lowercase( name ), ".vpk" ) ? name : name + "_dir.vpk";
		}

		// the texts, and the list itself, are from the engine's allocator.
		std::vector< std::string > take_names( sdk::CUtlVector< sdk::CUtlString >& names, sdk::IMemAlloc& allocator ) {
			std::vector< std::string > taken;

			for( int index = 0; index < names.m_Size; ++index ) {
				const sdk::CUtlString& name = names.m_pMemory[ index ];
				taken.emplace_back( name.m_pMemory ? name.m_pMemory : "" );
				allocator.Free( name.m_pMemory );
			}

			allocator.Free( names.m_pMemory );

			return taken;
		}

		// ";" stands between them.
		std::vector< std::string > split_folders( const std::string& folders ) {
			std::vector< std::string > split;

			for( std::size_t start = 0; start < folders.size( ); ) {
				const std::size_t end = std::min( folders.find( ';', start ), folders.size( ) );

				if( end > start )
					split.push_back( os::path_from_game( folders.substr( start, end - start ) ) );

				start = end + 1;
			}

			return split;
		}
	}

	bool SearchPaths::mounted( mounted_content_t& content ) const {
		content = { };

		sdk::IMemAlloc* const* const allocator = &sdk::g_pMemAlloc;

		if( !m_files || !allocator || !*allocator )
			return false;

		// the folders. without the packs a map brings along: they are the map's own.
		std::vector< char > folders( 32 * 1024 );
		const int           size   = static_cast< int >( folders.size( ) );
		const int           length = m_files->GetSearchPath( game_id, false, folders.data( ), size );

		if( length <= 0 || length >= size )
			return false;

		content.m_folders = split_folders( folders.data( ) );

		// the VPKs.
		sdk::CUtlVector< sdk::CUtlString > names{ };
		m_files->GetVPKFileNames( names );

		for( const std::string& name : take_names( names, **allocator ) )
			content.m_archives.push_back( os::path_from_game( directory_file( name ) ) );

		return true;
	}

	// -- workshop maps --

	bool SearchPaths::use_workshop( const char* folder ) {
		if( !m_files || !fits( folder, sizeof( m_workshop ) ) )
			return false;

		if( std::strcmp( folder, m_workshop ) != 0 ) {
			if( m_workshop_found )
				take_out( m_workshop, game_id );

			m_workshop_found = false;
			copy_text( m_workshop, folder );
		}

		place_workshop( );
		return true;
	}

	void SearchPaths::set_coop_session( bool coop ) {
		m_coop_session = coop;
		place_workshop( );
	}

	void SearchPaths::change_level( const char* map ) {
		m_own_next = workshop_map( map );
		place_workshop( );
	}

	void SearchPaths::load_began( const char* level, bool official_coop ) {
		m_coop_load = official_coop;
		m_own_next  = workshop_map( level );
		place_workshop( );
	}

	void SearchPaths::load_ended( ) {
		m_coop_load = false;
		place_workshop( );
	}

	void SearchPaths::follow( const game_state_t& state, bool offline ) {
		const bool coop = state.m_coop_role != coop_role_t::none || state.m_splitscreen;
		m_loading       = state.m_loading;

		// between two maps it stays as it is: a guest learns the map's name only once it is in.
		if( !coop )
			m_in_coop = false;
		else if( state.m_map[ 0 ] )
			m_in_coop = !workshop_map( state.m_map );

		// the workshop map is in.
		if( workshop_map( state.m_map ) )
			m_own_next = false;

		// a load that failed never says that it ended.
		if( offline ) {
			m_coop_load = false;
			m_own_next  = false;
		}

		place_workshop( );
	}

	void SearchPaths::savestate_loaded( ) {
		if( !m_files || !m_workshop[ 0 ] )
			return;

		m_files->RemoveSearchPath( m_workshop, game_id );
		m_workshop_found = false;
		place_workshop( );
	}

	// in or out, as it should be now: out at once, but in only between two loads.
	void SearchPaths::place_workshop( ) {
		const bool official = m_in_coop || m_coop_session || m_coop_load;
		const bool wanted   = m_own_next || !official;
		const bool waits    = wanted && m_loading;

		if( !m_files || !m_workshop[ 0 ] || wanted == m_workshop_found || waits )
			return;

		if( wanted )
			m_files->AddSearchPath( m_workshop, game_id, sdk::PATH_ADD_TO_TAIL );
		else
			m_files->RemoveSearchPath( m_workshop, game_id );

		m_workshop_found = wanted;
		console_detail( "[p2sr] workshop: the client's own maps are %s\n", wanted ? "found" : "not found in the official coop maps" );
	}
}
