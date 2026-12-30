#pragma once

#include "component.h"
#include "config.h"
#include "events.h"
#include "job_queue.h"
#include "own_files.h"
#include "steam/steam_ugc.h"
#include "steam_call.h"
#include "workshop_maps.h"
#include "workshop_pictures.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace p2sr::workshop {
	// Steam's functions a download needs; tests pass their own.
	struct download_functions_t {
		decltype( &sdk::SteamRemoteStorage ) m_storage{ };  // null without Steam

		decltype( &sdk::ISteamRemoteStorage::UGCDownload )            m_fetch{ };
		decltype( &sdk::ISteamRemoteStorage::GetUGCDownloadProgress ) m_progress{ };
		decltype( &sdk::ISteamRemoteStorage::UGCDownloadToLocation )  m_write{ };
		decltype( &sdk::ISteamRemoteStorage::UGCRead )                m_read{ };

		SteamCall< sdk::RemoteStorageDownloadUGCResult_t >::register_fn_t m_add{ };
		SteamCall< sdk::RemoteStorageDownloadUGCResult_t >::register_fn_t m_remove{ };
	};

	download_functions_t find_download_functions( );

	// fetches one map the player picked into the client's own folder. Steam downloads it into its own first, which tells
	// how far it is, and then writes its copy to ours: the game's memory never holds it. a worker does the rest, the map's
	// picture too. nothing runs per frame while nothing downloads. game thread only.
	class MapDownload : public SelfAdding< MapDownload, Component > {
	public:
		// how often Steam is asked how far it is.
		static constexpr float look_seconds{ 0.25f };

		// how long another download waits for a cancelled one that Steam still writes.
		static constexpr float drop_seconds{ 20.0f };

		struct sources_t {
			Events*     m_events{ };
			std::string m_folder;  // the client's own workshop folder

			// whether the game can open maps in that folder; asked before each download.
			bool ( *m_usable )( void* context ){ };

			// the size limit in bytes, for all maps together.
			std::uint64_t ( *m_limit )( void* context ){ };

			// a map arrived: map.m_file is what the game starts.
			void ( *m_arrived )( void* context, const map_t& map ){ };
			void* m_context{ };
		};

		MapDownload( );
		~MapDownload( ) override;

		void install( ) override;
		void first_frame( ) override;
		void remove( ) override;

		// what an earlier session left half done is deleted.
		void install( const sources_t& sources );

		// false when a function is missing: then nothing downloads.
		bool connect( const download_functions_t& steam );

		// for the maps' pictures; tests replace it. null: os::http_get.
		void set_picture_transport( Pictures::transport_fn_t transport, void* context ) noexcept {
			m_transport         = transport;
			m_transport_context = context;
		}

		// -- what the page asks (page_sources_t) --

		// false while another one runs, and without Steam.
		bool start( const map_t& map );

		// Steam can't be stopped: it may still finish a copy of its own. nothing of it stays in our folder.
		void cancel( );

		// the one that runs, or the last that ended.
		void read( download_t& download ) const {
			download = m_shown;
		}

		// a level starts or started: the map's place in the size limit is new.
		void played( const char* map );

	private:
		enum class step_t : std::uint8_t {
			idle,
			preparing,  // the worker makes room
			fetching,   // Steam downloads
			fetched,
			writing,  // Steam writes its copy to our folder
			written,
			finishing,  // the worker checks it and puts it in its place
			dropping,   // cancelled while Steam wrote: the file goes once Steam is done
			dropped
		};

		using result_t = sdk::RemoteStorageDownloadUGCResult_t;

		void on_frame( const frame_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_answer( const result_t* answer );
		void hear_frames( bool wanted );

		void begin( );
		void fetch( );
		void write( );
		void finish( const char* playing );
		void drop( );
		void look( );
		void end( const char* problem );
		void clear_files( );

		// the worker's jobs. each leaves its answer for the frame that waits for it.
		using work_fn_t = const char* (*)( const finished_file_t& file );

		void post( work_fn_t work, finished_file_t file );
		void answer( std::uint32_t job, const char* problem );
		bool take_answer( const char*& problem );

		// the map's picture, which the finished map takes along. nobody waits for its answer.
		void post_picture( );
		void save_picture( const std::string& address, const std::string& file ) const;

		sdk::ISteamRemoteStorage* storage( ) const;

		// what the client gives it (map_download_client.cpp): the size limit, a row in Settings, and the folder.
		std::uint64_t limit( ) const;
		bool          use_folder( );

		setting_id_t             m_limit{ invalid_setting };
		sources_t                m_sources;
		download_functions_t     m_steam;
		SteamCall< result_t >    m_call;
		Pictures::transport_fn_t m_transport{ };
		void*                    m_transport_context{ };
		bool                     m_listening{ };

		// the map, and where its download is.
		map_t         m_map;
		download_t    m_shown{ };
		step_t        m_step{ step_t::idle };
		bool          m_again{ };  // another map waits for the drop to end
		bool          m_answered_well{ };
		std::uint64_t m_size{ };   // what Steam says it has
		std::string   m_part;      // the file Steam writes
		std::uint32_t m_parts{ };  // how many it was told to write
		float         m_next_look{ };
		float         m_next_line{ };
		float         m_drop_left{ };

		// the number of the job that is waited for, and what the last one said.
		JobQueue         m_worker;
		std::uint32_t    m_job{ };
		std::atomic_bool m_closing{ };  // a picture on its way stops
		std::atomic_bool m_done{ };
		std::mutex       m_mutex;
		std::uint32_t    m_done_job{ };
		const char*      m_done_problem{ };
	};
}
