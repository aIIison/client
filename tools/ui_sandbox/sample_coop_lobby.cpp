#include "sample_coop_lobby.h"

#include "screen_input.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace p2sr::sandbox {
	namespace {
		// at 60 fps: the friend joins after two seconds, is ready a second
		// and a half later, and a closed lobby opens again after a second.
		constexpr int join_frames   = 120;
		constexpr int ready_frames  = 210;
		constexpr int reopen_frames = 60;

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

		const lobby_invite_t invite{ 76561190000000003ull, 109775241234567890ull, "Wheatley" };
	}

	// a made-up picture: a figure on a colour of its own, as Steam's
	// default avatars look.
	void draw_avatar( std::uint64_t id, avatar_t& out ) {
		constexpr std::int32_t side  = 32;
		const std::uint32_t    seed  = static_cast< std::uint32_t >( id * 2654435761u );
		const int              red   = 60 + static_cast< int >( seed % 140 );
		const int              green = 60 + static_cast< int >( ( seed >> 8 ) % 140 );
		const int              blue  = 60 + static_cast< int >( ( seed >> 16 ) % 140 );
		out.m_width                  = side;
		out.m_height                 = side;

		for( std::int32_t y = 0; y < side; ++y ) {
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

	void SampleCoopLobby::say( void* context, const char* text ) {
		static_cast< SampleCoopLobby* >( context )->m_ui.toast( text, toast_t::success );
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
	}

	bool SampleCoopLobby::start( const std::string& screen ) {
		coop_lobby::coop_lobby_actions_t actions{ };
		actions.m_context = this;
		actions.m_state   = []( void* context ) -> const lobby_state_t* {
            return &static_cast< SampleCoopLobby* >( context )->m_lobby;
		};

		actions.m_host = []( void* context, const char* map, lobby_mode_t mode ) {
			auto& sample = *static_cast< SampleCoopLobby* >( context );
			sample.host( map, mode );
			char text[ 96 ];
			std::snprintf( text, sizeof( text ), "The session would host %s now", map );
			say( context, text );

			return true;
		};

		actions.m_start = []( void* context ) {
			static_cast< SampleCoopLobby* >( context )->m_pass_frames = 0;
			say( context, campaign_session( static_cast< SampleCoopLobby* >( context )->m_lobby )
			                  ? "Both players would load the run's first map now"
			                  : "Both players would load the chamber now" );

			return true;
		};

		actions.m_leave = []( void* context ) {
			auto& sample   = *static_cast< SampleCoopLobby* >( context );
			sample.m_lobby = { };
			say( context, "The session would close now" );

			return true;
		};

		actions.m_join = []( void* context, std::uint64_t ) {
			auto& sample                   = *static_cast< SampleCoopLobby* >( context );
			sample.m_invited               = false;
			sample.m_lobby                 = { };
			sample.m_lobby.m_role          = lobby_role_t::guest;
			sample.m_lobby.m_phase         = lobby_phase_t::lobby;
			sample.m_lobby.m_partner       = true;
			sample.m_lobby.m_partner_ready = true;
			copy_text( sample.m_lobby.m_partner_name, "Wheatley" );
			copy_text( sample.m_lobby.m_map, "mp_coop_laser_2" );
			sample.m_screen.changed( );

			return true;
		};

		actions.m_invite_overlay = []( void* context ) {
			say( context, "The Steam overlay's invite dialog would open now" );
			return true;
		};

		actions.m_invite  = []( void*, std::uint64_t ) { return true; };
		actions.m_friends = []( void*, lobby_friend_t* out, std::size_t capacity ) {
			std::size_t count = 0;
			for( ; count < capacity && count < friend_count; ++count )
				out[ count ] = friends[ count ];

			return count;
		};

		// most pictures are there at once; every fourth friend's arrives a
		// few asks later, and Caroline has none.
		actions.m_avatar = []( void* context, std::uint64_t id, avatar_t& out ) {
			auto&       sample = *static_cast< SampleCoopLobby* >( context );
			std::size_t row    = 0;
			while( row < friend_count && friends[ row ].m_id != id )
				++row;

			if( row == friend_count || id == 76561190000000005ull )
				return avatar_status_t::none;

			if( row % 4 == 3 && ++sample.m_avatar_asks[ row ] < 4 )
				return avatar_status_t::pending;

			draw_avatar( id, out );
			return avatar_status_t::ready;
		};

		actions.m_invites = []( void* context, lobby_invite_t* out, std::size_t capacity ) {
			if( !static_cast< SampleCoopLobby* >( context )->m_invited || capacity == 0 )
				return std::size_t{ 0 };

			out[ 0 ] = invite;
			return std::size_t{ 1 };
		};

		actions.m_set_mode = []( void* context, run_mode_t mode ) {
			auto&            sample = *static_cast< SampleCoopLobby* >( context );
			const run_mode_t was    = sample.m_mode;
			sample.m_mode           = mode;
			sample.m_events.dispatch( mode_changed_event_t{ mode, was } );
		};

		// the progress reset: the game's commands are only said; the run's
		// first map loads with the partner in it, then the menu comes back.
		actions.m_command = []( void* context, const char* line ) {
			auto& sample = *static_cast< SampleCoopLobby* >( context );

			if( std::strncmp( line, "ss_map ", 7 ) == 0 )
				sample.m_pass_frames = 0;

			char text[ 96 ];
			std::snprintf( text, sizeof( text ), "The game would run %s now", line );
			say( context, text );

			return true;
		};

		actions.m_leave_map = []( void* context ) {
			auto& sample   = *static_cast< SampleCoopLobby* >( context );
			sample.m_state = { };

			return true;
		};

		actions.m_partner = []( void* context ) {
			return static_cast< SampleCoopLobby* >( context )->m_state.m_map[ 0 ] ? coop_partner_t::p2sr
			                                                                      : coop_partner_t::none;
		};

		actions.m_send_reset      = []( void*, std::uint32_t ) { return true; };
		actions.m_reset_confirmed = []( void*, std::uint32_t ) { return true; };

		if( !m_screen.install( { &m_ui, &m_events, &m_state, actions, &m_config } ) )
			return false;

		if( screen == "guest" ) {
			actions.m_join( this, invite.m_lobby );
			return m_screen.showing( ) || m_screen.open( );
		}

		// the Fullgame screen's New game on a coop category.
		if( screen == "campaign" )
			return m_screen.open( "mp_coop_start", "Cooperative: All Main Courses" );

		if( !m_screen.open( "mp_coop_doors" ) )
			return false;

		// Chell and Turret are starred, so they head the list (#1278);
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

		if( m_screen.progress( ).phase( ) == coop_lobby::reset_phase_t::loading && ++m_pass_frames == pass_frames ) {
			copy_text( m_state.m_map, "mp_coop_start" );
			m_state.m_server_visible  = true;
			m_state.m_coop_role       = coop_role_t::host;
			m_state.m_partner.m_known = true;
		}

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
