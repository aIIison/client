#include "invite_card.h"

#include "text.h"

#include <algorithm>
#include <cstring>

// the invite card on the main menu and the pause menu.
namespace p2sr::coop_lobby {
	void InviteCard::set_sources( const sources_t& sources ) noexcept {
		m_sources = sources;
	}

	bool InviteCard::bind( Ui& ui, ui_model_t model ) {
		// a place to remember the screen in.
		const auto free_slot = std::find_if( m_bound.begin( ), m_bound.end( ),
		                                     []( const bound_t& bound ) { return bound.m_model == invalid_model; } );
		if( model == invalid_model || free_slot == m_bound.end( ) )
			return false;

		model_binder_t bind{ ui, model, this };
		bind.value( "invite_shown", m_shown );
		bind.value( "invite_name", m_name );
		bind.event< &InviteCard::accept >( "invite_accept" );
		bind.event< &InviteCard::dismiss >( "invite_dismiss" );

		if( bind.m_bound )
			*free_slot = { &ui, model };

		return bind.m_bound;
	}

	void InviteCard::unbind( ui_model_t model ) noexcept {
		for( bound_t& bound : m_bound ) {
			if( bound.m_model == model )
				bound = { };
		}
	}

	bool InviteCard::dismissed( std::uint64_t lobby ) const noexcept {
		const auto end = m_dismissed.begin( ) + m_dismissed_count;
		return std::find( m_dismissed.begin( ), end, lobby ) != end;
	}

	bool InviteCard::refresh( ) {
		lobby_invite_t invites[ 8 ]{ };
		std::size_t    count{ };
		if( m_sources.m_invites )
			count = m_sources.m_invites( m_sources.m_context, invites, std::size( invites ) );

		// newest first: an older invite of the same friend never shows.
		const lobby_invite_t* pick = nullptr;
		for( std::size_t index = count; index-- > 0 && !pick; ) {
			const lobby_invite_t& invite            = invites[ index ];
			bool                  newer_from_friend = false;

			for( std::size_t later = index + 1; later < count; ++later )
				newer_from_friend = newer_from_friend || invites[ later ].m_from == invite.m_from;

			if( !newer_from_friend && !dismissed( invite.m_lobby ) )
				pick = &invite;
		}

		// does the card change?
		const bool          shown = pick != nullptr;
		const std::uint64_t lobby = pick ? pick->m_lobby : 0;
		if( shown == m_shown && lobby == m_lobby )
			return false;

		m_shown = shown;
		m_lobby = lobby;
		copy_text( m_name, pick ? pick->m_name : "" );
		publish( );

		return true;
	}

	bool InviteCard::accept( ) {
		if( !m_shown || !m_sources.m_join || !m_sources.m_join( m_sources.m_context, m_lobby ) )
			return false;

		// the join took the invite; whatever is left shows next.
		refresh( );
		return true;
	}

	bool InviteCard::dismiss( ) {
		if( !m_shown )
			return false;

		// the oldest dismissed one makes room.
		if( m_dismissed_count == m_dismissed.size( ) ) {
			std::move( m_dismissed.begin( ) + 1, m_dismissed.end( ), m_dismissed.begin( ) );
			--m_dismissed_count;
		}

		m_dismissed[ m_dismissed_count++ ] = m_lobby;
		refresh( );

		return true;
	}

	// the screens it is in follow.
	void InviteCard::publish( ) {
		for( const bound_t& bound : m_bound ) {
			if( !bound.m_ui || bound.m_model == invalid_model )
				continue;

			bound.m_ui->dirty( bound.m_model, "invite_shown" );
			bound.m_ui->dirty( bound.m_model, "invite_name" );
		}
	}
}
