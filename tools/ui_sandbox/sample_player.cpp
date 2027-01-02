#include "sample_player.h"

#include "callback.h"
#include "clock.h"
#include "sample_coop_lobby.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::sandbox {
	namespace {
		// speedrun.com's answer: a run in five categories, two of them in Coop AMC with different partners.
		constexpr const char* sample_bests =
		    R"({"data":[{"place":5,"run":{"category":"jzd33ndn","times":{"primary_t":3353.717},"values":{"9l7x7xzn":"z196dyy1"}}},)"
		    R"({"place":1,"run":{"category":"jzd33ndn","times":{"primary_t":2186.2},"values":{"9l7x7xzn":"p12r4mdl"}}},)"
		    R"({"place":14,"run":{"category":"l9kv40kg","times":{"primary_t":1585.433},"values":{"38dj54e8":"mln3x8nq"}}},)"
		    R"({"place":25,"run":{"category":"l9kv40kg","times":{"primary_t":1634.733},"values":{"38dj54e8":"mln3x8nq"}}},)"
		    R"({"place":4,"run":{"category":"l9kv40kg","times":{"primary_t":1207.36},"values":{"38dj54e8":"81074vpl"}}},)"
		    R"({"place":5,"run":{"category":"prkl4wdn","times":{"primary_t":2097.117},"values":{}}}]})";

		constexpr leaderboard::standing_t sample_standing{ "RunnerName",
		                                                   { 15828.0f, 19 },
		                                                   { 7597.5f, 29 },
		                                                   { 8230.6f, 13 },
		                                                   16,
		                                                   47,
		                                                   108,
		                                                   { 15828.0f, 7597.5f, 8230.6f } };

		avatar_status_t player_avatar( void*, std::uint64_t id, avatar_t& out ) {
			draw_avatar( id, out );
			return avatar_status_t::ready;
		}
	}

	SamplePlayer::SamplePlayer( Ui& ui, Config& config ) : m_ui( ui ), m_config( config ) {
	}

	SamplePlayer::~SamplePlayer( ) {
		m_card.remove( );

		if( m_folder.empty( ) )
			return;

		std::error_code error;
		std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
	}

	bool SamplePlayer::start( const std::string& state ) {
		m_state = state;

		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_player_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path, error );
		m_folder = path.u8string( );

		menu::player_card_sources_t sources{ };
		sources.m_ui        = &m_ui;
		sources.m_config    = &m_config;
		sources.m_events    = &m_events;
		sources.m_context   = this;
		sources.m_user_data = m_folder.c_str( );

		// what is known of the player.
		sources.m_standing         = member_callback< &SamplePlayer::standing >;
		sources.m_standing_pending = member_callback< &SamplePlayer::standing_pending >;
		sources.m_steam_id         = []( void* ) { return std::uint64_t{ 76561190000000007 }; };
		sources.m_avatar           = &player_avatar;
		sources.m_transport        = member_callback< &SamplePlayer::personal_bests >;

		// the clicks.
		sources.m_open_profile  = member_callback< &SamplePlayer::open_profile >;
		sources.m_open_browser  = member_callback< &SamplePlayer::open_browser >;
		sources.m_open_category = member_callback< &SamplePlayer::open_category >;
		sources.m_open_setting  = member_callback< &SamplePlayer::open_setting >;

		if( !m_card.install( sources ) )
			return false;

		// the name they gave in Settings, one that the full game screen's recorded board has.
		if( m_state != "noname" )
			m_config.set_text( m_config.find( speedrun::name_setting ), "interloper" );

		m_card.refresh( unix_time( ) );
		return true;
	}

	void SamplePlayer::frame( float seconds ) {
		game_state_t at_menu{ };
		m_events.dispatch( frame_event_t{ ++m_frame, seconds, &at_menu } );
	}

	// -- what is known of the player --

	const leaderboard::standing_t* SamplePlayer::standing( ) {
		return m_state == "offline" || m_state == "loading" ? nullptr : &sample_standing;
	}

	bool SamplePlayer::standing_pending( ) const {
		return m_state == "loading";
	}

	os::http_response_t SamplePlayer::personal_bests( const os::http_request_t& request ) {
		os::http_response_t response;

		if( m_state == "offline" ) {
			response.m_status = os::http_status_t::network_error;
			return response;
		}

		if( m_state == "unknown" ) {
			response.m_status = os::http_status_t::http_error;
			response.m_code   = 404;
			return response;
		}

		request.m_sink( request.m_sink_context, sample_bests, std::strlen( sample_bests ) );
		response.m_status = os::http_status_t::ok;
		response.m_code   = 200;

		return response;
	}

	// -- the clicks --

	bool SamplePlayer::open_profile( ) {
		m_ui.toast( "Your page on the boards would open now", toast_t::success );
		return true;
	}

	bool SamplePlayer::open_browser( ) {
		m_ui.toast( "The challenge mode browser would open now", toast_t::success );
		return true;
	}

	bool SamplePlayer::open_category( const char* category ) {
		const std::string text = std::string{ "The Full game screen would open the board of " } + category;
		m_ui.toast( text.c_str( ), toast_t::success );

		return true;
	}

	bool SamplePlayer::open_setting( const char* label ) {
		const std::string text = std::string{ "Settings would open at " } + label;
		m_ui.toast( text.c_str( ), toast_t::success );

		return true;
	}
}
