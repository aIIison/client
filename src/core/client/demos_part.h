#pragma once

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "callback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "demos/demo_commands.h"
#include "demos/demo_stamps.h"
#include "demos/demo_start.h"
#include "demos/demo_values.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_player.h"
#include "demos/engine_demo_recorder.h"
#include "demos/watched_run.h"

#include <cstddef>
#include <string>
#include <vector>

namespace p2sr {

	// demos: recording them with their verification data, playing and watching them.
	struct DemosPart {
		explicit DemosPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_stamps( );
		void remove_stamps( );
		void install_recording( );
		void install_start( );
		void install_watched_run( );
		void install_watch( );
		void install_playback( );
		void install_screen( );
		void add_commands( );

		// whether the map that runs is one of the run going.
		bool in_run_map( const char* map ) const;

		// demos_play.cpp: play a demo file (an absolute path) with the playback controls showing
		// title: the Demos screen, the CM browser's PB demo and board runs.
		bool play_demo( const char* path, const char* title );
		bool switch_demo( const char* path, const char* title );
		bool local_pb( const char* map, demo_t& pb ) const;
		bool play_local_pb( const char* map );

		// demos_play.cpp: what the watch flow and the playback controls ask of the client.
		boards::PlaybackControls::sources_t playback_sources( );
		void                                return_from_demo( );
		void                                open_chamber_list( cm::chamber_list_t list, const char* map );
		std::size_t                         fullgame_run_demos( boards::list_demo_t* list, std::size_t capacity, std::size_t& current );

		// demos_stamps.cpp: what a demo is stamped with.
		demos::stamps_sources_t    stamp_sources( );
		demos::recorded_settings_t stamp_settings( );
		void                       listen_to_gameplay( );
		void                       listen_to_commands( );

		void stamp_state( demos::stamp_state_t& state ) const;
		void stamp_native_mods( std::vector< demos::stamp_mod_t >& loaded ) const;
		bool stamp_run_save( demos::stamp_run_save_t& save ) const;
		void stamp_run( demos::stamp_run_t& run ) const;
		void stamp_modpacks( std::vector< demos::stamp::modpack_t >& packs ) const;
		void stamp_content_mods( std::vector< demos::stamp::content_mod_t >& content ) const;
		void stamp_content_hud( std::vector< demos::stamp::content_element_t >& elements ) const;
		void stamp_frame( demos::stamp_frame_t& frame );
		void stamp_sight( gameplay_sight_t& sight );
		void stamp_command_sight( const char*& problem, const char*& refusals_problem );
		void command_seen( const seen_command_t& command );
		void stamp_places( std::vector< demos::stamp::place_t >& places );
		void demo_incomplete( );
		void setting_files( const char* setting, std::vector< demos::setting_file_t >& files );

		Client* m_client{ };

		demos::EngineDemoRecorder m_demo_recorder;
		demos::DemoStamps         m_demo_stamps;  // verification data in every demo the client records
		demos::Demos              m_demos;
		std::string               m_demo_folder;  // <user data>/demos

		demos::WatchedRun m_watched_run;  // a challenge mode demo the client plays shows its run on the timer

		// single-player demos the client plays start aligned to their tick pairs;
		// the watched run and the playback controls wait for it.
		demos::EngineStartFix m_demo_start_engine;
		demos::DemoStart      m_demo_start;
		demos::DemoValues     m_demo_values;
		demos::CommandBlock   m_demo_commands;  // what a playing demo's commands may change

		demos::DemosScreen m_demos_screen;  // the Demos screen the menu opens

		// the CM browser's watch flow (its PB demo and board runs come back to
		// it), and the playback controls over any demo.
		boards::DemoWatch        m_cm_watch;
		boards::PlaybackControls m_playback;
	};

	// a callback that calls the demos: demos_callback< &DemosPart::play_demo >.
	template < auto... path >
	inline constexpr auto demos_callback = member_callback< &Client::demos, path... >;

}
