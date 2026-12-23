#include "engine_bridge.h"

#include "console.h"
#include "engine_signatures.h"
#include "interface_factory.h"
#include "savestates/savestates.h"
#include "text.h"
#include "vmt.h"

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

	// the recorder is found the way p2boost finds it: the operand of `mov ecx, [recorder]` in
	// CClientState::Disconnect. SAR may have swapped its vtable for a copy, so the slots are hooked in whatever
	// vtable the recorder has now, after checking the RTTI locator in front of slot 0 still belongs to the engine.
	void EngineBridge::install_demo_recorder( ) {
		const Address disconnect = m_modules.m_engine.find( m_signatures->client_state_disconnect );

		// `mov ecx, [imm32]` (8B 0D) on Windows, `mov eax, [imm32]` (A1) on
		// Linux; either way the operand is the recorder pointer's address.
		const Address operand  = disconnect ? disconnect.add( m_signatures->xref_client_state_disconnect_demo_recorder )
		                                    : Address{ };
		const bool    loads    = operand && ( operand.operand< std::uint16_t >( -2 ) == 0x0d8b ||
                                        operand.operand< std::uint8_t >( -1 ) == 0xa1 );
		auto*         recorder = loads ? operand.to< Address >( ).to< sdk::CDemoRecorder* >( ) : nullptr;

		// a real recorder's vtable has the engine's RTTI in front of it.
		void** methods = vmt_of( recorder );
		if( !methods || !m_modules.m_engine.contains( Address{ methods[ -1 ] } ) ) {
			add_problem( "engine bridge: the demo recorder wasn't found; demo_start and demo_stop are off" );
			return;
		}

		// the originals first: a hook can be called as soon as it is in.
		void** start_slot = recorder->StartRecordingSlot( );
		void** stop_slot  = recorder->StopRecordingSlot( );
		void** state_slot = recorder->SetSignonStateSlot( );
		m_original_start_recording.store( reinterpret_cast< start_recording_fn_t >( *start_slot ),
		                                  std::memory_order_release );
		m_original_stop_recording.store( reinterpret_cast< stop_recording_fn_t >( *stop_slot ),
		                                 std::memory_order_release );
		m_original_set_signon_state.store( reinterpret_cast< set_signon_state_fn_t >( *state_slot ),
		                                   std::memory_order_release );

		// all three or none.
		if( !m_start_recording.install( start_slot, reinterpret_cast< void* >( &StartRecording ) ) ||
		    !m_stop_recording.install( stop_slot, reinterpret_cast< void* >( &StopRecording ) ) ||
		    !m_set_signon_state.install( state_slot, reinterpret_cast< void* >( &SetSignonState ) ) ) {
			m_start_recording.remove( );
			m_stop_recording.remove( );
			m_set_signon_state.remove( );
			add_problem( "engine bridge: the demo recorder couldn't be hooked; demo_start and demo_stop are off" );

			return;
		}

		m_demo_recorder = recorder;
		set_hooked( event_t::demo_start );
		set_hooked( event_t::demo_stop );

		// custom data for the demo stamps; without it demos are
		// recorded unstamped.
		if( !m_demo_recorder_data.install( recorder, m_signatures->demo_recorder_record_custom_data_slot,
		                                   m_interfaces.cvar( ) ) )
			add_problem( "engine bridge: the demo recorder's custom data isn't known on this OS or couldn't be hooked; "
			             "demos aren't stamped" );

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

	bool EngineBridge::allow_writes_to( const char* folder ) {
		if( std::strcmp( folder, m_demo_folder ) == 0 )
			return true;

		if( !file_system( ) )
			return false;

		// one folder at a time: the previous one goes.
		if( m_demo_folder[ 0 ] )
			m_file_system->RemoveSearchPath( m_demo_folder, demo_path_id );

		m_file_system->AddSearchPath( folder, demo_path_id, true );
		copy_text( m_demo_folder, folder );

		return true;
	}

	sdk::IFileSystem* EngineBridge::file_system( ) {
		if( !m_file_system && m_signatures && !m_hooks_removed ) {
			const Module module{ m_signatures->file_system_module };
			m_file_system = module ? sdk::InterfaceFactory{ module }.get< sdk::IFileSystem >( ) : nullptr;
		}

		return m_file_system;
	}

	AssetMounts* EngineBridge::asset_mounts( ) {
		const bool can_install = m_signatures && m_game_thread_ready && !m_hooks_removed;
		if( can_install && !m_asset_mounts.installed( ) )
			m_asset_mounts.install( file_system( ), m_material_system, m_interfaces.cvar( ), m_modules.m_engine,
			                        *m_signatures );

		return m_asset_mounts.installed( ) ? &m_asset_mounts : nullptr;
	}

	bool EngineBridge::asset_mounts_supported( ) const noexcept {
		return m_signatures && m_signatures->file_system_module && AssetMounts::supported( *m_signatures );
	}

	bool EngineBridge::save_redirect_supported( ) const noexcept {
		return m_signatures && m_signatures->file_system_module && m_signatures->file_system_open_ex_slot;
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
		m_file_system->AddSearchPath( run_saves, run_save_path_id, true );
		copy_text( m_run_save_folder, run_saves );

		if( !m_save_redirect.install( m_file_system, *m_signatures, run_saves ) ) {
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

	// a savestate load put the engine's recorder back: what follows the recording goes back with it.
	void EngineBridge::follow_recording( const demo_recording_t& saved ) {
		if( !m_demo_recorder || m_hooks_removed )
			return;

		copy_text( m_demo_name, saved.m_recording.m_name );
		m_demo_waiting = saved.m_waiting;

		if( m_demo_recorder_data.savestate_loaded( saved.m_recording ) )
			return;

		// stopped since the savestate, and so it stays. past our hook: its stop was told already.
		m_demo_waiting = false;
		if( m_demo_recorder->IsRecording( ) )
			m_original_stop_recording.load( std::memory_order_acquire )( m_demo_recorder );
	}

	bool EngineBridge::play_demo( const char* path ) {
		char command[ 600 ];

		if( !m_demo_recorder || m_hooks_removed || !play_demo_command( path, command, sizeof( command ) ) )
			return false;

		if( m_demo_recorder->IsRecording( ) )
			return false;

		return run_command( command );
	}

	int P2SR_THISCALL_HOOK EngineBridge::StartRecording( sdk::CDemoRecorder* self P2SR_EDX, const char* name,
	                                                     bool continuously ) {
		const int     result = m_original_start_recording.load( std::memory_order_acquire )( self, name, continuously );
		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_hooks_removed || self != bridge->m_demo_recorder )
			return result;

		// the recorder refuses some starts (during playback, for one). one that starts in a
		// level records nothing until the full update it asks for arrives, a few ticks later:
		// demo_start fires then (SetSignonState), with the tick the demo counts from.
		if( self->IsRecording( ) ) {
			copy_text( bridge->m_demo_name, name );
			bridge->m_demo_waiting = true;
			bridge->m_demo_recorder_data.started( name );
		}

		return result;
	}

	void P2SR_THISCALL_HOOK EngineBridge::SetSignonState( sdk::CDemoRecorder* self P2SR_EDX, int state ) {
		savestates::file_closing( );
		m_original_set_signon_state.load( std::memory_order_acquire )( self, state );

		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_hooks_removed || self != bridge->m_demo_recorder )
			return;

		bridge->m_demo_recorder_data.signon_state( state, self->IsRecording( ) );

		// the full update a recording waited for: its first tick.
		if( state == sdk::signon_state_full && bridge->m_demo_waiting && self->IsRecording( ) ) {
			bridge->m_demo_waiting = false;
			bridge->m_events->dispatch( demo_start_event_t{ bridge->m_demo_name, bridge->recording_first_tick( ) } );
		}
	}

	void P2SR_THISCALL_HOOK EngineBridge::StopRecording( sdk::CDemoRecorder* self P2SR_EDX ) {
		EngineBridge* bridge = m_instance;
		bool          was_recording{ };
		int           ticks{ };

		if( bridge && !bridge->m_hooks_removed && self == bridge->m_demo_recorder ) {
			// the engine calls this on every disconnect, recording or not.
			was_recording = self->IsRecording( );
			if( was_recording )
				ticks = self->GetRecordingTick( );

			// a recording stopped before its first tick still had a start.
			if( was_recording && bridge->m_demo_waiting )
				bridge->m_events->dispatch( demo_start_event_t{ bridge->m_demo_name, bridge->current_tick( ) } );

			bridge->m_demo_waiting = false;
		}

		// the file is closed now: nothing more goes into it.
		savestates::file_closing( );
		m_original_stop_recording.load( std::memory_order_acquire )( self );

		if( bridge && self == bridge->m_demo_recorder )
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
