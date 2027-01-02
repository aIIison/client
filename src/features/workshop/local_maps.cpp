#include "local_maps.h"

#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "files.h"
#include "map_files.h"
#include "map_picture.h"
#include "own_files.h"
#include "stranger_text.h"
#include "text.h"
#include "workshop_run.h"
#include "workshop_screen.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <system_error>
#include <utility>

namespace p2sr::workshop {
	namespace {
		// on the worker, like everything else that touches the disk.
		void save_index( const std::string& file, const std::string& text ) {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( file ).parent_path( ), error );

			write_file( file, text );
		}

		workshop_map_t make_map( const found_map_t& file, bool ours ) {
			workshop_map_t map;
			map.m_number = file.m_number;
			map.m_item   = file.m_item;
			map.m_size   = file.m_size;
			map.m_file   = file.m_file;
			map.m_ours   = ours;

			return map;
		}

		// the game's own editor names files after a number, which says more with a word before it.
		std::string file_name( const std::string& file ) {
			const std::string name = file.substr( file.rfind( '/' ) + 1 );

			return name.find_first_not_of( "0123456789" ) == std::string::npos ? "Map " + name : name;
		}

		// what the index knows of a map; its file's name while Steam gave none.
		void tell( workshop_map_t& map, const index_entry_t& known ) {
			if( map.m_item == 0 )
				map.m_item = known.m_item;

			map.m_named     = !known.m_name.empty( );
			map.m_name      = map.m_named ? known.m_name : file_name( map.m_file );
			map.m_author_id = known.m_author_id;
			map.m_author    = known.m_author;
			map.m_picture   = known.m_picture;
			map.m_coop      = known.m_coop;
		}

		// a map's entry, made the first time it is seen; null for a file that isn't a map.
		const index_entry_t* known_entry( index_t& index, const found_map_t& file ) {
			const auto known = index.find( file.m_number );
			if( known != index.end( ) )
				return &known->second;

			// is it for one player or two?
			bool coop{ };
			if( !read_coop( file.m_path, coop ) )
				return nullptr;

			index_entry_t& entry = index[ file.m_number ];
			entry.m_item         = file.m_item;
			entry.m_coop         = coop;

			return &entry;
		}

		bool sorted( const workshop_map_t& left, const workshop_map_t& right ) {
			if( left.m_last_played != right.m_last_played )
				return left.m_last_played > right.m_last_played;

			const std::string one = lowercase( left.m_name );
			const std::string two = lowercase( right.m_name );

			return one != two ? one < two : left.m_number < right.m_number;
		}

		map_t make_row( const workshop_map_t& map ) {
			map_t row;
			row.m_id        = map.m_number;
			row.m_item      = map.m_item;
			row.m_author_id = map.m_author_id;
			row.m_name      = map.m_name;
			row.m_author    = map.m_author;
			row.m_picture   = map.m_picture;
			row.m_file      = map.m_file;
			row.m_size      = map.m_size;
			row.m_coop      = map.m_coop;

			return row;
		}
	}

	LocalMaps::LocalMaps( ) : SelfAdding{ "workshop_maps", stage_t::menus } {
	}

	LocalMaps::~LocalMaps( ) {
		remove( );
	}

	// the client starts before the game's modules, which tell the game's folder.
	void LocalMaps::first_frame( ) {
		if( get< WorkshopScreen >( ).installed( ) )
			connect( Client::game_root( ) + "/portal2", client( ).user_data( ) );
	}

	void LocalMaps::connect( const std::string& game_folder, const std::string& user_data ) {
		remove( );

		m_connected   = true;
		m_game_folder = game_folder;
		m_own_folder  = user_data + "/workshop";
		m_index_file  = m_own_folder + "/index.json";

		std::string text;
		read_own_file( m_index_file, text );
		m_index = read_index( text );
	}

	void LocalMaps::remove( ) {
		stop( );

		// a scan ends at its next map; the index is still written.
		m_cancel = true;
		m_worker.stop( );
		m_cancel = false;

		m_connected = false;
		m_scanning  = false;
		m_found     = false;
		m_scan      = { };
		m_maps.clear( );
		m_index.clear( );
		m_given_out.clear( );
		m_early.clear( );
		m_deletion = deletion_t::none;
		m_told     = false;
		m_again    = false;
		m_revision = 0;
	}

	// -- reading the folders --

	void LocalMaps::refresh( ) {
		if( !m_connected || ( m_scanning && !m_found ) )
			return;

		m_worker.start( );
		m_scanning = m_worker.post( [ this, known = m_index ] { scan( known ); } );
	}

	// on the worker.
	void LocalMaps::scan( index_t known ) {
		scan_t found;
		found.m_index = std::move( known );

		std::set< std::uint64_t > numbers;

		for( const bool ours : { false, true } ) {
			for( const found_map_t& file : find_map_files( ours ? m_own_folder : m_game_folder, m_cancel ) ) {
				if( m_cancel )
					return;

				// the game's own copy is the one kept of a map that is there twice.
				if( !numbers.insert( file.m_number ).second )
					continue;

				const index_entry_t* entry = known_entry( found.m_index, file );
				if( !entry )
					continue;

				workshop_map_t map = make_map( file, ours );
				tell( map, *entry );
				found.m_maps.push_back( std::move( map ) );
			}
		}

		const std::lock_guard lock{ m_mutex };
		m_scan  = std::move( found );
		m_found = true;
	}

	// a scan that runs may have passed the folder that changed already.
	void LocalMaps::scan_again( ) {
		if( m_scanning )
			m_again = true;
		else
			refresh( );
	}

	void LocalMaps::tick( ) {
		const deletion_t deletion = m_deletion.exchange( deletion_t::none );
		if( deletion != deletion_t::none )
			get< WorkshopScreen >( ).tell_deleted( deletion == deletion_t::done );

		if( std::exchange( m_told, false ) )
			changed( );

		if( !m_found )
			return;

		scan_t found;

		{
			const std::lock_guard lock{ m_mutex };
			found   = std::exchange( m_scan, scan_t{ } );
			m_found = false;
		}

		m_scanning = false;
		take( std::move( found ) );
	}

	void LocalMaps::take( scan_t found ) {
		// what Steam told since the scan began is newer than what the scan started with.
		const std::size_t before = m_index.size( );
		m_index.insert( found.m_index.begin( ), found.m_index.end( ) );
		m_unsaved = m_unsaved || m_index.size( ) != before;

		m_maps = std::move( found.m_maps );

		for( workshop_map_t& map : m_maps )
			tell( map, m_index[ map.m_number ] );

		// what Steam told meanwhile.
		++m_revision;

		const bool again = std::exchange( m_again, false );

		for( const map_t& map : again ? m_early : std::exchange( m_early, { } ) )
			learn( map );

		sort( );
		changed( );

		if( again )
			refresh( );
	}

	// -- the page's list --

	bool LocalMaps::ask( const request_t& request ) {
		if( !m_connected )
			return false;

		m_asked = request.m_number;
		sort( );
		refresh( );
		answer( );

		return true;
	}

	void LocalMaps::answer( ) {
		if( m_revision == 0 || m_asked == 0 )
			return;

		answer_t answer;
		answer.m_number = std::exchange( m_asked, 0 );
		answer.m_maps   = rows( );

		get< WorkshopScreen >( ).show_answer( std::move( answer ) );
	}

	std::vector< map_t > LocalMaps::rows( ) const {
		std::vector< map_t > rows;

		for( const workshop_map_t& map : m_maps )
			rows.push_back( make_row( map ) );

		return rows;
	}

	void LocalMaps::sort( ) {
		for( workshop_map_t& map : m_maps )
			map.m_last_played = last_played( map.m_file );

		std::sort( m_maps.begin( ), m_maps.end( ), sorted );
	}

	std::int64_t LocalMaps::last_played( const std::string& file ) const {
		chamber_stats_t stats{ };
		const bool      played = read_stats( store( ), file.c_str( ), stats );

		return played ? stats.m_last_attempt_at : 0;
	}

	void LocalMaps::changed( ) {
		++m_revision;

		if( m_asked != 0 )
			answer( );
		else
			get< WorkshopScreen >( ).update_maps( rows( ) );
	}

	const workshop_map_t* LocalMaps::find( std::uint64_t number ) const noexcept {
		for( const workshop_map_t& map : m_maps ) {
			if( map.m_number == number )
				return &map;
		}

		return nullptr;
	}

	std::string LocalMaps::file( std::uint64_t number ) const {
		const workshop_map_t* map = find( number );
		return map ? map->m_file : std::string{ };
	}

	bool LocalMaps::ours( std::uint64_t number ) const {
		const workshop_map_t* map = find( number );
		return map && map->m_ours;
	}

	std::string LocalMaps::folder( std::uint64_t number ) const {
		const workshop_map_t* map = find( number );
		if( !map )
			return { };

		return ( map->m_ours ? m_own_folder : m_game_folder ) + "/maps/workshop/" + std::to_string( number );
	}

	// -- what the rest of the client asks --

	map_names_t LocalMaps::names( ) const {
		return { component_callback< &LocalMaps::name_of >, &client( ), component_callback< &LocalMaps::author_of > };
	}

	bool LocalMaps::picture( const char* map, image_t& behind ) const {
		return read_picture_behind( Client::game_root( ) + "/portal2", client( ).user_data( ) + "/workshop", map, behind );
	}

	bool LocalMaps::here( const char* map ) const {
		return map_is_here( Client::game_root( ), client( ).user_data( ) + "/workshop", map );
	}

	bool LocalMaps::for_two( const char* map ) const {
		return cm::coop_map( map ) || ( map && coop( map ) );
	}

	// -- deleting --

	bool LocalMaps::delete_map( std::uint64_t number ) {
		if( !ours( number ) || !m_worker.start( ) )
			return false;

		m_worker.post( [ this, folder = m_own_folder, map = file( number ) ] {
			m_deletion = workshop::delete_map( folder, map ) ? deletion_t::done : deletion_t::failed;
		} );
		scan_again( );

		return true;
	}

	// -- the names Steam gives --

	std::string LocalMaps::name_of( const char* map ) const {
		const auto known = m_index.find( map_number( map ) );

		return known != m_index.end( ) ? known->second.m_name : std::string{ };
	}

	std::string LocalMaps::author_of( const char* map ) const {
		const auto known = m_index.find( map_number( map ) );

		return known != m_index.end( ) ? known->second.m_author : std::string{ };
	}

	map_t LocalMaps::about( const char* map ) const {
		const auto known = m_index.find( map_number( map ) );
		map_t      about;

		if( known == m_index.end( ) )
			return about;

		about.m_id        = known->first;
		about.m_item      = known->second.m_item;
		about.m_author_id = known->second.m_author_id;
		about.m_name      = known->second.m_name;
		about.m_author    = known->second.m_author;
		about.m_picture   = known->second.m_picture;
		about.m_coop      = known->second.m_coop;

		return about;
	}

	std::string LocalMaps::file_now( std::uint64_t number ) const {
		const std::string file = map_of_number( m_game_folder, number );

		return file.empty( ) ? map_of_number( m_own_folder, number ) : file;
	}

	bool LocalMaps::coop( const char* map ) const {
		const auto known = m_index.find( map_number( map ) );

		if( known != m_index.end( ) )
			return known->second.m_coop;

		// it started before a scan came to it, so its own file says it.
		bool is_coop{ };

		for( const std::string& folder : { m_game_folder, m_own_folder } ) {
			if( map_number( map ) != 0 && read_coop( folder + "/maps/" + map + ".bsp", is_coop ) )
				return is_coop;
		}

		return false;
	}

	std::vector< std::uint64_t > LocalMaps::take_unnamed( std::size_t most ) {
		std::vector< std::uint64_t > items;

		for( const workshop_map_t& map : m_maps ) {
			if( items.size( ) == most )
				break;

			const bool given = std::find( m_given_out.begin( ), m_given_out.end( ), map.m_item ) != m_given_out.end( );

			if( map.m_named || map.m_item == 0 || given )
				continue;

			items.push_back( map.m_item );
			m_given_out.push_back( map.m_item );
		}

		return items;
	}

	void LocalMaps::give_back( const std::vector< std::uint64_t >& items ) {
		for( const std::uint64_t item : items )
			m_given_out.erase( std::remove( m_given_out.begin( ), m_given_out.end( ), item ), m_given_out.end( ) );
	}

	void LocalMaps::learn( const map_t& map ) {
		// which maps are here isn't known yet.
		if( m_revision == 0 ) {
			m_early.push_back( map );
			return;
		}

		for( workshop_map_t& here : m_maps ) {
			if( here.m_number != map.m_id && ( map.m_item == 0 || here.m_item != map.m_item ) )
				continue;

			index_entry_t&    known = m_index[ here.m_number ];
			const std::string name  = clean_line( map.m_name, "" );

			if( known.m_name == name && known.m_picture == map.m_picture && known.m_author_id == map.m_author_id )
				continue;

			known.m_item      = map.m_item;
			known.m_name      = name;
			known.m_picture   = map.m_picture;
			known.m_author_id = map.m_author_id;

			if( !map.m_author.empty( ) )
				known.m_author = clean_line( map.m_author, "" );

			tell( here, known );
			m_unsaved = true;
			m_told    = true;
		}
	}

	void LocalMaps::learn_author( std::uint64_t author, const std::string& name ) {
		const std::string clean = clean_line( name, "" );

		for( map_t& map : m_early ) {
			if( map.m_author_id == author )
				map.m_author = name;
		}

		for( workshop_map_t& here : m_maps ) {
			if( here.m_author_id != author || here.m_author == clean )
				continue;

			index_entry_t& known = m_index[ here.m_number ];
			known.m_author       = clean;
			tell( here, known );
			m_unsaved = true;
			m_told    = true;
		}
	}

	void LocalMaps::arrived( const map_t& map ) {
		if( !m_connected )
			return;

		// it isn't among the maps yet, so learn( ) takes it once a scan has found it.
		m_early.push_back( map );

		scan_again( );
	}

	// -- the index --

	void LocalMaps::stop( ) {
		m_asked = 0;

		if( std::exchange( m_unsaved, false ) && m_worker.running( ) )
			m_worker.post( [ file = m_index_file, text = write_index( m_index ) ] { save_index( file, text ); } );
	}
}
