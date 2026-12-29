#pragma once

#include "match_lobby_state.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>

// a friend's coop invite as a card on the main menu and the pause menu, so an invite never needs
// the Steam overlay or the coop lobby: the newest pending one, with Accept and Dismiss. game thread
// only.
namespace p2sr::coop_lobby {
	class InviteCard {
	public:
		// the invites Steam announced, newest last, and the join of one (MatchLobby). null: the card never
		// shows.
		struct sources_t {
			std::size_t ( *m_invites )( void* context, lobby_invite_t* out, std::size_t capacity ){ };
			bool ( *m_join )( void* context, std::uint64_t lobby ){ };
			void* m_context{ };
		};

		// the screens the card is bound into: the main menu and the pause menu.
		static constexpr std::size_t max_models{ 4 };

		InviteCard( )                              = default;
		InviteCard( const InviteCard& )            = delete;
		InviteCard& operator=( const InviteCard& ) = delete;

		void set_sources( const sources_t& sources ) noexcept;

		// binds the card's values and its Accept and Dismiss into a screen's model; unbind before the model
		// goes.
		bool bind( Ui& ui, ui_model_t model );
		void unbind( ui_model_t model ) noexcept;

		// looks for the newest invite of a friend that wasn't dismissed or taken. true when what the card
		// shows changed.
		bool refresh( );

		// joins the shown invite's session, as the game's own accept does. false when none shows or the
		// join didn't start.
		bool accept( );

		// hides the shown invite; the friend's next invite shows again.
		bool dismiss( );

		bool shown( ) const noexcept {
			return m_shown;
		}

		const char* name( ) const noexcept {
			return m_name;
		}

		std::uint64_t lobby( ) const noexcept {
			return m_lobby;
		}

	private:
		bool dismissed( std::uint64_t lobby ) const noexcept;

		// a screen the card is in.
		struct bound_t {
			Ui*        m_ui{ };
			ui_model_t m_model{ invalid_model };
		};

		void publish( );

		sources_t                         m_sources{ };
		std::array< bound_t, max_models > m_bound{ };
		std::array< std::uint64_t, 8 >    m_dismissed{ };  // lobbies the player hid, oldest first
		std::size_t                       m_dismissed_count{ };

		// bound values.
		bool          m_shown{ };
		char          m_name[ 64 ]{ };
		std::uint64_t m_lobby{ };
	};
}
