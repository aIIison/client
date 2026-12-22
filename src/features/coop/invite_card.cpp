#include "invite_card.h"

#include "text.h"

#include <algorithm>
#include <cstring>

namespace p2sr::coop_lobby {
	void InviteCard::set_sources( const sources_t& sources ) noexcept {
		m_sources = sources;
	}

	bool InviteCard::bind( Ui& ui, ui_model_t model ) {
		const auto free_slot = std::find_if( m_bound.begin( ), m_bound.end( ),
		                                     []( const bound_t& bound ) { return bound.m_model == invalid_model; } );
		if( model == invalid_model || free_slot == m_bound.end( ) )
			return false;

		const bool bound = ui.bind_toggle( model, "invite_shown", &m_shown ) &&
		                   ui.bind_text( model, "invite_name", m_name, sizeof( m_name ) ) &&
		                   ui.bind_event(
		                       model, "invite_accept",
		                       []( void* context, const char* const*, std::size_t ) {
			                       static_cast< InviteCard* >( context )->accept( );
		                       },
		                       this ) &&
		                   ui.bind_event(
		                       model, "invite_dismiss",
		                       []( void* context, const char* const*, std::size_t ) {
			                       static_cast< InviteCard* >( context )->dismiss( );
		                       },
		                       this );
		if( bound )
			*free_slot = { &ui, model };
		return bound;
	}

	void InviteCard::unbind( ui_model_t model ) noexcept {
		for( bound_t& bound : m_bound ) {
			if( bound.m_model == model )
				bound = { };
		}
	}

	bool InviteCard::refresh( ) {
		lobby_invite_t    invites[ 8 ]{ };
		const std::size_t count =
		    m_sources.m_invites ? m_sources.m_invites( m_sources.m_context, invites, std::size( invites ) ) : 0;

		// newest first: the first invite of a friend is their newest, and an
		// older one from them never shows.
		const lobby_invite_t* pick = nullptr;
		for( std::size_t index = count; index-- > 0 && !pick; ) {
			const lobby_invite_t& invite            = invites[ index ];
			bool                  newer_from_friend = false;
			for( std::size_t later = index + 1; later < count; ++later )
				newer_from_friend = newer_from_friend || invites[ later ].m_from == invite.m_from;
			const bool dismissed = std::find( m_dismissed.begin( ), m_dismissed.begin( ) + m_dismissed_count,
			                                  invite.m_lobby ) != m_dismissed.begin( ) + m_dismissed_count;
			if( !newer_from_friend && !dismissed )
				pick = &invite;
		}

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

		if( m_dismissed_count == m_dismissed.size( ) ) {
			std::move( m_dismissed.begin( ) + 1, m_dismissed.end( ), m_dismissed.begin( ) );
			--m_dismissed_count;
		}
		m_dismissed[ m_dismissed_count++ ] = m_lobby;
		refresh( );
		return true;
	}

	void InviteCard::publish( ) {
		for( const bound_t& bound : m_bound ) {
			if( !bound.m_ui || bound.m_model == invalid_model )
				continue;
			bound.m_ui->dirty( bound.m_model, "invite_shown" );
			bound.m_ui->dirty( bound.m_model, "invite_name" );
		}
	}
}
