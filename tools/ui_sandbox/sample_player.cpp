#include "sample_player.h"

#include "../../tests/private_member.h"
#include "boards/boards.h"
#include "callback.h"
#include "clock.h"
#include "components.h"
#include "sample_coop_lobby.h"
#include "text.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::tests {
	namespace {
		AvatarCache menu::PlayerCard::* g_avatars{ };
		speedrun::Boards menu::PlayerCard::* g_speedrun{ };

		// what the boards know of the player.
		char ( boards::Boards::*g_profile )[ leaderboard::max_profile ]{ };
		leaderboard::standing_t boards::Boards::* g_standing{ };
		bool boards::Boards::* g_standing_known{ };
		board_request_id_t boards::Boards::* g_standing_request{ };
	}

	template struct private_member_t< g_avatars, &menu::PlayerCard::m_avatars >;
	template struct private_member_t< g_speedrun, &menu::PlayerCard::m_speedrun >;
	template struct private_member_t< g_profile, &boards::Boards::m_profile >;
	template struct private_member_t< g_standing, &boards::Boards::m_standing >;
	template struct private_member_t< g_standing_known, &boards::Boards::m_standing_known >;
	template struct private_member_t< g_standing_request, &boards::Boards::m_standing_request >;
}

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

	SamplePlayer::SamplePlayer( Client& client ) : m_client( client ) {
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

		set_standing( );

		// speedrun.com answers from here. started before the card does it, its answers stay in the folder.
		speedrun::Boards& speedrun = m_card.*tests::g_speedrun;
		speedrun.set_transport( member_callback< &SamplePlayer::personal_bests >, this );

		if( !speedrun.install( m_folder.c_str( ) ) )
			return false;

		m_client.components( ).install( m_card );
		( m_card.*tests::g_avatars ).set_source( &player_avatar, nullptr );

		if( !m_card.works( ) )
			return false;

		// the name they gave in Settings, one that the full game screen's recorded board has.
		Config& config = m_client.config( );
		if( m_state != "noname" )
			config.set_text( config.find( speedrun::name_setting ), "interloper" );

		m_card.refresh( unix_time( ) );
		return true;
	}

	// a screen that sends the client's frames moves the card too; not every one does.
	void SamplePlayer::frame( float seconds ) {
		if( m_card.tick( seconds ) )
			m_card.refresh( unix_time( ) );
	}

	// -- what is known of the player --

	void SamplePlayer::set_standing( ) {
		boards::Boards& boards = m_client.get< boards::Boards >( );
		boards.switch_to( true );
		copy_text( boards.*tests::g_profile, sample_profile );

		// its first answer is out, or never comes.
		if( m_state == "loading" )
			boards.*tests::g_standing_request = 1;

		if( m_state == "offline" || m_state == "loading" )
			return;

		boards.*tests::g_standing       = sample_standing;
		boards.*tests::g_standing_known = true;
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
}
