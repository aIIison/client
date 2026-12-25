#include "engine_bridge.h"

#include "console.h"
#include "engine/client_state.h"
#include "engine/demo.h"
#include "game_modules.h"
#include "interface_factory.h"
#include "rtti.h"
#include "savestates/savestates.h"
#include "text.h"

#include <cstring>

// the engine's demo recorder and its file system: recording and playing demos,
// and the folders demos, run saves and modpacks come from.

namespace p2sr {
	namespace {
		// the search path id of the folder demos are recorded into.
		constexpr const char* demo_path_id{ "P2SR_DEMOS" };

		// and of the folder run saves are kept in.
		constexpr const char* run_save_path_id{ "P2SR_SAVES" };
	}

	// SAR may have given the recorder a copy of its method table with functions of its own, so the hooks go into
	// whatever table it has now, on top of what is there.
	void EngineBridge::install_demo_recorder( ) {
		sdk::CDemoRecorder* const* const found    = &sdk::demorecorder;
		sdk::CDemoRecorder* const        recorder = found ? *found : nullptr;
		if( !rtti::made_by( m_modules.m_engine, recorder ) ) {
			add_problem( "engine bridge: the demo recorder wasn't found; demo_start and demo_stop are off" );
			return;
		}

		// all three or none.
		if( !m_StartRecording.install_on_top_in_object< &StartRecording >( &recorder->StartRecording ) ||
		    !m_StopRecording.install_on_top_in_object< &StopRecording >( &recorder->StopRecording ) ||
		    !m_SetSignonState.install_on_top_in_object< &SetSignonState >( &recorder->SetSignonState ) ) {
			m_StartRecording.remove( );
			m_StopRecording.remove( );
			m_SetSignonState.remove( );
			add_problem( "engine bridge: the demo recorder couldn't be hooked; demo_start and demo_stop are off" );

			return;
		}

		m_demo_recorder = recorder;
		set_hooked( event_t::demo_start );
		set_hooked( event_t::demo_stop );

		// whether a recording's file really opened.
		m_knows_open_file = static_cast< bool >( &sdk::CDemoFile::IsOpen );

		if( !m_knows_open_file )
			add_problem( "engine bridge: CDemoFile::IsOpen wasn't found; a recording without a file shows as one" );

		// custom data for the demo stamps; without it demos are recorded unstamped.
		if( !m_demo_recorder_data.install( recorder, m_interfaces.cvar( ) ) )
			add_problem( "engine bridge: the demo recorder's custom data couldn't be hooked; demos aren't stamped" );

		// a relative demo name is recorded into the game folder.
		else if( m_engine_client )
			m_demo_recorder_data.set_game_directory( m_engine_client->GetGameDirectory( ) );
	}

	bool EngineBridge::start_recording( const char* path ) {
		if( !path || !path[ 0 ] )
			return false;

		sdk::IBaseClientDLL* base_client = m_interfaces.base_client( );
		if( !m_demo_recorder || m_hooks_removed || !base_client )
			return false;

		// the checks and calls of the engine's DemoRecord, in its order
		// (docs/re/engine_events.md). the start goes through the hooked slot,
		// so demo_start fires as for any recording.
		if( m_demo_recorder->IsRecording( ) || ( m_engine_client && m_engine_client->IsPlayingDemo( ) ) )
			return false;

		// the folder the demo goes to has to be a search path first.
		const std::string folder = folder_of( path );
		if( folder.empty( ) || folder.size( ) >= sizeof( m_demo_folder ) || !allow_writes_to( folder.c_str( ) ) )
			return false;

		// the client may refuse, and says why.
		char refusal[ 260 ]{ };

		if( !base_client->CanRecordDemo( refusal, sizeof( refusal ) ) ) {
			console_print( "[p2sr] demos: %s\n", refusal );
			return false;
		}

		base_client->OnDemoRecordStart( path );
		m_demo_recorder->StartRecording( path, false );

		return m_demo_recorder->IsRecording( );
	}

	// the recorder says nothing when its file can't be opened: it goes on without one, and tries again at every full
	// update.
	bool EngineBridge::recording_without_file( ) const noexcept {
		return m_knows_open_file && m_demo_recorder->IsRecording( ) &&
		       !sdk::CDemoFile::IsOpen( m_demo_recorder->GetDemoFile( ) );
	}

	void EngineBridge::recording_failed( ) {
		const std::string path = m_demo_recorder_data.file_path( );
		console_print( "[p2sr] demos: %s couldn't be opened, so nothing is recorded\n", path.c_str( ) );
		m_demo_recorder_data.failed( );
		m_demo_opened = false;

		// one that has files of earlier levels ends like any other.
		if( !m_demo_waiting ) {
			stop_recording( );
			return;
		}

		// one that has none never started: past our hook, which would tell of a start and a stop.
		m_demo_waiting = false;
		m_StopRecording.original( m_demo_recorder );
	}

	bool EngineBridge::allow_writes_to( const char* folder ) {
		if( std::strcmp( folder, m_demo_folder ) == 0 )
			return true;

		if( !file_system( ) )
			return false;

		// one folder at a time: the previous one goes.
		if( m_demo_folder[ 0 ] )
			m_file_system->RemoveSearchPath( m_demo_folder, demo_path_id );

		// at the tail: the game's own files are found first.
		m_file_system->AddSearchPath( folder, demo_path_id, sdk::PATH_ADD_TO_TAIL );
		copy_text( m_demo_folder, folder );

		return true;
	}

	sdk::IFileSystem* EngineBridge::file_system( ) {
		if( !m_file_system && !m_hooks_removed ) {
			const Module module{ sdk::module_files::file_system };
			m_file_system = module ? sdk::InterfaceFactory{ module }.get< sdk::IFileSystem >( ) : nullptr;
		}

		return m_file_system;
	}

	AssetMounts* EngineBridge::asset_mounts( ) {
		const bool can_install = m_game_thread_ready && !m_hooks_removed;
		if( can_install && !m_asset_mounts.installed( ) )
			m_asset_mounts.install( file_system( ), m_material_system, m_interfaces.cvar( ) );

		return m_asset_mounts.installed( ) ? &m_asset_mounts : nullptr;
	}

	bool EngineBridge::redirect_saves( const char* run_saves ) {
		if( m_save_redirect.installed( ) )
			return true;

		const bool fits = run_saves && run_saves[ 0 ] && std::strlen( run_saves ) < sizeof( m_run_save_folder );
		if( !fits || !file_system( ) ) {
			add_problem( "engine bridge: the file system wasn't found; run saves are off" );
			return false;
		}

		// the file system writes only under a search path (docs/re/engine_events.md).
		m_file_system->AddSearchPath( run_saves, run_save_path_id, sdk::PATH_ADD_TO_TAIL );
		copy_text( m_run_save_folder, run_saves );

		if( !m_save_redirect.install( m_file_system, run_saves ) ) {
			remove_save_search_paths( );
			add_problem( "engine bridge: the file system's open, size, exists, rename, remove or write couldn't be "
			             "hooked; run saves are off" );

			return false;
		}

		return true;
	}

	void EngineBridge::remove_demo_search_path( ) {
		if( m_file_system && m_demo_folder[ 0 ] )
			m_file_system->RemoveSearchPath( m_demo_folder, demo_path_id );

		m_demo_folder[ 0 ] = '\0';
	}

	void EngineBridge::remove_save_search_paths( ) {
		if( m_file_system && m_run_save_folder[ 0 ] )
			m_file_system->RemoveSearchPath( m_run_save_folder, run_save_path_id );

		m_run_save_folder[ 0 ] = '\0';
	}

	void EngineBridge::stop_recording( ) {
		if( !m_demo_recorder || m_hooks_removed )
			return;

		if( m_demo_recorder->IsRecording( ) )
			m_demo_recorder->StopRecording( );
	}

	bool EngineBridge::recording( ) const noexcept {
		return m_engine_client && !m_hooks_removed && m_engine_client->IsRecordingDemo( );
	}

	// a savestate load put the engine's recorder back: what follows the recording goes back with it.
	void EngineBridge::follow_recording( const demo_recording_t& saved ) {
		if( !m_demo_recorder || m_hooks_removed )
			return;

		// the game's search paths came back too, maybe from before it had the demos' folder.
		copy_text( m_demo_folder, saved.m_folder );

		copy_text( m_demo_name, saved.m_recording.m_name );
		m_demo_waiting = saved.m_waiting;

		if( m_demo_recorder_data.savestate_loaded( saved.m_recording ) )
			return;

		// stopped since the savestate, and so it stays. past our hook: its stop was told already.
		m_demo_waiting = false;
		if( m_demo_recorder->IsRecording( ) )
			m_StopRecording.original( m_demo_recorder );
	}

	bool EngineBridge::play_demo( const char* path ) {
		char command[ 600 ];

		if( !m_demo_recorder || m_hooks_removed || !play_demo_command( path, command, sizeof( command ) ) )
			return false;

		if( m_demo_recorder->IsRecording( ) )
			return false;

		return run_command( command );
	}

	int EngineBridge::StartRecording( sdk::CDemoRecorder* recorder, const char* name, bool continuously ) {
		const int     result = m_StartRecording.original( recorder, name, continuously );
		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_hooks_removed || recorder != bridge->m_demo_recorder )
			return result;

		// the recorder refuses some starts (during playback, for one). one that starts in a
		// level records nothing until the full update it asks for arrives, a few ticks later:
		// demo_start fires then (SetSignonState), with the tick the demo counts from.
		if( recorder->IsRecording( ) ) {
			copy_text( bridge->m_demo_name, name );
			bridge->m_demo_waiting = true;
			bridge->m_demo_recorder_data.started( name );
		}

		return result;
	}

	void EngineBridge::SetSignonState( sdk::CDemoRecorder* recorder, int state ) {
		savestates::file_closing( );
		m_SetSignonState.original( recorder, state );

		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_hooks_removed || recorder != bridge->m_demo_recorder )
			return;

		// the full update opens the recording's file.
		if( state == sdk::SIGNONSTATE_FULL && bridge->recording_without_file( ) ) {
			bridge->recording_failed( );
			return;
		}

		bridge->m_demo_recorder_data.signon_state( state, recorder->IsRecording( ) );

		// the full update a recording waited for: its first tick.
		if( state == sdk::SIGNONSTATE_FULL && bridge->m_demo_waiting && recorder->IsRecording( ) ) {
			bridge->m_demo_waiting = false;
			bridge->m_demo_opened  = true;
			bridge->m_events->dispatch( demo_start_event_t{ bridge->m_demo_name, bridge->recording_first_tick( ) } );
		}
	}

	void EngineBridge::StopRecording( sdk::CDemoRecorder* recorder ) {
		EngineBridge* bridge = m_instance;
		bool          was_recording{ };
		int           ticks{ };

		if( bridge && !bridge->m_hooks_removed && recorder == bridge->m_demo_recorder ) {
			// the engine calls this on every disconnect, recording or not.
			was_recording = recorder->IsRecording( );
			if( was_recording )
				ticks = recorder->GetRecordingTick( );

			// a recording stopped before its first tick still had a start.
			if( was_recording && bridge->m_demo_waiting )
				bridge->m_events->dispatch( demo_start_event_t{ bridge->m_demo_name, bridge->current_tick( ) } );

			bridge->m_demo_waiting = false;
		}

		// the file is closed now: nothing more goes into it.
		savestates::file_closing( );
		m_StopRecording.original( recorder );

		if( bridge && recorder == bridge->m_demo_recorder )
			bridge->m_demo_recorder_data.stopped( );

		if( was_recording && m_instance == bridge )
			bridge->m_events->dispatch( demo_stop_event_t{ bridge->m_demo_name, ticks } );
	}

	// the game tick the running recording's first tick is: the recorder
	// counts the client's ticks from the full update it began with, so the
	// client's tick less the recording's is that tick (docs/re/engine_events.md).
	std::int32_t EngineBridge::recording_first_tick( ) const noexcept {
		const std::int32_t client = m_client_globals && *m_client_globals ? ( *m_client_globals )->tickcount
		                                                                  : current_tick( );

		return client - m_demo_recorder->GetRecordingTick( );
	}
}
