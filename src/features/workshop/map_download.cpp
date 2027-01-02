#include "map_download.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "console.h"
#include "files.h"
#include "local_maps.h"
#include "map_picture.h"
#include "shell.h"
#include "text.h"
#include "user_data.h"
#include "workshop_screen.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::workshop {
	namespace {
		constexpr const char* steam_failed{ "Steam couldn't download this map" };
		constexpr const char* unusable{ "Portal 2 can't open maps in the client's data folder because of its path" };

		// how much the maps may take, in GB.
		constexpr std::int32_t  default_limit{ 5 };
		constexpr std::int32_t  largest_limit{ 100 };
		constexpr std::uint64_t gigabyte{ 1024ull * 1024 * 1024 };

		// a line of the log about how far Steam is, at most this often.
		constexpr float line_seconds{ 1.0f };

		const char* prepare( const finished_file_t& file ) {
			return prepare_download( file.m_folder, file.m_size );
		}
	}

	download_functions_t find_download_functions( ) {
		download_functions_t steam;
		steam.m_storage  = &sdk::SteamRemoteStorage;
		steam.m_fetch    = &sdk::ISteamRemoteStorage::UGCDownload;
		steam.m_progress = &sdk::ISteamRemoteStorage::GetUGCDownloadProgress;
		steam.m_write    = &sdk::ISteamRemoteStorage::UGCDownloadToLocation;
		steam.m_read     = &sdk::ISteamRemoteStorage::UGCRead;
		steam.m_add      = &sdk::SteamAPI_RegisterCallResult;
		steam.m_remove   = &sdk::SteamAPI_UnregisterCallResult;

		return steam;
	}

	MapDownload::MapDownload( ) : SelfAdding{ "workshop_download", stage_t::menus } {
		after< LocalMaps >( );
	}

	MapDownload::~MapDownload( ) {
		remove( );
	}

	void MapDownload::install( ) {
		setting_info_t limit{ };
		limit.m_name        = "workshop_maps_gb";
		limit.m_owner       = "client";
		limit.m_section     = "Workshop";
		limit.m_label       = "Downloaded workshop maps (GB)";
		limit.m_description = "The ones not played for longest go first.";
		limit.m_type        = setting_type_t::integer;
		limit.m_default     = default_limit;
		limit.m_minimum     = 1;
		limit.m_maximum     = largest_limit;
		m_limit             = config( ).add( limit );
		m_folder            = client( ).user_data( ) + "/workshop";

		// a crash or a closed game may have left a part of a map.
		std::error_code error;
		const auto      left = std::filesystem::u8path( m_folder ) / "downloading";

		if( std::filesystem::exists( left, error ) && m_worker.start( ) )
			clear_files( );

		listen< &MapDownload::on_level_start >( );
	}

	void MapDownload::first_frame( ) {
		if( !get< WorkshopScreen >( ).installed( ) )
			return;

		// no map of ours, no search path: a player without one has no lookup more.
		std::error_code error;
		if( std::filesystem::exists( std::filesystem::u8path( m_folder ) / "maps", error ) )
			client( ).require( use_folder( ), "downloaded workshop maps can't be played: the game can't read the client's "
			                                  "data folder" );

		client( ).require( connect( find_download_functions( ) ),
		                   "workshop maps can't be downloaded: Steam's library lacks a function" );
	}

	bool MapDownload::connect( const download_functions_t& steam ) {
		const bool complete = steam.m_storage && steam.m_fetch && steam.m_progress && steam.m_write && steam.m_read;
		m_steam             = { };

		if( !complete || !m_call.connect( steam.m_add, steam.m_remove ) )
			return false;

		m_steam = steam;
		return true;
	}

	void MapDownload::remove( ) {
		hear_frames( false );
		m_call.cancel( );

		// what was posted is still done, but no picture is waited for.
		m_closing = true;
		m_worker.stop( );
		m_closing = false;

		m_step  = step_t::idle;
		m_again = false;
		m_shown = { };
		m_steam = { };
		m_folder.clear( );
	}

	std::uint64_t MapDownload::limit( ) const {
		return static_cast< std::uint64_t >( config( ).integer( m_limit ) ) * gigabyte;
	}

	// its path may be too long, or have letters that the game can't read.
	bool MapDownload::use_folder( ) {
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );

		return game( ).search_paths( ).use_workshop( os::game_path( m_folder ).c_str( ) );
	}

	sdk::ISteamRemoteStorage* MapDownload::storage( ) const {
		return m_steam.m_storage ? ( *m_steam.m_storage )( ) : nullptr;
	}

	void MapDownload::hear_frames( bool wanted ) {
		if( wanted == m_listening )
			return;

		if( wanted ) {
			m_listening = events( ).add_listener< frame_event_t >( member_callback< &MapDownload::on_frame >, this );
			return;
		}

		events( ).remove_listener< frame_event_t >( member_callback< &MapDownload::on_frame >, this );
		m_listening = false;
	}

	// -- what the page asks --

	bool MapDownload::start( const map_t& map ) {
		const bool drops = m_step == step_t::dropping || m_step == step_t::dropped;
		const bool free  = m_step == step_t::idle || ( drops && !m_again );
		if( !free || !map.m_id || map.m_id == sdk::k_UGCHandleInvalid || !storage( ) || !m_worker.start( ) )
			return false;

		// a map the game couldn't open isn't worth the wait.
		if( !use_folder( ) ) {
			m_shown         = { };
			m_shown.m_id    = map.m_id;
			m_shown.m_state = download_t::state_t::failed;
			copy_text( m_shown.m_problem, unusable );

			return true;
		}

		// it can't go on without frames.
		hear_frames( true );
		if( !m_listening )
			return false;

		m_map           = map;
		m_shown         = { };
		m_shown.m_id    = map.m_id;
		m_shown.m_state = download_t::state_t::running;
		m_shown.m_total = map.m_size;
		copy_text( m_shown.m_name, map.m_name );

		// Steam may still write the file of the one before.
		if( drops )
			m_again = true;
		else
			begin( );

		return true;
	}

	void MapDownload::cancel( ) {
		if( m_shown.m_state != download_t::state_t::running )
			return;

		switch( m_step ) {
		case step_t::finishing:
			// it is all but there, and in its place in a moment.
			return;
		case step_t::writing:
			m_step      = step_t::dropping;
			m_drop_left = drop_seconds;
			break;
		case step_t::written:
			m_step = step_t::dropped;
			break;
		case step_t::dropping:
		case step_t::dropped:
			// the next one hadn't begun.
			m_again = false;
			break;
		default:
			m_call.cancel( );
			++m_job;
			m_step = step_t::idle;
			clear_files( );
			hear_frames( false );
			break;
		}

		m_shown = { };
	}

	void MapDownload::on_level_start( const level_start_event_t& event ) {
		played( event.m_map );
	}

	void MapDownload::played( const char* map ) {
		if( !starts_with( map, "workshop/" ) || m_folder.empty( ) || !m_worker.start( ) )
			return;

		m_worker.post( [ folder = m_folder, name = std::string{ map } ] { mark_played( folder, name ); } );
	}

	// -- its steps --

	void MapDownload::on_frame( const frame_event_t& event ) {
		const char* problem{ };

		m_next_look -= event.m_frame_time;
		m_next_line -= event.m_frame_time;

		switch( m_step ) {
		case step_t::preparing:
			if( !take_answer( problem ) )
				break;

			if( problem )
				end( problem );
			else {
				post_picture( );
				fetch( );
			}
			break;
		case step_t::fetching:
			look( );
			break;
		case step_t::fetched:
			if( m_answered_well )
				write( );
			else
				end( steam_failed );
			break;
		case step_t::written:
			if( m_answered_well )
				finish( event.m_state->m_map );
			else
				end( steam_failed );
			break;
		case step_t::finishing:
			if( take_answer( problem ) )
				end( problem );
			break;
		case step_t::dropping:
			// Steam's answer is waited for, but not for ever once another map waits too.
			m_drop_left -= event.m_frame_time;
			if( m_drop_left <= 0.0f && m_again )
				drop( );
			break;
		case step_t::dropped:
			drop( );
			break;
		default:
			break;
		}
	}

	// Steam's answer. what follows waits for the next frame: Steam takes the call off its list only after this.
	void MapDownload::on_answer( const result_t* answer ) {
		m_answered_well = answer && answer->m_eResult == sdk::k_EResultOK;

		switch( m_step ) {
		case step_t::fetching:
			m_step = step_t::fetched;
			if( !m_answered_well )
				break;

			// its size, unless only the item had one, and its file's name.
			char name[ sizeof( answer->m_pchFileName ) ];
			copy_text( name, answer->m_pchFileName );
			m_map.m_file = own_map_name( m_map.m_id, name );
			if( answer->m_nSizeInBytes > 0 )
				m_size = static_cast< std::uint64_t >( answer->m_nSizeInBytes );
			break;
		case step_t::writing:
			m_step = step_t::written;
			break;
		case step_t::dropping:
			m_step = step_t::dropped;
			break;
		default:
			break;
		}
	}

	void MapDownload::begin( ) {
		m_map.m_file.clear( );
		m_size      = static_cast< std::uint64_t >( std::max< std::int64_t >( m_map.m_size, 0 ) );
		m_next_look = 0.0f;
		m_next_line = 0.0f;
		m_step      = step_t::preparing;

		finished_file_t file;
		file.m_folder = m_folder;
		file.m_size   = m_size;
		post( &prepare, std::move( file ) );
	}

	void MapDownload::fetch( ) {
		sdk::ISteamRemoteStorage* const steam = storage( );
		m_step                                = step_t::fetching;

		if( !steam || !m_call.wait( ( *m_steam.m_fetch )( steam, m_map.m_id, 0 ),
		                            member_callback< &MapDownload::on_answer >, this ) )
			end( steam_failed );
	}

	// how far Steam is. it may say nothing until the end.
	void MapDownload::look( ) {
		sdk::ISteamRemoteStorage* const steam = storage( );
		if( m_next_look > 0.0f || !steam )
			return;

		std::int32_t received{ };
		std::int32_t total{ };
		const bool   known = ( *m_steam.m_progress )( steam, m_map.m_id, &received, &total );
		m_next_look        = look_seconds;

		// Steam counts the packed download, so its share is taken of the map's own size.
		if( known && total > 0 ) {
			const std::int64_t size = m_size ? static_cast< std::int64_t >( m_size ) : total;
			m_shown.m_received      = size * std::clamp( received, 0, total ) / total;
			m_shown.m_total         = size;
		}

		if( m_next_line > 0.0f || !console_details( ) )
			return;

		m_next_line = line_seconds;
		console_detail( "[p2sr] workshop download: Steam says %d, %d of %d bytes\n", known ? 1 : 0, received, total );
	}

	void MapDownload::write( ) {
		sdk::ISteamRemoteStorage* const steam = storage( );
		m_part                                = part_file( m_folder, m_map.m_id, ++m_parts );
		m_step                                = step_t::writing;

		if( !steam || !m_call.wait( ( *m_steam.m_write )( steam, m_map.m_id, m_part.c_str( ), 0 ),
		                            member_callback< &MapDownload::on_answer >, this ) ) {
			end( steam_failed );
			return;
		}

		m_shown.m_received = static_cast< std::int64_t >( m_size );
		m_shown.m_total    = m_shown.m_received;
	}

	void MapDownload::finish( const char* playing ) {
		// Steam's own copy isn't needed any more.
		if( sdk::ISteamRemoteStorage* const steam = storage( ) ) {
			char none{ };
			( *m_steam.m_read )( steam, m_map.m_id, &none, 0, 0, sdk::k_EUGCRead_Close );
		}

		finished_file_t file;
		file.m_folder  = m_folder;
		file.m_part    = m_part;
		file.m_map     = m_map.m_file;
		file.m_item    = m_map.m_item;
		file.m_size    = m_size;
		file.m_limit   = limit( );
		file.m_playing = playing;

		m_step = step_t::finishing;
		post( &finish_download, std::move( file ) );
	}

	// a cancelled one's file goes, and the next one may begin.
	void MapDownload::drop( ) {
		m_call.cancel( );
		clear_files( );
		m_step = step_t::idle;

		if( std::exchange( m_again, false ) )
			begin( );
		else
			hear_frames( false );
	}

	void MapDownload::end( const char* problem ) {
		m_step = step_t::idle;
		hear_frames( false );

		if( problem ) {
			clear_files( );
			m_shown.m_state = download_t::state_t::failed;
			copy_text( m_shown.m_problem, problem );

			return;
		}

		m_shown.m_state = download_t::state_t::done;
		copy_text( m_shown.m_file, m_map.m_file );

		get< LocalMaps >( ).arrived( m_map );
	}

	void MapDownload::clear_files( ) {
		m_worker.post( [ folder = m_folder ] { clear_downloads( folder ); } );
	}

	// -- the worker --

	void MapDownload::post( work_fn_t work, finished_file_t file ) {
		m_worker.post( [ this, work, file = std::move( file ), job = ++m_job ] { answer( job, work( file ) ); } );
	}

	// on the worker.
	void MapDownload::answer( std::uint32_t job, const char* problem ) {
		const std::lock_guard lock{ m_mutex };
		m_done_job     = job;
		m_done_problem = problem;
		m_done         = true;
	}

	void MapDownload::post_picture( ) {
		const std::string address = large_picture( m_map.m_picture );

		// its file is named after the item.
		if( address.empty( ) || m_map.m_item == 0 )
			return;

		m_worker.post( [ this, address, file = part_picture( m_folder, m_map.m_id ) ] {
			save_picture( address, file );
		} );
	}

	// on the worker. only what the client can show is kept.
	void MapDownload::save_picture( const std::string& address, const std::string& file ) const {
		const std::string text = Pictures::fetch_file( m_transport, m_transport_context, address, max_picture_size, m_closing );
		const auto*       data = reinterpret_cast< const std::uint8_t* >( text.data( ) );

		image_t picture;
		if( decode_picture( data, text.size( ), max_picture_side, picture ) )
			write_file( file, text );
	}

	// true once the job that is waited for is done. a cancelled one's answer is thrown away.
	bool MapDownload::take_answer( const char*& problem ) {
		if( !m_done )
			return false;

		const std::lock_guard lock{ m_mutex };
		m_done  = false;
		problem = m_done_problem;

		return m_done_job == m_job;
	}
}
