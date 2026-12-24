#include "sample_menu.h"

#include "callback.h"
#include "clock.h"
#include "sample_coop_lobby.h"
#include "sandbox_common.h"
#include "text.h"
#include "ticks.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <thread>

namespace p2sr::sandbox {
	namespace {
		attempt_t attempt( const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t started_at ) {
			attempt_t out{ };
			copy_text( out.m_map, map );
			std::snprintf( out.m_category, sizeof( out.m_category ), "cm" );
			out.m_result     = result;
			out.m_ticks      = ticks;
			out.m_started_at = started_at;

			return out;
		}

		// speedrun.com's answer: a run in five categories, two of them in Coop AMC with different partners.
		constexpr const char* sample_bests =
		    R"({"data":[{"place":5,"run":{"category":"jzd33ndn","times":{"primary_t":3353.717},"values":{"9l7x7xzn":"z196dyy1"}}},)"
		    R"({"place":1,"run":{"category":"jzd33ndn","times":{"primary_t":2186.2},"values":{"9l7x7xzn":"p12r4mdl"}}},)"
		    R"({"place":14,"run":{"category":"l9kv40kg","times":{"primary_t":1585.433},"values":{"38dj54e8":"mln3x8nq"}}},)"
		    R"({"place":25,"run":{"category":"l9kv40kg","times":{"primary_t":1634.733},"values":{"38dj54e8":"mln3x8nq"}}},)"
		    R"({"place":4,"run":{"category":"l9kv40kg","times":{"primary_t":1207.36},"values":{"38dj54e8":"81074vpl"}}},)"
		    R"({"place":5,"run":{"category":"prkl4wdn","times":{"primary_t":2097.117},"values":{}}}]})";

		constexpr leaderboard::standing_t sample_standing{
		    "RunnerName", { 15828.0f, 19 }, { 7597.5f, 29 }, { 8230.6f, 13 }, 16, 47, 108 };

		avatar_status_t player_avatar( void*, std::uint64_t id, avatar_t& out ) {
			draw_avatar( id, out );
			return avatar_status_t::ready;
		}
	}

	// a chamber played until a new PB of pb ticks: resets part of the way
	// in, finishes slower than the old PB, then the PB at until. the
	// attempts are spread evenly from from; returns how many there were.
	std::uint32_t SampleMenu::grind( const char* map, std::int32_t pb, std::int32_t resets, std::int32_t slower,
	                                 std::int64_t from, std::int64_t until ) {
		const std::int32_t count = resets + slower + 1;
		const std::int32_t step  = count / ( slower + 1 );

		// the PB is the last one.
		for( std::int32_t index = 0; index < count; ++index ) {
			const std::int64_t at = from + ( until - from ) * index / ( count - 1 );

			if( index == count - 1 ) {
				m_store.record_attempt( attempt( map, attempt_result_t::finished, pb, at ), nullptr, 0 );
				break;
			}

			// every few attempts a finish; the rest end somewhere in the run.
			const bool         finish = ( index + 1 ) % step == 0 && ( index + 1 ) / step <= slower;
			const double       share  = 0.25 + 0.7 * ( index * 0.618034 - std::floor( index * 0.618034 ) );
			const std::int32_t ticks = finish ? pb + 60 + 9 * ( index % 7 ) : static_cast< std::int32_t >( pb * share );
			m_store.record_attempt(
			    attempt( map, finish ? attempt_result_t::finished : attempt_result_t::reset, ticks, at ), nullptr, 0 );
		}

		return static_cast< std::uint32_t >( count );
	}

	SampleMenu::SampleMenu( Ui& ui, Config& config, settings::SettingsScreen& settings )
	    : m_ui( ui ), m_config( config ), m_settings( settings ) {
	}

	SampleMenu::~SampleMenu( ) {
		m_menu.remove( );
		m_store.close( );

		if( !m_folder.empty( ) ) {
			// a store in a temp folder of its own.
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleMenu::start( const std::string& badge, bool invite, int import_offer ) {
		if( !open_store( ) )
			return false;

		fill_store( );
		m_badge = badge;

		if( invite )
			sample_invite( m_invite );

		if( !install_menu( ) )
			return false;

		show_status( );
		set_mode( sample_mode( badge ) );

		// what the game will do: a CM map loads (remembered for Continue),
		// then the player goes back to the menu.
		m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
		game_state_t at_menu{ };
		m_events.dispatch( frame_event_t{ 1, 0.0f, &at_menu } );

		if( import_offer )
			offer_imports( import_offer == 1 );

		return m_menu.showing( );
	}

	// a store in a temp folder of its own.
	bool SampleMenu::open_store( ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path, error );
		m_folder = path.u8string( );

		return m_store.open( m_folder.c_str( ) );
	}

	void SampleMenu::fill_store( ) {
		// two days ago: the first PBs of Secret Panel, Smooth Jazz and Portal Carousel. then this session, an hour and
		// 20 minutes long: each of the three ground until a new PB (1 h 10 min, 48 min and 2 min ago), about 70
		// minutes of play in all.
		const std::int64_t now      = unix_time( );
		const std::int64_t two_days = now - 2 * 86400;
		record_finish( "sp_a1_intro7", 880, two_days );
		record_finish( "sp_a1_intro4", 1371, two_days + 600 );
		record_finish( "sp_a1_intro2", 1548, two_days + 1200 );

		m_store.begin_session( now - 4800 );
		std::uint32_t session_attempts{ };
		session_attempts += grind( "sp_a1_intro7", 852, 60, 6, now - 4800, now - 4200 );
		session_attempts += grind( "sp_a1_intro4", 1359, 70, 8, now - 4150, now - 2900 );
		session_attempts += grind( "sp_a1_intro2", 1527, 140, 12, now - 2850, now - 150 );

		// the store's writes land on its worker; its cache shows them once
		// it caught up (reopening would end the session).
		const auto      deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		session_stats_t session{ };

		while( std::chrono::steady_clock::now( ) < deadline &&
		       ( !m_store.session( session ) || session.m_attempts < session_attempts ) )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
	}

	void SampleMenu::record_finish( const char* map, std::int32_t ticks, std::int64_t at ) {
		m_store.record_attempt( attempt( map, attempt_result_t::finished, ticks, at ), nullptr, 0 );
	}

	// the menu over that store.
	bool SampleMenu::install_menu( ) {
		// what the menu reads and what its presses do.
		menu::MenuScreen::sources_t sources{ };
		sources.m_ui                     = &m_ui;
		sources.m_store                  = &m_store;
		sources.m_config                 = &m_config;
		sources.m_events                 = &m_events;
		sources.m_actions.m_resume       = member_callback< &SampleMenu::resume >;
		sources.m_actions.m_open         = member_callback< &SampleMenu::open >;
		sources.m_actions.m_set_mode     = member_callback< &SampleMenu::set_mode >;
		sources.m_actions.m_quit         = member_callback< &SampleMenu::quit >;
		sources.m_actions.m_world_record = &world_record;
		sources.m_actions.m_context      = this;
		sources.m_actions.m_open_chamber = member_callback< &SampleMenu::open_chamber >;
		sources.m_actions.m_open_setting = member_callback< &SampleMenu::open_setting >;
		sources.m_invite_card            = &m_invite;
		sources.m_card                   = player_card( );

		// then install it.
		return m_menu.install( sources );
	}

	menu::player_card_sources_t SampleMenu::player_card( ) {
		menu::player_card_sources_t sources{ };
		sources.m_context          = this;
		sources.m_user_data        = m_folder.c_str( );
		sources.m_standing         = member_callback< &SampleMenu::standing >;
		sources.m_standing_pending = member_callback< &SampleMenu::standing_pending >;
		sources.m_steam_id         = []( void* ) { return std::uint64_t{ 76561190000000007 }; };
		sources.m_avatar           = &player_avatar;
		sources.m_open_category    = member_callback< &SampleMenu::open_category >;
		sources.m_open_setting     = member_callback< &SampleMenu::open_setting >;
		sources.m_transport        = member_callback< &SampleMenu::personal_bests >;

		// the name they gave in Settings.
		if( m_player != "noname" )
			m_config.set_text( m_config.find( menu::PlayerCard::name_setting ), "RunnerName" );

		return sources;
	}

	const leaderboard::standing_t* SampleMenu::standing( ) {
		return m_player == "offline" || m_player == "loading" ? nullptr : &sample_standing;
	}

	bool SampleMenu::standing_pending( ) const {
		return m_player == "loading";
	}

	os::http_response_t SampleMenu::personal_bests( const os::http_request_t& request ) {
		os::http_response_t response;

		if( m_player == "offline" ) {
			response.m_status = os::http_status_t::network_error;
			return response;
		}

		if( m_player == "unknown" ) {
			response.m_status = os::http_status_t::http_error;
			response.m_code   = 404;
			return response;
		}

		request.m_sink( request.m_sink_context, sample_bests, std::strlen( sample_bests ) );
		response.m_status = os::http_status_t::ok;
		response.m_code   = 200;

		return response;
	}

	// the client's status items: each is a Settings row's label.
	void SampleMenu::show_status( ) {
		const char* status[]{ "Auto demos", "Split triggers" };
		const bool  on[]{ true, false };
		m_menu.set_status( status, on, 2 );
	}

	void SampleMenu::offer_imports( bool sar ) {
		menu::import_offer_t offer;
		offer.m_sar              = sar;
		offer.m_context          = this;
		offer.m_import_sar       = member_callback< &SampleMenu::import_sar >;
		offer.m_import_livesplit = member_callback< &SampleMenu::import_livesplit >;
		m_menu.offer_imports( offer );
	}

	void SampleMenu::import_sar( ) {
		m_ui.toast( "The SAR setup import's review would open now", toast_t::success );
	}

	void SampleMenu::import_livesplit( ) {
		m_ui.toast( "The system's file picker would open now", toast_t::success );
	}

	void SampleMenu::frame( float seconds ) {
		game_state_t at_menu{ };
		m_events.dispatch( frame_event_t{ ++m_frame, seconds, &at_menu } );
	}

	bool SampleMenu::say( const char* format, const char* name ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), format, name );
		m_ui.toast( text, toast_t::success );

		return true;
	}

	bool SampleMenu::resume( const char* map ) {
		return say( "The game would load %s now", map );
	}

	bool SampleMenu::open_chamber( const char* map ) {
		return say( "The challenge mode browser would open at %s", map );
	}

	bool SampleMenu::open_setting( const char* label ) {
		return say( "Settings would open at %s", label );
	}

	bool SampleMenu::open_category( const char* category ) {
		return say( "The Fullgame screen would open the board of %s", category );
	}

	bool SampleMenu::open( const char* screen ) {
		if( std::strcmp( screen, "settings" ) != 0 )
			return false;

		// the menu stays open behind it, as in the game.
		return m_settings.open( );
	}

	// the client's set_mode switches, fires mode_changed and hands out the
	// badge; so does this.
	void SampleMenu::set_mode( run_mode_t mode ) {
		const run_mode_t before = m_mode;
		m_mode                  = mode;
		m_events.dispatch( mode_changed_event_t{ mode, before } );
		m_menu.set_badge( sample_badge( m_badge, mode ) );
	}

	// Portal Carousel's WR on the public boards (2026-12), 23.63.
	bool SampleMenu::world_record( void*, const char* map, std::int32_t& ticks ) {
		if( std::strcmp( map, "sp_a1_intro2" ) != 0 )
			return false;

		ticks = ticks_from_centiseconds( 2363, default_interval_per_tick );

		return true;
	}

	void SampleMenu::quit( ) {
		m_ui.toast( "The game would quit now", toast_t::warning );
	}
}
