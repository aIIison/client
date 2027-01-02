#pragma once

#include "elements/row_window.h"
#include "menus/chamber_backdrop.h"
#include "menus/return_watch.h"
#include "menus/screen.h"
#include "workshop/map_about.h"
#include "workshop/workshop_maps.h"
#include "workshop/workshop_pictures.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Workshop page the main menu opens: single player maps to find, download and play, in four lists with a search,
// and a card for the marked one. SteamLists, SteamDetails, LocalMaps and MapDownload have what it shows, and it votes and
// subscribes only when the player presses that. While it is closed no frame reaches it. Everything on the game thread.
namespace p2sr::workshop {
	class WorkshopScreen : public Screen< WorkshopScreen > {
	public:
		// -- installing --

		static constexpr const char* screen_id = "workshop";

		// the rows bound at once: those in view, and a few on either side of them.
		static constexpr std::int32_t row_capacity{ 32 };

		// how long the list and the marked map rest before Steam is asked, and the search field after a letter.
		static constexpr float rest_seconds{ 0.15f };
		static constexpr float typing_seconds{ 0.3f };

		WorkshopScreen( );
		~WorkshopScreen( ) override;

		void install( ) override;
		void remove( ) override;

		// for the pictures' files; tests replace it. before the first open( ).
		void set_picture_transport( Pictures::transport_fn_t transport, void* context ) noexcept {
			m_pictures.set_transport( transport, context );
		}

		// -- opening and closing --

		// at the list it last showed, or at the maps on this PC while Steam's are missing. a download goes on when it
		// closes.
		bool open( );

		// right after a map started here was told to end: the page opens over the main menu, with the list, the search and
		// the marked map it had. false when it can't.
		bool open_after_leaving( );

		// over the pause menu of a map, with what it had when that map started, but only the maps for as many players as
		// the session has. it closes when the pause ends, and what is played there tells went_on once it starts.
		bool open_over_map( players_t players );

		// -- the map started from here --

		// whether this is the map Play started last.
		bool played( const char* map ) const noexcept;

		// the one after it in the list for as many players. null at the list's end; more: Steam has more maps, which only the open page asks for.
		const map_t* next( bool& more ) const noexcept;

		// this map of the list was started instead, so it is the marked one when the page comes back.
		void went_on( const char* map );

		// starts one, once the pre-run check has let it go: from the page, or after another map.
		bool start_map( const char* map, const char* );
		bool start_next_map( const char* map, const char* );

		// -- what it is told --

		// the answer to a list it asked for. one to an older request is dropped.
		void show_answer( answer_t answer );

		// the maps on this PC, or their names, changed: the rows shown get them where they are, and On this PC the new ones.
		void update_maps( std::vector< map_t > here );

		void set_subscribed( std::uint64_t item, bool subscribed );
		void set_vote( std::uint64_t item, vote_t vote );

		// the name of a map's author, or of someone who commented.
		void set_author( std::uint64_t author, const std::string& name );

		// what SteamDetails was asked for.
		void show_details( map_details_t details );
		void show_comments( map_comments_t comments );
		void fail_details( std::uint64_t item );

		void tell_deleted( bool deleted );
		void warn( const char* text );

		// -- what the player does --

		// the arrows, Page and Home/End move through the rows and the lists; Enter plays, P picks for how many players, D downloads or cancels,
		// S subscribes, T and Shift+T vote, Delete deletes (again to confirm), R tries a list again that failed, Escape
		// cancels a deletion or goes back. in the search field only Up, Down, the page keys, Enter and Escape act.
		void key( std::int32_t key, bool shift = false );

		void show_list( list_t list );
		void show_players( players_t players );
		void search( const char* text );
		void mark( std::int32_t row );

		// a map that isn't on this PC is downloaded first, and starts then if the page is still open.
		void play( );
		void download( );
		void cancel_download( );
		void subscribe( );
		void vote( vote_t vote );

		// the card's button for the map's file: Delete while it is on this PC, else Download.
		void press_file( );

		// one step: ask, then delete. for a map in the game's folder the second one opens that folder.
		void request_delete( );
		void cancel_delete( );

		// asks again for a list that couldn't be loaded.
		void retry( );

		// -- what it shows --

		// a row as the document binds it.
		struct row_t {
			std::int32_t m_row;  // its place in the list
			char         m_name[ 128 ];
			char         m_author[ 64 ];
			char         m_state[ 32 ];  // "On this PC", "34%" while it downloads
			char         m_pb[ 24 ];
			char         m_picture[ 48 ];
			bool         m_coop;
			bool         m_pictured;  // else m_picture is an old one that fades out
		};

		// the marked map's card, as the document binds it.
		struct card_t {
			char         m_name[ 256 ];
			char         m_author[ 128 ];
			char         m_pb[ 24 ];
			char         m_size[ 24 ];
			char         m_picture[ 48 ];
			bool         m_pictured;
			bool         m_coop;
			bool         m_here;   // on this PC
			bool         m_ours;   // the client's own, so it can be deleted
			bool         m_known;  // its page on the Workshop is known, so it takes votes
			bool         m_subscribed;
			std::int32_t m_vote;  // vote_t
		};

		// the download that runs, whichever map is marked, as the document binds it.
		struct progress_t {
			bool         m_running;
			char         m_name[ 128 ];
			char         m_text[ 64 ];  // "12.4 MB of 36.5 MB"
			std::int32_t m_percent;
		};

	private:
		// workshop_account.cpp: what needs the player's Steam account: subscribing, voting, a map's details.
		// workshop_list.cpp: asking for a list, and the search. workshop_start.cpp: starting a map.
		// workshop_view.cpp: what the page shows.

		list_t list( ) const noexcept {
			return static_cast< list_t >( m_list );
		}

		players_t players( ) const noexcept {
			return static_cast< players_t >( m_players );
		}

		// null without such a row.
		const map_t* map( std::int32_t row ) const noexcept;

		// install( )'s steps.
		void bind_values( model_binder_t& bind ) override;
		void bind_list( model_binder_t& bind );
		void bind_card( model_binder_t& bind );
		void bind_events( model_binder_t& bind );

		// what the document's events send.
		void pick_list( std::int32_t list );
		void pick_players( std::int32_t players );
		void focus_search( std::int32_t focused );
		void scroll( std::int32_t first );
		void press_vote( std::int32_t vote );

		// opens over a map or the menu; held: with the list it still has.
		bool show( bool over_map, bool held );
		void prepare( bool again ) override;
		void on_returned( );
		bool overtaken( const frame_event_t& event ) const;
		void show_again( );
		void frame( const frame_event_t& event ) override;

		// the pictures stay until the page has faded out.
		void closing( ) override;
		void fade_out( const frame_event_t& event );
		void free_pictures( );
		bool rested( float& rest, float seconds ) noexcept;
		bool watch_download( );
		void read_missing( );

		// the list.
		void   ask_list( );
		void   ask_page( std::int32_t page );
		bool   send( const request_t& request );
		void   ask_more( );
		void   tick_lists( float seconds );
		void   stop_lists( );
		void   complete( std::vector< map_t >& maps ) const;
		void   find( );
		void   set_mark( std::int32_t row );
		void   move_mark( std::int32_t step );
		void   show_mark( );
		void   start( const char* file );
		map_t* held( std::uint64_t id ) noexcept;

		std::int32_t row_of( const std::string& file ) const noexcept;

		// the marked map's file.
		bool delete_from_disk( std::uint64_t number );
		bool open_folder( std::uint64_t number ) const;

		// starting a map, or another one from the pause menu of a map.
		bool        play_map( const char* map );
		bool        change_map( const char* map );
		const char* change_problem( const char* map ) const;

		// the player's PB in ticks; no_time without one.
		std::int32_t pb( const map_t& map ) const;

		// the values the document shows.
		void write_rows( );
		void write_row( const map_t& map, row_t& row ) const;
		void write_card( );
		void write_backdrop( );
		void write_progress( );
		void write_subtitle( );
		void write_note( const char* problem );
		void want_pictures( );

		// every value, with the marked map's picture behind them.
		void publish_all( );
		void publish_rows( );
		void notify( const char* text, toast_t kind );

		bool downloading( ) const noexcept {
			return m_download.m_state == download_t::state_t::running;
		}

		bool asks_steam( const map_t* map );
		void read_vote( );
		void read_details( );

		bool offline( ) const noexcept {
			return m_missing[ 0 ] != '\0';
		}

		bool m_over_map{ };
		bool m_held{ };  // it opens with the list it still has

		// the list held, and the indexes of the maps the search leaves.
		std::vector< map_t >       m_maps;
		std::vector< std::size_t > m_found;
		std::uint32_t              m_request{ };  // the last one's number
		std::int32_t               m_page{ };     // the last one's page
		bool                       m_asking{ };
		bool                       m_more{ };
		bool                       m_more_failed{ };  // the next page waits for a scroll

		// what waits for the player to rest: seconds left; 0 or less: nothing waits. at_once is over with the next frame.
		static constexpr float at_once{ 1e-6f };

		float m_search_rest{ };
		float m_picture_rest{ };
		float m_card_rest{ };

		// closed: seconds until its picture is gone from the display.
		float m_fade_rest{ };

		// the download, and the map that starts once it is there; 0 for none.
		download_t    m_download{ };
		std::uint64_t m_play_after{ };

		// the map Play started last, and the way back from it.
		std::string m_played;
		ReturnWatch m_return;

		Pictures m_pictures;

		// bound: the lists.
		std::int32_t                      m_list{ };
		std::int32_t                      m_players{ };
		char                              m_search[ 64 ]{ };
		bool                              m_searching{ };  // the field has the focus; not bound
		char                              m_subtitle[ 64 ]{ };
		char                              m_missing[ 128 ]{ };
		char                              m_note[ 160 ]{ };
		bool                              m_empty{ };
		bool                              m_failed{ };  // Steam or its answer is missing: Retry shows
		std::int32_t                      m_turn{ };    // counts up when the rows are other ones altogether
		std::array< row_t, row_capacity > m_rows{ };
		std::size_t                       m_row_count{ };

		// bound: the window of rows.
		std::int32_t m_total{ };
		std::int32_t m_first{ };
		std::int32_t m_capacity{ row_capacity };
		std::int32_t m_marked{ -1 };
		std::int32_t m_serial{ };  // counts up to scroll to the marked row

		// bound: the card and the download. the marked map by its number: a search moves its row.
		std::uint64_t m_marked_id{ };
		card_t        m_card{ };
		MapAbout      m_about;
		bool          m_confirm{ };
		progress_t    m_progress{ };

		// bound: the marked map's picture behind the page.
		ChamberBackdrop m_backdrop;
	};
}
