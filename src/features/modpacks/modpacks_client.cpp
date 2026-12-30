#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "demos/demo_stamps.h"
#include "modpacks.h"
#include "modpacks_page.h"
#include "report.h"
#include "run/instant_restart.h"
#include "run/restart.h"
#include "run/run_mode.h"

// what the modpacks and their list ask of the client.
namespace p2sr::modpacks {

	// they mount through the engine bridge once the engine is up. whether this OS can is known at the first frame.
	void Modpacks::install( ) {
		modpacks_sources_t sources{ };
		sources.m_context = &client( );

		// what they work with.
		sources.m_config    = &config( );
		sources.m_events    = &events( );
		sources.m_user_data = client( ).user_data( ).c_str( );
		sources.m_mounts    = engine_callback< &EngineBridge::asset_mounts >;

		// what follows a change.
		sources.m_changed         = member_callback< &Modpacks::tell_others >;
		sources.m_changed_context = this;

		// a change applied in a map loads the level again: a chamber as the pause menu's Restart does, any
		// other map with its restart command. never on its own while a run's timer goes.
		sources.m_restart   = component_callback< &restart::Restart::request >;
		sources.m_run       = member_callback< &Client::run_command >;
		sources.m_run_going = component_callback< &run_mode::RunMode::timer_running >;

		// the client starts in Run mode, which they are to know before they are switched on.
		follow( );

		if( !install( sources ) )
			fail( "the config refused their setting or no events" );
	}

	// Run mode leaves out a modpack that changes collision.
	void Modpacks::follow( ) {
		set_approved_only( client( ).mode( ) == run_mode_t::run );
	}

	// which ones are mounted is a record of its own (docs/verification.md, 0x29).
	void Modpacks::report( Report& report ) const {
		report.state( "modpacks", state_word( ) );
		report.value( "mounts", static_cast< int >( m_mounted.size( ) ) );

		// what isn't as the player asked yet.
		report.value( "change_waits", m_plan_pending );
		report.value( "waits_for_level_end", m_level_end_waiting );
		report.value( "waits_for_run", m_held );
		report.value( "old_sounds", static_cast< int >( m_sounds_pending.size( ) ) );
	}

	void Modpacks::tell_others( ) {
		get< ModpacksPage >( ).refresh( );

		// the run badge marks a mounted modpack Run mode doesn't allow, whatever mounted it.
		get< run_mode::RunMode >( ).set_unapproved_modpack( unapproved_mounted( ) );

		// a kept level start has the files from before the change, also one that waits for the level's end.
		get< instant_restart::InstantRestart >( ).forget( );

		// a recording writes what is mounted now.
		get< demos::DemoStamps >( ).modpacks_changed( );
	}

	const char* Modpacks::off_reason( ) const {
		if( on( ) )
			return nullptr;

		return works( ) ? "Modpacks are switched off for this client."
		                : "Modpacks aren't available: the client's status lists why.";
	}

	// without them the list says why it is empty.
	void ModpacksPage::install( ) {
		page_sources_t sources{ };
		sources.m_ui         = &ui( );
		sources.m_modpacks   = &get< Modpacks >( );
		sources.m_off_reason = component_callback< &Modpacks::off_reason >;
		sources.m_context    = &client( );

		if( !install( sources ) )
			fail( "the UI refused its data" );
	}

	void ModpacksPage::follow( ) {
		refresh( );
	}
}
