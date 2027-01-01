#include "sample_coop_lobby.h"

#include "callback.h"
#include "render/ui_image.h"
#include "sandbox_common.h"
#include "screen_input.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::sandbox {
	namespace {
		// at 60 fps: the friend joins after two seconds, is ready a second
		// and a half later, and a closed lobby opens again after a second.
		constexpr int join_frames  = 120;
		constexpr int ready_frames = 210;

		// a reset pass's map takes a second and a half to load for both.
		constexpr int pass_frames = 90;

		// enough friends to scroll, one name too long for its row, and
		// names in scripts the theme's font may not have.
		constexpr std::size_t friend_count = 20;

		const lobby_friend_t friends[ friend_count ]{
		    { 76561190000000001ull, "Atlas", true },
		    { 76561190000000002ull, "P-body", true },
		    { 76561190000000006ull, "GLaDOS", true },
		    { 76561190000000003ull, "Wheatley", false },
		    { 76561190000000004ull, "Cave Johnson", false },
		    { 76561190000000005ull, "Caroline", false },
		    { 76561190000000007ull, "Chell", false },
		    { 76561190000000008ull, "Doug Rattmann", false },
		    { 76561190000000009ull, "Space Core, who really wants to go to space right now", false },
		    { 76561190000000010ull, "Fact Core", false },
		    { 76561190000000011ull, "Adventure Core", false },
		    { 76561190000000012ull, "Turret", false },
		    { 76561190000000013ull, "Oracle Turret", false },
		    { 76561190000000014ull, "Defective Turret", false },
		    { 76561190000000015ull, "Announcer", false },
		    { 76561190000000016ull, "\xd0\x9c\xd0\xb8\xd1\x88\xd0\xb0", false },
		    { 76561190000000017ull, "\xe3\x83\x9d\xe3\x83\xbc\xe3\x82\xbf\xe3\x83\xab", false },
		    { 76561190000000018ull, "Gr\xc3\xbc\xc3\x9f\x65", false },
		    { 76561190000000019ull, "Weighted Cube", false },
		    { 76561190000000020ull, "Companion Cube", false },
		};

		constexpr const char*   workshop_name{ "workshop/913549347290553590/be_coop_triple_laser" };
		constexpr std::uint64_t workshop_number{ 913549347290553590ull };
		constexpr std::int64_t  workshop_size{ 3880000 };

		const lobby_invite_t invite{ 76561190000000003ull, 109775241234567890ull, "Wheatley" };

		bool invite_friend( void*, std::uint64_t ) {
			return true;
		}

		std::size_t list_friends( void*, lobby_friend_t* out, std::size_t capacity ) {
			std::size_t count = 0;

			for( ; count < capacity && count < friend_count; ++count )
				out[ count ] = friends[ count ];

			return count;
		}

		bool accept_reset( void*, std::uint32_t ) {
			return true;
		}
	}

	// a made-up picture: a figure on a colour of its own, as Steam's
	// default avatars look.
	void draw_avatar( std::uint64_t id, avatar_t& out ) {
		constexpr std::int32_t side = 32;

		// a colour of the friend's own, from their id.
		const std::uint32_t seed  = static_cast< std::uint32_t >( id * 2654435761u );
		const int           red   = 60 + static_cast< int >( seed % 140 );
		const int           green = 60 + static_cast< int >( ( seed >> 8 ) % 140 );
		const int           blue  = 60 + static_cast< int >( ( seed >> 16 ) % 140 );
		out.m_width               = side;
		out.m_height              = side;

		// a head and a body circle, shaded on the plain colour.
		for( std::int32_t y = 0; y < side; ++y ) {
			// pixel by pixel.
			for( std::int32_t x = 0; x < side; ++x ) {
				const std::int32_t head   = ( x - 16 ) * ( x - 16 ) + ( y - 12 ) * ( y - 12 );
				const std::int32_t body   = ( x - 16 ) * ( x - 16 ) + ( y - 34 ) * ( y - 34 );
				const bool         figure = head < 36 || body < 144;
				std::uint8_t*      pixel  = out.m_rgba + ( y * side + x ) * 4;
				const int          shade  = figure ? 70 : -( y / 2 );
				pixel[ 0 ]                = static_cast< std::uint8_t >( std::clamp( red + shade, 0, 255 ) );
				pixel[ 1 ]                = static_cast< std::uint8_t >( std::clamp( green + shade, 0, 255 ) );
				pixel[ 2 ]                = static_cast< std::uint8_t >( std::clamp( blue + shade, 0, 255 ) );
				pixel[ 3 ]                = 255;
			}
		}
	}

	SampleCoopLobby::SampleCoopLobby( Ui& ui ) : m_ui( ui ) {
	}

	SampleCoopLobby::~SampleCoopLobby( ) {
		m_screen.remove( );
	}

	void SampleCoopLobby::say( const char* text ) {
		m_ui.toast( text, toast_t::success );
	}

	void SampleCoopLobby::host( const char* map, lobby_mode_t mode ) {
		if( m_lobby.m_role == lobby_role_t::none ) {
			m_lobby         = { };
			m_lobby.m_role  = lobby_role_t::host;
			m_lobby.m_lobby = 109775241234567001ull;
			m_frames        = 0;
		}

		m_lobby.m_phase = lobby_phase_t::lobby;
		copy_text( m_lobby.m_map, map );
		copy_text( m_lobby.m_mode, mode == lobby_mode_t::campaign ? "coop" : "coop_challenge" );

		if( mode == lobby_mode_t::workshop )
			copy_text( m_lobby.m_mode, "coop_community" );
	}

	bool SampleCoopLobby::start( const std::string& screen ) {
		const coop_lobby::coop_lobby_actions_t actions = make_actions( );

		m_screen.switch_to( true );
		if( !m_screen.install( { &m_ui, &m_events, &m_state, actions, &m_config } ) )
			return false;

		m_screen.workshop( ).set_transport( member_callback< &SampleCoopLobby::paint_picture >, this );

		return open_at( screen );
	}

	// each action changes the made-up lobby and says what the game would do.
	coop_lobby::coop_lobby_actions_t SampleCoopLobby::make_actions( ) {
		// everything the screen can press, answered by the made-up lobby.
		coop_lobby::coop_lobby_actions_t actions{ };
		actions.m_context         = this;
		actions.m_state           = member_callback< &SampleCoopLobby::lobby_state >;
		actions.m_host            = member_callback< &SampleCoopLobby::press_host >;
		actions.m_start           = member_callback< &SampleCoopLobby::press_start >;
		actions.m_leave           = member_callback< &SampleCoopLobby::press_leave >;
		actions.m_join            = member_callback< &SampleCoopLobby::press_join >;
		actions.m_invite_overlay  = member_callback< &SampleCoopLobby::press_invite_overlay >;
		actions.m_invite          = &invite_friend;
		actions.m_friends         = &list_friends;
		actions.m_avatar          = member_callback< &SampleCoopLobby::friend_avatar >;
		actions.m_invites         = member_callback< &SampleCoopLobby::list_invites >;
		actions.m_set_mode        = member_callback< &SampleCoopLobby::set_mode >;
		actions.m_command         = member_callback< &SampleCoopLobby::run_command >;
		actions.m_leave_map       = member_callback< &SampleCoopLobby::leave_map >;
		actions.m_partner         = member_callback< &SampleCoopLobby::partner >;
		actions.m_send_reset      = &accept_reset;
		actions.m_reset_confirmed = &accept_reset;
		actions.m_own_run         = []( void* ) {
            return coop_lobby::lobby_run_t{ "mp_coop_race_2", "mp_coop_start", "Cooperative: All Main Courses" };
		};
		actions.m_workshop = workshop_actions( );

		return actions;
	}

	coop_lobby::workshop_actions_t SampleCoopLobby::workshop_actions( ) {
		coop_lobby::workshop_actions_t actions{ };
		actions.m_context       = this;
		actions.m_usable        = []( void* ) { return true; };
		actions.m_file          = member_callback< &SampleCoopLobby::workshop_file >;
		actions.m_known         = member_callback< &SampleCoopLobby::workshop_map >;
		actions.m_ask           = []( void*, std::uint64_t ) {};
		actions.m_answer        = []( void* context, float ) { return &static_cast< const SampleCoopLobby* >( context )->m_item; };
		actions.m_download      = member_callback< &SampleCoopLobby::download >;
		actions.m_cancel        = member_callback< &SampleCoopLobby::cancel_download >;
		actions.m_read_download = member_callback< &SampleCoopLobby::read_download >;
		actions.m_offer         = []( void*, const workshop_ids_t& ) { return true; };
		actions.m_send_progress = []( void*, std::int32_t ) { return true; };
		actions.m_send_ready    = []( void* ) { return true; };
		actions.m_solo          = member_callback< &SampleCoopLobby::play_solo >;

		return actions;
	}

	bool SampleCoopLobby::play_solo( const char* ) {
		say( "The map would start in split screen now" );
		return true;
	}

	workshop::map_t SampleCoopLobby::workshop_map( const char* ) const {
		workshop::map_t map;
		map.m_id      = workshop_number;
		map.m_item    = 156180;
		map.m_name    = "Triple Laser";
		map.m_author  = "Wheatley";
		map.m_picture = "https://images.steamusercontent.com/ugc/1/";
		map.m_size    = workshop_size;

		return map;
	}

	// a guest gets it with the press.
	std::string SampleCoopLobby::workshop_file( std::uint64_t ) const {
		const bool here = m_lobby.m_role != lobby_role_t::guest || m_download.m_state == workshop::download_t::state_t::done;

		return here ? workshop_name : "";
	}

	bool SampleCoopLobby::download( const workshop::map_t& map ) {
		m_download         = { };
		m_download.m_id    = map.m_id;
		m_download.m_state = workshop::download_t::state_t::running;
		m_download.m_total = workshop_size;

		return true;
	}

	void SampleCoopLobby::cancel_download( ) {
		m_download = { };
	}

	void SampleCoopLobby::read_download( workshop::download_t& download ) const {
		download = m_download;
	}

	// a floor under a wall, lighter to the right.
	os::http_response_t SampleCoopLobby::paint_picture( const os::http_request_t& request ) {
		constexpr std::int32_t width{ sample_picture_width };
		constexpr std::int32_t height{ sample_picture_height };

		std::vector< std::uint8_t > pixels( static_cast< std::size_t >( width * height * 4 ), 255 );

		for( std::int32_t at = 0; at < width * height; ++at ) {
			const std::int32_t light = ( at / width > height * 2 / 3 ? 40 : 80 ) + at % width * 60 / width;

			for( std::int32_t channel = 0; channel < 3; ++channel )
				pixels[ static_cast< std::size_t >( at * 4 + channel ) ] = static_cast< std::uint8_t >( light );
		}

		const std::string file = encode_png( pixels.data( ), width, height, static_cast< std::size_t >( width ) * 4 );
		request.m_sink( request.m_sink_context, file.data( ), file.size( ) );

		os::http_response_t response{ };
		response.m_status = os::http_status_t::ok;

		return response;
	}

	const lobby_state_t* SampleCoopLobby::lobby_state( ) const {
		return &m_lobby;
	}

	bool SampleCoopLobby::press_host( const char* map, lobby_mode_t mode ) {
		host( map, mode );
		char text[ 96 ];
		std::snprintf( text, sizeof( text ), "The session would host %s now", map );
		say( text );

		return true;
	}

	bool SampleCoopLobby::press_start( ) {
		m_pass_frames = 0;
		say( campaign_session( m_lobby ) ? "Both players would load the run's map now"
		                                 : "Both players would load the chamber now" );

		return true;
	}

	bool SampleCoopLobby::press_leave( ) {
		m_lobby = { };
		say( "The session would close now" );

		// the invite is taken: a guest in a friend's lobby, both ready.
		return true;
	}

	// a friend's lobby, joined.
	bool SampleCoopLobby::press_join( std::uint64_t ) {
		// the lobby is replaced by the friend's.
		m_invited               = false;
		m_lobby                 = { };
		m_lobby.m_role          = lobby_role_t::guest;
		m_lobby.m_phase         = lobby_phase_t::lobby;
		m_lobby.m_partner       = true;
		m_lobby.m_partner_ready = true;
		copy_text( m_lobby.m_partner_name, "Wheatley" );
		copy_text( m_lobby.m_map, "mp_coop_laser_2" );
		m_screen.changed( );

		// the screen redraws from the new state.
		return true;
	}

	bool SampleCoopLobby::press_invite_overlay( ) {
		say( "The Steam overlay's invite dialog would open now" );
		return true;
	}

	// most pictures are there at once; every fourth friend's arrives a
	// few asks later, and Caroline has none.
	avatar_status_t SampleCoopLobby::friend_avatar( std::uint64_t id, avatar_t& out ) {
		std::size_t row = 0;

		while( row < friend_count && friends[ row ].m_id != id )
			++row;

		if( row == friend_count || id == 76561190000000005ull )
			return avatar_status_t::none;

		if( row % 4 == 3 && ++m_avatar_asks[ row ] < 4 )
			return avatar_status_t::pending;

		draw_avatar( id, out );

		return avatar_status_t::ready;
	}

	std::size_t SampleCoopLobby::list_invites( lobby_invite_t* out, std::size_t capacity ) const {
		if( !m_invited || capacity == 0 )
			return 0;

		out[ 0 ] = invite;

		return 1;
	}

	void SampleCoopLobby::set_mode( run_mode_t mode ) {
		const run_mode_t was = m_mode;
		m_mode               = mode;
		m_events.dispatch( mode_changed_event_t{ mode, was } );
	}

	// the progress reset: the game's commands are only said; the run's
	// first map loads with the partner in it, then the menu comes back.
	bool SampleCoopLobby::run_command( const char* line ) {
		if( std::strncmp( line, "ss_map ", 7 ) == 0 )
			m_pass_frames = 0;

		char text[ 96 ];
		std::snprintf( text, sizeof( text ), "The game would run %s now", line );
		say( text );

		return true;
	}

	bool SampleCoopLobby::leave_map( ) {
		m_state = { };
		return true;
	}

	coop_partner_t SampleCoopLobby::partner( ) const {
		return m_state.m_map[ 0 ] ? coop_partner_t::p2sr : coop_partner_t::none;
	}

	bool SampleCoopLobby::open_at( const std::string& screen ) {
		if( screen == "guest" ) {
			press_join( invite.m_lobby );
			return m_screen.showing( ) || m_screen.open( );
		}

		if( screen == "workshop" ) {
			m_item.m_map        = workshop_map( workshop_name );
			m_item.m_steam_file = "be_coop_triple_laser.bsp";

			return m_screen.open( workshop_name );
		}

		// a friend's lobby whose map isn't here: the host names it.
		if( screen == "workshop-guest" ) {
			m_item.m_map = workshop_map( workshop_name );
			press_join( invite.m_lobby );
			m_lobby.m_partner_ready = false;
			m_lobby.m_offers        = 1;
			m_lobby.m_offer.m_file  = workshop_number;
			copy_text( m_lobby.m_mode, "coop_community" );
			copy_text( m_lobby.m_map, workshop_name );
			m_screen.changed( );

			return m_screen.open( ) && m_screen.get_map( );
		}

		// the Fullgame screen's New game on a coop category.
		if( screen == "campaign" )
			return m_screen.open( "mp_coop_start", "Cooperative: All Main Courses" );

		// the same run, and the way back to the lobby once its partner left.
		if( screen == "dropped" ) {
			if( !m_screen.open( "mp_coop_start", "Cooperative: All Main Courses" ) )
				return false;

			lobby_state_t before = m_lobby;
			copy_text( before.m_partner_name, "P-body" );

			return m_screen.disconnected( disconnect_reason_t::partner_left, before, false );
		}

		if( !m_screen.open( "mp_coop_doors" ) )
			return false;

		// Chell and Turret are starred, so they head the list;
		// stars (--coop-lobby stars) also gives the list the keys.
		m_screen.toggle_star( 6 );
		m_screen.toggle_star( 11 );

		if( screen == "stars" ) {
			m_screen.key( ui_key::f );
			m_screen.key( ui_key::down );
		}

		return true;
	}

	void SampleCoopLobby::frame( ) {
		// the frame time at 60 fps, so the pictures still on their way are asked for again.
		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );

		// a workshop map downloads in a few seconds.
		if( m_download.m_state == workshop::download_t::state_t::running ) {
			m_download.m_received += workshop_size / 900;

			if( m_download.m_received >= workshop_size )
				m_download.m_state = workshop::download_t::state_t::done;
		}

		// a map "loads" after a few frames.
		if( m_screen.progress( ).phase( ) == coop_lobby::reset_phase_t::loading && ++m_pass_frames == pass_frames ) {
			copy_text( m_state.m_map, "mp_coop_start" );
			m_state.m_server_visible  = true;
			m_state.m_coop_role       = coop_role_t::host;
			m_state.m_partner.m_known = true;
		}

		// the made-up friend joins, then readies.
		if( m_lobby.m_role == lobby_role_t::host ) {
			++m_frames;

			if( m_frames == join_frames ) {
				m_lobby.m_partner = true;
				copy_text( m_lobby.m_partner_name, "Atlas" );
				m_screen.changed( );
			}
			else if( m_frames == ready_frames ) {
				m_lobby.m_partner_ready = true;
				m_screen.changed( );
			}
		}

		// a closed screen comes back with an invite.
		if( m_screen.showing( ) ) {
			m_closed_frames = 0;
			return;
		}

		if( !m_screen.progress( ).active( ) && ++m_closed_frames >= reopen_frames ) {
			m_invited = true;
			m_screen.open( );
		}
	}
}
