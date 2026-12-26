#include "lobby_workshop.h"

#include "display_format.h"
#include "partner_name.h"
#include "text.h"
#include "workshop/map_files.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace p2sr::coop_lobby {
	namespace {
		// a session made by the stock game may name a file with spaces, which it saves with '_'.
		std::string saved_name( std::string map ) {
			std::replace( map.begin( ), map.end( ), ' ', '_' );
			return map;
		}
	}

	void LobbyWorkshop::install( const workshop_actions_t& actions, const ChamberBackdrop& backdrop ) {
		m_actions = actions;
		m_pictures.set_backdrop( &backdrop );
	}

	void LobbyWorkshop::remove( ) {
		drop( );
		m_pictures.remove( );
		m_actions = { };
	}

	void LobbyWorkshop::release_pictures( ) {
		m_pictures.release( );
	}

	bool LobbyWorkshop::usable( ) const {
		return m_actions.m_usable && m_actions.m_usable( m_actions.m_context );
	}

	// -- the map --

	bool LobbyWorkshop::pick( const char* map ) {
		const std::uint64_t number = workshop::map_number( map );
		if( !usable( ) || number == 0 || !equal_without_case( m_actions.m_file( m_actions.m_context, number ), map ) )
			return false;

		if( m_map != map )
			show( map, number, 0 );

		m_followed = false;
		return true;
	}

	void LobbyWorkshop::drop( ) {
		if( m_map.empty( ) )
			return;

		cancel( );
		m_map.clear( );
		m_number   = 0;
		m_asked    = false;
		m_about    = { };
		m_view     = { };
		m_followed = false;
		m_changed  = true;
	}

	void LobbyWorkshop::follow( const lobby_state_t& lobby ) {
		const bool guest = lobby.m_role == lobby_role_t::guest;

		// the host's map goes with its session.
		if( !guest || !workshop_session( lobby ) || !usable( ) ) {
			if( guest || m_followed )
				drop( );

			return;
		}

		// the host's last word counts: a stock host's session keeps the map before until the new one starts.
		const std::string   named  = saved_name( lobby.m_map );
		const std::uint64_t number = lobby.m_offer.m_file ? lobby.m_offer.m_file : workshop::map_number( named.c_str( ) );
		const bool          again  = lobby.m_offers != m_offers;

		if( !again && number == m_number )
			return;

		m_offers   = lobby.m_offers;
		m_followed = true;

		// the same map, named once more: only its page may be new.
		if( number == m_number && ( lobby.m_offer.m_item == 0 || lobby.m_offer.m_item == m_about.m_item ) ) {
			m_told     = false;
			m_reported = -1;

			return;
		}

		show( workshop::map_number( named.c_str( ) ) == number ? named : "workshop/" + std::to_string( number ) + "/", number,
		      lobby.m_offer.m_item );
	}

	void LobbyWorkshop::show( const std::string& map, std::uint64_t number, std::uint64_t item ) {
		// a download for the same map goes on.
		if( number != m_number )
			cancel( );

		m_map             = map;
		m_number          = number;
		m_item            = { };
		m_told            = false;
		m_reported        = -1;
		m_next_report     = 0.0f;
		m_partner_percent = -1;
		m_partner_stopped = false;

		const bool getting = m_view.m_getting;
		m_view             = { };
		m_view.m_getting   = getting;
		look( );

		// what is known of it here, then what Steam says.
		workshop::map_t known = m_actions.m_known( m_actions.m_context, map.c_str( ) );
		known.m_id            = number;
		known.m_item          = item ? item : known.m_item;
		show_about( known );

		m_asked = known.m_item != 0;
		if( m_asked )
			m_actions.m_ask( m_actions.m_context, known.m_item );

		write_note( );
		m_changed = true;
	}

	// is the file here, under the name the host's has?
	void LobbyWorkshop::look( ) {
		const std::string file = m_actions.m_file( m_actions.m_context, m_number );
		const bool        same = m_map.back( ) == '/' || equal_without_case( file.c_str( ), m_map.c_str( ) );
		m_view.m_here          = !file.empty( ) && same;
		m_view.m_can_get       = !m_view.m_here && !m_view.m_getting && file.empty( );

		if( !file.empty( ) && !same )
			copy_text( m_view.m_problem, "Your file of this map has another name than the host's, so it can't be loaded" );
	}

	void LobbyWorkshop::show_about( const workshop::map_t& map ) {
		m_about = map;

		// without a name, its file's.
		const std::string name = map.m_name.empty( ) ? m_map.substr( m_map.rfind( '/' ) + 1 ) : map.m_name;
		copy_text( m_view.m_name, name.empty( ) ? "Workshop map" : name.c_str( ) );
		copy_text( m_view.m_author, map.m_author.c_str( ) );

		m_view.m_size[ 0 ] = '\0';
		if( map.m_size > 0 )
			display::format_size( map.m_size, m_view.m_size, sizeof( m_view.m_size ) );

		if( !map.m_picture.empty( ) )
			m_pictures.request( { { m_number, workshop::small_picture( map.m_picture ) } } );
	}

	void LobbyWorkshop::write_note( ) {
		m_view.m_note[ 0 ] = '\0';

		if( m_asked || !m_view.m_here )
			return;

		if( m_item.m_map.m_id == 0 )
			copy_text( m_view.m_note, "Steam says nothing about this map: your partner may need to have it already" );
		else if( !equal_without_case( workshop::stock_map_name( m_number, m_item.m_steam_file ).c_str( ), m_map.c_str( ) ) )
			copy_text( m_view.m_note, "A partner without this client can't play it: the map's file has another name there" );
	}

	bool LobbyWorkshop::play_solo( ) {
		return m_view.m_here && m_actions.m_solo( m_actions.m_context, m_map.c_str( ) );
	}

	// -- getting it --

	bool LobbyWorkshop::get( ) {
		if( !m_view.m_can_get )
			return false;

		m_view.m_problem[ 0 ] = '\0';
		m_view.m_getting      = m_actions.m_download( m_actions.m_context, m_about );
		m_view.m_can_get      = !m_view.m_getting;
		m_view.m_percent      = 0;
		m_changed             = true;

		if( !m_view.m_getting )
			copy_text( m_view.m_problem, "The download couldn't start: Steam can't be reached, or another map downloads" );

		return m_view.m_getting;
	}

	void LobbyWorkshop::cancel( ) {
		if( !m_view.m_getting )
			return;

		m_actions.m_cancel( m_actions.m_context );

		// the host hears it at once: nothing may tick after this.
		if( m_reported > 0 )
			m_actions.m_send_progress( m_actions.m_context, 0 );

		m_reported       = 0;
		m_view.m_getting = false;
		m_view.m_can_get = true;
		m_changed        = true;
	}

	void LobbyWorkshop::read_download( ) {
		if( !m_view.m_getting )
			return;

		using state_t = workshop::download_t::state_t;
		workshop::download_t download;
		m_actions.m_read_download( m_actions.m_context, download );

		if( download.m_id == m_number && download.m_state == state_t::running ) {
			// all of it is here only once the file is in its place.
			const std::int32_t percent = std::min( workshop::download_percent( download ), 99 );
			m_changed                  = m_changed || percent != m_view.m_percent;
			m_view.m_percent           = percent;

			return;
		}

		m_view.m_getting = false;
		m_changed        = true;
		look( );

		if( !m_view.m_here && !m_view.m_problem[ 0 ] )
			copy_text( m_view.m_problem, download.m_problem[ 0 ] ? download.m_problem : "The download was stopped" );
	}

	// -- each frame --

	bool LobbyWorkshop::tick( float seconds, const lobby_state_t& lobby ) {
		if( !m_map.empty( ) ) {
			read_answer( seconds );
			read_download( );
			take_picture( );

			if( lobby.m_role == lobby_role_t::host )
				guide_partner( seconds, lobby );
			else if( lobby.m_role == lobby_role_t::guest )
				follow_host( seconds, lobby );
		}

		return std::exchange( m_changed, false );
	}

	void LobbyWorkshop::read_answer( float seconds ) {
		const workshop::item_t* const answer = m_asked ? m_actions.m_answer( m_actions.m_context, seconds ) : nullptr;
		if( !answer )
			return;

		m_asked   = false;
		m_changed = true;
		m_item    = *answer;

		// the page may have a newer version by now: this map keeps its own number.
		if( m_item.m_map.m_id != 0 ) {
			workshop::map_t map = m_item.m_map;
			map.m_id            = m_number;
			map.m_author        = m_about.m_author;
			map.m_size          = m_item.m_map.m_id == m_number ? map.m_size : 0;
			show_about( map );
		}

		write_note( );
	}

	void LobbyWorkshop::take_picture( ) {
		if( !m_pictures.tick( ) )
			return;

		copy_text( m_view.m_picture, m_pictures.for_card( m_number ) );
		m_changed = true;
	}

	// the host: the partner is told the map once it listens and Steam said what it needs to know, and from then on that
	// this player has all of it, until it is ready.
	void LobbyWorkshop::guide_partner( float seconds, const lobby_state_t& lobby ) {
		if( !workshop_session( lobby ) || !lobby.m_partner || !lobby.m_partner_listens ) {
			m_told            = false;
			m_partner_percent = -1;
			m_partner_stopped = false;

			return;
		}

		const std::int32_t percent = lobby.m_partner_percent;
		if( percent != m_partner_percent ) {
			m_partner_stopped = percent == 0 && m_partner_percent > 0;
			m_partner_percent = percent;
			m_changed         = true;
		}

		if( lobby.m_phase != lobby_phase_t::lobby || lobby.m_partner_ready || m_asked )
			return;

		if( !m_told ) {
			m_told        = m_actions.m_offer( m_actions.m_context, { m_about.m_item, m_number, m_item.m_picture } );
			m_next_report = report_seconds;

			return;
		}

		m_next_report -= seconds;
		if( m_next_report > 0.0f )
			return;

		m_next_report = report_seconds;
		m_actions.m_send_progress( m_actions.m_context, 100 );
	}

	// the guest: the host hears how much is here, and that this player is ready once both have the map.
	void LobbyWorkshop::follow_host( float seconds, const lobby_state_t& lobby ) {
		if( lobby.m_offers == 0 || lobby.m_phase != lobby_phase_t::lobby || m_told )
			return;

		std::int32_t percent = m_view.m_getting ? m_view.m_percent : 0;
		if( m_view.m_here )
			percent = 100;

		m_next_report -= seconds;

		if( percent != m_reported || m_next_report <= 0.0f ) {
			m_actions.m_send_progress( m_actions.m_context, percent );
			m_reported    = percent;
			m_next_report = report_seconds;
		}

		if( m_view.m_here && lobby.m_partner_percent == 100 )
			m_told = m_actions.m_send_ready( m_actions.m_context );
	}

	// -- what it says --

	void LobbyWorkshop::write_status( const lobby_state_t& lobby, char* out, std::size_t size ) const {
		if( lobby.m_phase != lobby_phase_t::lobby )
			return;

		if( !usable( ) ) {
			std::snprintf( out, size, "The client can't play workshop maps with a partner in this version of the game" );
			return;
		}

		const char* const partner = coop::partner_at_start( lobby.m_partner_name );
		const char* const inside  = coop::partner_inside( lobby.m_partner_name );
		char              share[ 8 ];

		// the guest: what is left to do.
		if( lobby.m_role == lobby_role_t::guest ) {
			if( m_view.m_getting ) {
				display::format_share( static_cast< std::uint64_t >( m_view.m_percent ), 100, share, sizeof( share ) );
				std::snprintf( out, size, "Downloading the map: %s", share );
			}
			else if( !m_view.m_here )
				std::snprintf( out, size, "You don't have this map yet: get it to play with %s", inside );

			return;
		}

		// the host: what the partner does.
		if( !lobby.m_partner || lobby.m_partner_ready || m_partner_percent < 0 || m_partner_percent >= 100 )
			return;

		if( m_partner_percent > 0 ) {
			display::format_share( static_cast< std::uint64_t >( m_partner_percent ), 100, share, sizeof( share ) );
			std::snprintf( out, size, "%s is downloading the map: %s", partner, share );
		}
		else
			std::snprintf( out, size, m_partner_stopped ? "%s's download stopped: they can try again" : "%s doesn't have the map yet",
			               partner );
	}
}
