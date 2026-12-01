#include "sample_coop_lobby.h"

#include "text.h"

#include <cstdio>

namespace p2sr::sandbox {
	namespace {
		// at 60 fps: the friend joins after two seconds, is ready a second
		// and a half later, and a closed lobby opens again after a second.
		constexpr int        join_frames   = 120;
		constexpr int        ready_frames  = 210;
		constexpr int        reopen_frames = 60;
		// enough friends to scroll, one name too long for its row, and
		// names in scripts the theme's font may not have.
		constexpr int        friend_count  = 20;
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
		    { 76561190000000018ull, "Gr\xc3\xbc\xc3\x9f" "e", false },
		    { 76561190000000019ull, "Weighted Cube", false },
		    { 76561190000000020ull, "Companion Cube", false },
		};
		const lobby_invite_t invite{ 76561190000000003ull, 109775241234567890ull, "Wheatley" };
	}

	SampleCoopLobby::SampleCoopLobby( Ui& ui )
	    : m_ui( ui ) {
	}

	SampleCoopLobby::~SampleCoopLobby( ) {
		m_screen.remove( );
	}

	void SampleCoopLobby::say( void* context, const char* text ) {
		static_cast< SampleCoopLobby* >( context )->m_ui.toast( text, toast_t::success );
	}

	void SampleCoopLobby::host( const char* map ) {
		if( m_lobby.m_role == lobby_role_t::none ) {
			m_lobby         = { };
			m_lobby.m_role  = lobby_role_t::host;
			m_lobby.m_lobby = 109775241234567001ull;
			m_frames        = 0;
		}
		m_lobby.m_phase = lobby_phase_t::lobby;
		copy_text( m_lobby.m_map, map );
		copy_text( m_lobby.m_mode, "coop_challenge" );
	}

	bool SampleCoopLobby::start( const std::string& screen ) {
		coop_lobby::coop_lobby_actions_t actions{ };
		actions.m_context = this;
		actions.m_state   = []( void* context ) -> const lobby_state_t* {
            return &static_cast< SampleCoopLobby* >( context )->m_lobby;
		};
		actions.m_host = []( void* context, const char* map ) {
			auto& sample = *static_cast< SampleCoopLobby* >( context );
			sample.host( map );
			char text[ 96 ];
			std::snprintf( text, sizeof( text ), "The session would host %s now", map );
			say( context, text );
			return true;
		};
		actions.m_start = []( void* context ) {
			say( context, "Both players would load the chamber now" );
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
		actions.m_invite = []( void*, std::uint64_t ) {
			return true;
		};
		actions.m_friends = []( void*, lobby_friend_t* out, std::size_t capacity ) {
			std::size_t count = 0;
			for( ; count < capacity && count < friend_count; ++count )
				out[ count ] = friends[ count ];
			return count;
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
		if( !m_screen.install( { &m_ui, &m_events, &m_state, actions } ) )
			return false;

		if( screen == "guest" ) {
			actions.m_join( this, invite.m_lobby );
			return m_screen.showing( ) || m_screen.open( );
		}
		return m_screen.open( "mp_coop_doors" );
	}

	void SampleCoopLobby::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
		if( m_lobby.m_role == lobby_role_t::host ) {
			++m_frames;
			if( m_frames == join_frames ) {
				m_lobby.m_partner = true;
				copy_text( m_lobby.m_partner_name, "Atlas" );
				m_screen.changed( );
			} else if( m_frames == ready_frames ) {
				m_lobby.m_partner_ready = true;
				m_screen.changed( );
			}
		}
		if( m_screen.showing( ) ) {
			m_closed_frames = 0;
			return;
		}
		if( ++m_closed_frames >= reopen_frames ) {
			m_invited = true;
			m_screen.open( );
		}
	}
}
