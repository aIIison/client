#include "sample_loading.h"

#include "components.h"
#include "events.h"
#include "files.h"
#include "fullgame/fullgame.h"
#include "game_state.h"
#include "load_hooks.h"
#include "sandbox_common.h"
#include "ui_backend.h"
#include "workshop/local_maps.h"
#include "workshop/map_index.h"

#include "../../tests/private_member.h"

#include <chrono>
#include <filesystem>
#include <system_error>

namespace p2sr {
	namespace {
		// where the client keeps its files. only a start sets it, and the one here never starts.
		std::string Client::* g_user_data{ };
	}

	template struct tests::private_member_t< g_user_data, &Client::m_user_data >;
}

namespace p2sr::sandbox {
	namespace {
		// the engine's last progress stage, and how long each one shows here.
		constexpr std::int32_t last_stage{ 26 };
		constexpr double       stage_seconds{ 0.5 };

		// a fullgame run's time: 1:02:43.53 at 60 ticks a second.
		constexpr std::int32_t run_ticks{ 225812 };

		constexpr std::uint64_t workshop_number{ 3100000000 };
		constexpr const char*   workshop_level{ "workshop/3100000000/1737396944" };
	}

	SampleLoading::~SampleLoading( ) {
		m_client.components( ).remove( stage_t::start, stage_t::display );

		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleLoading::install( std::initializer_list< Component* > components ) {
		bool all = true;

		for( Component* const component : components ) {
			m_client.components( ).install( *component );
			all = all && component->works( );
		}

		m_client.features( ) = default_features( );
		m_client.apply_enabled_state( );

		return all;
	}

	bool SampleLoading::start( const std::string& badge, bool fullgame, bool hung, const std::string& picture ) {
		if( !install( { &m_client.get< LoadHooks >( ), &m_screen } ) )
			return false;

		// only a coop load hangs.
		m_hung = hung;
		if( m_hung )
			m_level = "mp_coop_doors";

		// a fullgame load shows the run's time.
		if( fullgame ) {
			auto& run = m_client.get< fullgame::Timer >( );
			if( !install( { &run } ) || !run.follow_start( "sp", 0 ) || !run.follow_split( "Portal Gun", run_ticks ) )
				return false;
		}

		// a workshop map has a name and a picture of its own.
		if( !picture.empty( ) )
			add_workshop_map( picture );

		// show the badge and the load under way, part of it done. the bar moves with the presents.
		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );
		UiBackend::instance( ).trace_presents( loading::LoadingScreen::screen_id );
		m_stage = 9;

		if( !m_screen.begin( m_level, true ) )
			return false;

		m_screen.progress( m_stage );

		if( m_hung )
			stand_still( );

		return true;
	}

	void SampleLoading::add_workshop_map( const std::string& picture ) {
		namespace fs = std::filesystem;

		// the picture as the client keeps one.
		std::error_code error;
		const auto      stamp  = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const fs::path  folder = fs::temp_directory_path( error ) / ( "p2sr_ui_sandbox_loading_" + std::to_string( stamp ) );
		const fs::path  map    = folder / "workshop/maps/workshop" / std::to_string( workshop_number );
		fs::create_directories( map, error );
		fs::copy_file( fs::u8path( picture ), map / "thumb1.jpg", error );

		// its name and author.
		workshop::index_t known;
		known[ workshop_number ].m_name   = "Laser Relay Yard";
		known[ workshop_number ].m_author = "Chell";
		write_file( ( folder / "workshop/index.json" ).u8string( ), workshop::write_index( known ) );

		m_level               = workshop_level;
		m_folder              = folder.u8string( );
		m_client.*g_user_data = m_folder;
		m_client.get< workshop::LocalMaps >( ).connect( "", m_folder );
	}

	void SampleLoading::stand_still( ) {
		game_state_t state{ };
		state.m_loading = true;

		while( !m_screen.can_leave( ) )
			m_client.events( ).dispatch( frame_event_t{ 0, 0.1f, &state } );
	}

	bool SampleLoading::start_boot( const std::string& stage ) {
		UiBackend::instance( ).trace_presents( loading::BootScreen::screen_id );

		if( !install( { &m_boot } ) || !m_boot.open( nullptr ) )
			return false;

		m_boot.stage( stage.c_str( ) );

		return true;
	}

	bool SampleLoading::start_switching( bool instant ) {
		return install( { &m_switching } ) &&
		       m_switching.open( instant ? "Enabling instant savestates for practice\xE2\x80\xA6"
		                                 : "Disabling instant savestates for runs\xE2\x80\xA6" );
	}

	void SampleLoading::tick( double seconds ) {
		// the boot screen's bar eases on with every stage, here every frame.
		if( m_boot.showing( ) ) {
			m_boot.stage( nullptr );
			return;
		}

		// on to the next stage once this one has shown long enough.
		if( m_last_stage < 0.0 )
			m_last_stage = seconds;

		if( !m_screen.showing( ) )
			return;

		if( !m_hung && seconds - m_last_stage >= stage_seconds ) {
			m_last_stage = seconds;
			if( ++m_stage > last_stage ) {
				m_stage = 0;
				m_screen.begin( m_level, true );
			}
		}

		// The game calls back between stages too, letting the bar ease towards the next one.
		m_screen.progress( m_stage );
	}
}
