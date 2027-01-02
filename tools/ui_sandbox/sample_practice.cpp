#include "sample_practice.h"

#include "../../tests/private_member.h"
#include "boards/boards.h"
#include "callback.h"
#include "clock.h"
#include "components.h"
#include "files.h"
#include "leaderboard.h"
#include "partner_session/partner_session.h"
#include "partner_sets/partner_sets.h"
#include "recorded_partner/recorded_partner.h"
#include "run/instant_restart.h"
#include "sandbox_common.h"
#include "takeover/takeover.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iterator>
#include <system_error>
#include <thread>
#include <utility>

namespace p2sr::tests {
	namespace {
		using takeover::ChamberRun;
		using takeover::Takeover;

		// only a start gives the client its folder, and only a demo the takeover its run. the full run is the shipped one.
		std::string Client::* g_user_data{ };
		ChamberRun* Takeover::* g_run_ahead{ };
		std::uint32_t Takeover::* g_revision{ };
		takeover::loaded_run_t ChamberRun::* g_loaded_run{ };
		const char* ChamberRun::* g_run_problem{ };
		ghost::demo_state_t ChamberRun::* g_run_demo{ };
		partner_sets::list_t partner_sets::PartnerSets::* g_sets_list{ };
	}

	template struct private_member_t< g_user_data, &Client::m_user_data >;
	template struct private_member_t< g_run_ahead, &Takeover::m_ahead >;
	template struct private_member_t< g_revision, &Takeover::m_shown_revision >;
	template struct private_member_t< g_loaded_run, &ChamberRun::m_run >;
	template struct private_member_t< g_run_problem, &ChamberRun::m_problem >;
	template struct private_member_t< g_run_demo, &ChamberRun::m_demo_state >;
	template struct private_member_t< g_sets_list, &partner_sets::PartnerSets::m_list >;
}

namespace p2sr::sandbox {
	namespace {
		// the record's demos: blue's and orange's in the boards' cache, and one that has to be downloaded.
		constexpr std::int64_t cached_demos[]{ 1, 2 };
		constexpr std::int64_t missing_demo{ 3 };

		// a made-up state: the one the words start with.
		bool is( const std::string& words, const char* state ) {
			return words.rfind( state, 0 ) == 0;
		}

		// the boards' network: no answer, or one that never comes, for the pictures of a download and of a wait.
		os::http_response_t no_network( void*, const os::http_request_t& ) {
			return { };
		}

		os::http_response_t slow_network( void*, const os::http_request_t& request ) {
			while( !request.m_cancel->load( ) )
				std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );

			return { };
		}

		// -- a made-up run on Fizzler Intro --

		constexpr std::int32_t run_ticks{ 782 };  // 13.03

		// how fast its runner is so many seconds into it, in units a second: they speed up by jumping, stop for the
		// cube, and fly through the portals.
		float speed_at( float seconds ) noexcept {
			constexpr std::pair< float, float > speeds[]{ { 0.0f, 0.0f }, { 0.6f, 175.0f }, { 2.1f, 290.0f }, { 2.2f, 240.0f }, { 4.8f, 340.0f }, { 4.9f, 90.0f }, { 5.6f, 210.0f }, { 7.2f, 300.0f }, { 7.3f, 20.0f }, { 7.9f, 15.0f }, { 8.4f, 185.0f }, { 9.6f, 420.0f }, { 11.6f, 455.0f }, { 11.7f, 260.0f }, { 13.1f, 380.0f } };

			// between the two around it.
			const auto  later = [ seconds ]( const auto& one ) { return one.first > seconds; };
			const auto  to    = std::find_if( std::begin( speeds ) + 1, std::end( speeds ) - 1, later );
			const auto  from  = to - 1;
			const float part  = ( seconds - from->first ) / ( to->first - from->first );

			return from->second + ( to->second - from->second ) * part + 8.0f * std::sin( seconds * 9.0f );
		}

		takeover::run_point_t run_point( std::int32_t ticks, const char* name ) {
			takeover::run_point_t point{ };
			point.m_tick  = ticks;
			point.m_ticks = ticks;
			copy_text( point.m_name, name );

			return point;
		}

		takeover::run_timeline_t sample_run( ) {
			recorded_partner::replay_demo_t demo{ };
			float                           x{ };

			for( std::int32_t tick = 0; tick <= run_ticks; ++tick ) {
				demos::demo_moment_t moment{ };
				moment.m_tick     = tick;
				moment.m_velocity = { std::max( speed_at( static_cast< float >( tick ) / ticks_per_second ), 0.0f ), 0.0f, 0.0f };
				moment.m_position = { x, 0.0f, 0.0f };
				demo.m_moments.push_back( moment );
				x += moment.m_velocity.m_x / ticks_per_second;
			}

			demos::demo_usercmd_t last{ };
			last.m_tick = run_ticks;
			demo.m_commands.push_back( last );

			return takeover::read_timeline( demo, run_ticks,
			                                { run_point( 126, "Blue portal" ), run_point( 291, "Fizzler door opens" ),
			                                  run_point( 439, "Cube" ), run_point( 697, "Exit door opens" ) } );
		}
	}

	SamplePractice::SamplePractice( Client& client, tests::FakeGame& game )
	    : m_client( client ), m_game( game ), m_screen( client.get< practice::PracticeScreen >( ) ) {
	}

	SamplePractice::~SamplePractice( ) {
		m_screen.remove( );
		m_client.components( ).remove( stage_t::start, stage_t::display );

		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SamplePractice::start( const std::string& badge, const std::string& partner, const std::string& takeover ) {
		m_map = partner.empty( ) ? "sp_a2_fizzler_intro" : "mp_coop_doors";

		if( !make_folder( ) || !install( partner.empty( ) ? takeover : partner ) )
			return false;

		// it opens where the last practice map was. a takeover needs challenge mode; --probe practice
		// "toggle_challenge()" shows the full run's partner.
		Config& config = m_client.config( );
		config.set_text( config.find( practice::PracticeScreen::last_map_setting ), m_map );
		config.set_toggle( config.find( practice::TakeoverCard::start_setting ), !takeover.empty( ) );

		const bool orange = partner.find( "orange" ) != std::string::npos;
		m_client.get< recorded_partner::RecordedPartner >( ).set_player_robot( orange ? robot_t::orange : robot_t::blue );

		m_screen.set_enabled( true );
		m_screen.set_challenge( !partner.empty( ) || !takeover.empty( ) );
		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );

		if( !m_screen.open( ) )
			return false;

		if( is( takeover, "ready" ) )
			put_takeover( );

		return true;
	}

	bool SamplePractice::make_folder( ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      name  = "p2sr_ui_sandbox_practice_" + std::to_string( stamp );
		m_folder              = ( std::filesystem::temp_directory_path( error ) / name ).u8string( );

		m_client.*tests::g_user_data = m_folder;

		const auto cache = std::filesystem::u8path( m_folder ) / "cache" / "demos";
		std::filesystem::create_directories( cache, error );

		for( std::uint32_t robot = 0; robot < 2; ++robot ) {
			const std::string file = ( cache / ( "board_" + std::to_string( cached_demos[ robot ] ) + ".dem" ) ).u8string( );

			if( !write_file( file, tests::robot_demo( robot, 100, m_map ) ) )
				return false;
		}

		return true;
	}

	// what the cards ask, with the record's and the full run's demos in that state.
	bool SamplePractice::install( const std::string& state ) {
		Leaderboard& leaderboard = m_client.get< Leaderboard >( );
		const bool   waits       = is( state, "downloading" ) || is( state, "unknown" );
		leaderboard.set_transport( waits ? &slow_network : &no_network, nullptr );

		Component* const parts[]{
		    &leaderboard,
		    &m_client.get< boards::Boards >( ),
		    &m_client.get< recorded_partner::RecordedPartner >( ),
		    &m_client.get< partner_session::PartnerSession >( ),
		    &m_client.get< takeover::Takeover >( ),
		};

		for( Component* const part : parts ) {
			m_client.components( ).install( *part );

			if( !part->works( ) )
				return false;
		}

		// each goes by its row, as in the client.
		m_client.apply_enabled_state( );

		put_record( state );
		put_full_run( state );

		// as instant restarts add it.
		m_client.config( ).add( { instant_restart::lead_setting, "client", "Practice", "Wait after a restart", "",
		                          setting_type_t::decimal, 3.0, 0.0, 15.0, nullptr } );

		// without the main menu, which it needs in the client.
		m_screen.install( );

		return m_screen.installed( );
	}

	// the map's world record on the public boards (2026-12), as the sandbox's Board tab has it.
	void SamplePractice::put_record( const std::string& state ) {
		if( is( state, "unknown" ) )
			return;

		leaderboard::board_entry_t record{ };
		record.m_rank         = 1;
		record.m_runner_count = 1;
		record.m_score        = 1303;
		copy_text( record.m_runners[ 0 ].m_name, "Luke" );

		if( cm::coop_map( m_map ) ) {
			record.m_runner_count = 2;
			record.m_roles        = true;
			record.m_score        = 623;
			copy_text( record.m_runners[ 1 ].m_name, "RealCreative" );
		}

		// the run taken over doesn't come from a demo (put_takeover), so nothing may ask for one.
		const bool ready = is( state, "ready" );
		const bool none  = is( state, "no_demo" ) || ( ready && !cm::coop_map( m_map ) );

		for( std::size_t robot = 0; robot < 2 && !none; ++robot )
			record.m_runners[ robot ].m_demo_id = ready ? cached_demos[ robot ] : missing_demo;

		m_client.get< boards::Boards >( ).set_board( m_map, { record }, board_status_t::ok,
		                                             leaderboard::source_t::new_boards, unix_time( ) );
	}

	// "unknown" is a player who has none of its demos yet.
	void SamplePractice::put_full_run( const std::string& state ) {
		partner_sets::PartnerSets& sets = m_client.get< partner_sets::PartnerSets >( );

		m_full_run.m_stalled     = is( state, "downloading" ) ? "mp_coop_race_2" : "";
		sets.*tests::g_sets_list = m_full_run.list( m_folder, is( state, "ready" ) ? 0 : 6 );
		sets.set_transport( member_callback< &tests::full_run_demos_t::get >, &m_full_run );
		m_client.components( ).install( sets );

		if( is( state, "failed" ) )
			m_full_run.m_web.clear( );

		if( !is( state, "downloading" ) && !is( state, "failed" ) )
			return;

		// what is on the disk is looked at first.
		while( sets.state( ).m_phase == partner_sets::phase_t::checking )
			std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );

		sets.download( );
	}

	// the run the takeover has looked ahead for.
	void SamplePractice::put_takeover( ) {
		takeover::Takeover&   takeover = m_client.get< takeover::Takeover >( );
		takeover::ChamberRun& run      = *( takeover.*tests::g_run_ahead );

		( run.*tests::g_loaded_run ).m_timeline = sample_run( );
		run.*tests::g_run_problem               = nullptr;
		run.*tests::g_run_demo                  = ghost::demo_state_t::ready;
		++( takeover.*tests::g_revision );
	}

	void SamplePractice::frame( ) {
		m_client.events( ).dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_game.m_state } );

		for( const std::string& line : m_game.m_commands )
			say( m_client.ui( ), "The game would run %s now", line.c_str( ) );

		m_game.m_commands.clear( );
	}
}
