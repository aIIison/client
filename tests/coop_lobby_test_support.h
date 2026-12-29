#pragma once

// the fake lobby the coop lobby tests share.

#include "coop/coop_lobby_screen.h"
#include "events.h"
#include "game_state.h"
#include "render/avatar_cache.h"
#include "text.h"
#include "ui.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	// a pretend match lobby behind the screen's actions: what was asked,
	// in order, and the state it answers with.
	struct lobby_log_t {
		std::string    m_log;
		lobby_state_t  m_state{ };
		bool           m_connected{ true };
		coop_partner_t m_partner{ coop_partner_t::p2sr };  // as the engine knows it, for the reset
		bool           m_confirmed{ };                     // the link's answer to the reset

		// the log behind a callback's context.
		static lobby_log_t& of( void* context ) {
			return *static_cast< lobby_log_t* >( context );
		}

		static const lobby_state_t* fake_state( void* context ) {
			lobby_log_t& log = of( context );
			return log.m_connected ? &log.m_state : nullptr;
		}

		static bool fake_host( void* context, const char* map, lobby_mode_t mode ) {
			lobby_log_t& log = of( context );
			log.m_log += std::string( "host:" ) + map + ( mode == lobby_mode_t::campaign ? ":campaign " : " " );

			if( log.m_state.m_role == lobby_role_t::none ) {
				log.m_state.m_role  = lobby_role_t::host;
				log.m_state.m_phase = lobby_phase_t::lobby;
				log.m_state.m_lobby = 42;
			}

			copy_text( log.m_state.m_map, map );
			copy_text( log.m_state.m_mode, mode == lobby_mode_t::campaign ? "coop" : "coop_challenge" );

			return true;
		}

		static bool fake_start( void* context ) {
			of( context ).m_log += "start ";
			return true;
		}

		static bool fake_leave( void* context ) {
			of( context ).m_log += "leave ";
			of( context ).m_state = { };

			return true;
		}

		static bool fake_join( void* context, std::uint64_t lobby ) {
			of( context ).m_log += "join:" + std::to_string( lobby ) + " ";
			return true;
		}

		static bool fake_overlay( void* context ) {
			of( context ).m_log += "overlay ";
			return true;
		}

		static bool fake_invite( void* context, std::uint64_t id ) {
			of( context ).m_log += "invite:" + std::to_string( id ) + " ";
			return true;
		}

		static std::size_t fake_friends( void*, lobby_friend_t* out, std::size_t capacity ) {
			if( capacity < 2 )
				return std::size_t{ 0 };

			out[ 0 ] = { 7, "Atlas", true };
			out[ 1 ] = { 8, "P-body", false };

			return std::size_t{ 2 };
		}

		// Atlas has a picture; P-body's is still on its way.
		static avatar_status_t fake_avatar( void*, std::uint64_t id, avatar_t& out ) {
			if( id != 7 )
				return avatar_status_t::pending;

			out.m_width  = 1;
			out.m_height = 1;

			return avatar_status_t::ready;
		}

		static std::size_t fake_invites( void*, lobby_invite_t* out, std::size_t capacity ) {
			if( capacity < 1 )
				return std::size_t{ 0 };

			out[ 0 ] = { 9, 77, "Chell" };
			return std::size_t{ 1 };
		}

		static void fake_set_mode( void* context, run_mode_t mode ) {
			of( context ).m_log += mode == run_mode_t::practice ? "practice " : "run ";
		}

		static bool fake_command( void* context, const char* line ) {
			of( context ).m_log += std::string( "cmd:" ) + line + " ";
			return true;
		}

		static bool fake_leave_map( void* context ) {
			of( context ).m_log += "menu ";
			return true;
		}

		static bool fake_send_reset( void* context, std::uint32_t request ) {
			of( context ).m_log += "ask:" + std::to_string( request ) + " ";
			return of( context ).m_partner == coop_partner_t::p2sr;
		}

		// actions that write to the log.
		coop_lobby::coop_lobby_actions_t actions( ) {
			coop_lobby::coop_lobby_actions_t out{ };
			out.m_context = this;
			out.m_state   = fake_state;

			out.m_host = fake_host;

			out.m_start = fake_start;

			out.m_leave = fake_leave;

			out.m_join = fake_join;

			out.m_invite_overlay = fake_overlay;

			out.m_invite = fake_invite;

			out.m_friends = fake_friends;

			out.m_avatar = fake_avatar;

			out.m_invites = fake_invites;

			out.m_set_mode = fake_set_mode;

			out.m_command = fake_command;

			out.m_leave_map = fake_leave_map;

			out.m_partner    = []( void* context ) { return of( context ).m_partner; };
			out.m_send_reset = fake_send_reset;

			out.m_reset_confirmed = []( void* context, std::uint32_t ) { return of( context ).m_confirmed; };
			return out;
		}
	};

	// the lobby screen and what it talks to.
	struct screen_rig_t {
		Ui                          m_ui;
		Events                      m_events;
		game_state_t                m_game{ };
		lobby_log_t                 m_log;
		coop_lobby::CoopLobbyScreen m_screen;

		bool install( ) {
			m_screen.switch_to( true );
			return m_screen.install( { &m_ui, &m_events, &m_game, m_log.actions( ), nullptr } );
		}

		// one frame of the game.
		void frame( float seconds = 0.0f ) {
			m_events.dispatch( frame_event_t{ 0, seconds, &m_game } );
		}
	};
}
