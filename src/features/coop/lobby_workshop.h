#pragma once

#include "match_lobby_state.h"
#include "menus/chamber_backdrop.h"
#include "workshop/item_query.h"
#include "workshop/workshop_maps.h"
#include "workshop/workshop_pictures.h"

#include <cstddef>
#include <cstdint>
#include <string>

// a workshop map in the coop lobby: what is shown of it, and how both players get it. the host names it to the partner
// and waits; the partner gets it with one press, into their own client folder. game thread only.
namespace p2sr::coop_lobby {

	// what it asks of the client. all are there, or m_usable is null: then the lobby has no workshop maps.
	struct workshop_actions_t {
		// whether the client can take a partner through one.
		bool ( *m_usable )( void* context );

		// the map with this number as it is on this PC, "workshop/<number>/<file>"; empty when it isn't. reads the disk.
		std::string ( *m_file )( void* context, std::uint64_t number );

		// what the client knows of a map on this PC: its name, author, picture and page.
		workshop::map_t ( *m_known )( void* context, const char* map );

		// asks Steam about a map by its page; the answer is null until it comes.
		void ( *m_ask )( void* context, std::uint64_t item );
		const workshop::item_t* ( *m_answer )( void* context, float seconds );

		// one map's download at a time, in the whole client.
		bool ( *m_download )( void* context, const workshop::map_t& map );
		void ( *m_cancel )( void* context );
		void ( *m_read_download )( void* context, workshop::download_t& download );

		// the session (MatchLobby).
		bool ( *m_offer )( void* context, const workshop_ids_t& map );
		bool ( *m_send_progress )( void* context, std::int32_t percent );
		bool ( *m_send_ready )( void* context );

		// split screen, without a partner.
		bool ( *m_solo )( void* context, const char* map );
		void* m_context;
	};

	struct workshop_view_t {
		char         m_name[ 128 ];
		char         m_author[ 64 ];
		char         m_picture[ 48 ];
		char         m_size[ 24 ];
		char         m_note[ 128 ];     // the host: what a partner needs to know
		char         m_problem[ 112 ];  // why this player doesn't have it
		bool         m_here;
		bool         m_getting;
		bool         m_can_get;
		std::int32_t m_percent;
	};

	class LobbyWorkshop {
	public:
		// how often the partner hears how much of the map is here.
		static constexpr float report_seconds{ 1.0f };

		void install( const workshop_actions_t& actions, const ChamberBackdrop& backdrop );
		void remove( );

		// for the pictures; tests replace it. null: os::http_get.
		void set_transport( workshop::Pictures::transport_fn_t transport, void* context ) noexcept {
			m_pictures.set_transport( transport, context );
		}

		// picks the map to host, "workshop/<number>/<file>". false when it isn't on this PC.
		bool pick( const char* map );

		// no map any more: a download for it ends.
		void drop( );

		// the session changed. a guest's map is the host's.
		void follow( const lobby_state_t& lobby );

		// each frame while the lobby is open. true when the view changed.
		bool tick( float seconds, const lobby_state_t& lobby );

		// the guest's one press, and taking it back.
		bool get( );
		void cancel( );

		// starts the map in split screen.
		bool play_solo( );

		// after drop( ), once the screen shows none of them.
		void release_pictures( );

		// the lobby's status line, where a workshop map has something else to say.
		void write_status( const lobby_state_t& lobby, char* out, std::size_t size ) const;

		// the map picked or followed; empty without one.
		const char* map( ) const noexcept {
			return m_map.c_str( );
		}

		const char* behind( ) const noexcept {
			return m_pictures.behind( m_number );
		}

		const workshop_view_t& view( ) const noexcept {
			return m_view;
		}

		// for the screen's model.
		workshop_view_t& bound( ) noexcept {
			return m_view;
		}

	private:
		bool usable( ) const;
		void show( const std::string& map, std::uint64_t number, std::uint64_t item );
		void look( );
		void show_about( const workshop::map_t& map );
		void read_answer( float seconds );
		void read_download( );
		void take_picture( );
		void guide_partner( float seconds, const lobby_state_t& lobby );
		void follow_host( float seconds, const lobby_state_t& lobby );
		void write_note( );

		workshop_actions_t m_actions{ };
		workshop::Pictures m_pictures;
		workshop_view_t    m_view{ };

		// the map: its path as the session or the page names it, and what Steam said.
		std::string      m_map;
		std::uint64_t    m_number{ };
		workshop::map_t  m_about;
		workshop::item_t m_item;
		bool             m_asked{ };  // Steam's answer is still to come
		bool             m_changed{ };

		// the partner: what was told, and what it said last.
		float         m_next_report{ };
		std::int32_t  m_reported{ -1 };
		bool          m_told{ };  // the host named the map; the guest said it is ready
		std::uint32_t m_offers{ };
		bool          m_followed{ };  // the map is the host's
		std::int32_t  m_partner_percent{ -1 };
		bool          m_partner_stopped{ };
	};

}
