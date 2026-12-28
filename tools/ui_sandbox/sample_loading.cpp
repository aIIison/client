#include "sample_loading.h"

#include "callback.h"
#include "display_format.h"
#include "files.h"
#include "game_state.h"
#include "sandbox_common.h"
#include "workshop/map_picture.h"

namespace p2sr::sandbox {
	namespace {
		// the engine's last progress stage, and how long each one shows here.
		constexpr std::int32_t last_stage{ 26 };
		constexpr double       stage_seconds{ 0.5 };

		// a fullgame run's time: 1:02:43.52 at 60 ticks a second.
		bool run_time( void*, char* text, std::size_t size ) {
			display::format_time( 225812, text, size );
			return true;
		}

		// the sandbox has no session: the button just goes.
		void leave_nothing( void* ) {
		}
	}

	SampleLoading::SampleLoading( Ui& ui ) : m_ui( ui ) {
	}

	bool SampleLoading::start( const std::string& badge, bool fullgame, bool hung, const std::string& picture ) {
		// a fullgame load shows the run's time.
		loading::LoadingScreen::sources_t sources{ };
		sources.m_ui      = &m_ui;
		sources.m_events  = &m_events;
		sources.m_context = this;
		sources.m_leave   = &leave_nothing;

		// only a coop load hangs.
		m_hung = hung;
		if( m_hung )
			m_level = "mp_coop_doors";

		if( fullgame )
			sources.m_run_time = &run_time;

		// a workshop map has a name and a picture of its own.
		if( !picture.empty( ) ) {
			m_picture         = picture;
			m_level           = "workshop/3100000000/1737396944";
			sources.m_names   = { member_callback< &SampleLoading::map_name >, this,
			                      member_callback< &SampleLoading::map_author > };
			sources.m_picture = member_callback< &SampleLoading::read_picture >;
		}

		if( !m_screen.install( sources ) )
			return false;

		// show the badge and the load under way, part of it done.
		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );
		m_stage = 9;

		if( !m_screen.begin( m_level, true ) )
			return false;

		m_screen.progress( m_stage );

		if( m_hung )
			stand_still( );

		return true;
	}

	void SampleLoading::stand_still( ) {
		game_state_t state{ };
		state.m_loading = true;

		while( !m_screen.can_leave( ) )
			m_events.dispatch( frame_event_t{ 0, 0.1f, &state } );
	}

	std::string SampleLoading::map_name( const char* ) {
		return "Laser Relay Yard";
	}

	std::string SampleLoading::map_author( const char* ) {
		return "Chell";
	}

	bool SampleLoading::read_picture( const char*, image_t& behind ) {
		std::string file;
		image_t     picture;

		if( !read_file( m_picture, file ) ||
		    !decode_picture( reinterpret_cast< const std::uint8_t* >( file.data( ) ), file.size( ), max_image_side, picture ) )
			return false;

		behind = workshop::picture_behind( picture );
		return true;
	}

	bool SampleLoading::start_boot( const std::string& stage ) {
		loading::BootScreen::sources_t sources{ };
		sources.m_ui     = &m_ui;
		sources.m_events = &m_events;

		if( !m_boot.install( sources ) )
			return false;

		m_boot.stage( stage.c_str( ) );

		return true;
	}

	bool SampleLoading::start_switching( bool instant ) {
		return m_switching.install( m_ui, m_events ) &&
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
