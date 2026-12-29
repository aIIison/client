#pragma once

#include "boards/demo_watch.h"
#include "menus/chamber_backdrop.h"
#include "elements/dropdown.h"
#include "events.h"
#include "store.h"
#include "ui.h"
#include "ui_bind.h"
#include "menus/screen_shared.h"
#include "demos/demo_rows.h"
#include "demos/stamp_summary.h"
#include "workshop/map_names.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Demos screen the main menu opens: every recorded demo in the store's demo index, sorted by a column and
// filtered, with a card for the selected one: Play, rename, Delete and what its file says of itself. Built when it
// opens; while it is closed no frame reaches it. Everything on the game thread.
namespace p2sr::demos {
	// the most demos the screen lists, the newest. there may be more: a full game run has about 60 and counts as one
	// of the 100 that are kept.
	inline constexpr std::size_t max_listed{ 512 };

	// the card's verification lines that a read left empty get the em dash, so none is ever blank.
	void fill_missing_lines( stamp_summary_t& summary ) noexcept;

	// what the screen asks of the client.
	struct demos_actions_t {
		// play a demo file, by its absolute path; title names it for the playback controls.
		bool ( *m_play )( void* context, const char* path, const char* title );

		boards::play_problem_fn_t m_play_problem;

		// delete a demo, or the whole run it is of: the files and their index rows. false when any of them is left.
		bool ( *m_delete )( void* context, const char* file );

		// show the demos folder in the system's file manager. may be null: the screen then has no Open folder.
		bool ( *m_open_folder )( void* context, const char* folder );

		void* m_context;
	};

	class DemosScreen {
	public:
		// -- installing --

		static constexpr const char* screen_id  = "demos";
		static constexpr const char* model_name = "demos";
		static constexpr const char* document   = "screens/demos/demos.rml";

		// the frames a played demo may take to start before the screen gives up on it and comes back (loads don't
		// count).
		static constexpr std::int32_t start_frames = boards::DemoWatch::start_frames;

		struct sources_t {
			Ui*             m_ui;
			Store*          m_store;   // may be null: the list is empty
			Events*         m_events;  // may be null: it never closes by itself and doesn't come back after a demo
			const char*     m_folder;  // <user data>/demos, which the index's files are relative to
			demos_actions_t m_actions;

			workshop::map_names_t m_names{ };
		};

		// the map filter as the dropdown template binds it (row.id, row.value).
		struct map_row_t {
			std::int32_t m_id;
			char         m_value[ workshop::max_shown_name ];
		};

		// the confirm step Delete is at.
		enum class confirm_t : std::int32_t {
			none,
			ask,     // "Delete this demo?", or for a run's "Delete all demos of this run?"
			ask_pb,  // a PB: "This is a personal best demo. Delete it anyway?"
		};

		DemosScreen( ) = default;
		~DemosScreen( );
		DemosScreen( const DemosScreen& )            = delete;
		DemosScreen& operator=( const DemosScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: it doesn't open, and closes at its next frame if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// -- opening and closing --

		// reads the index and the files' sizes again.
		bool open( );
		void close( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// true while a demo started here plays: the screen comes back after it.
		bool waiting( ) const noexcept {
			return m_watch.waiting( );
		}

		void set_badge( const run_mode::badge_t& badge );

		// -- what the player does --

		// the keyboard: the arrows, Page and Home/End keys move the selection and the map filter; M opens the map list,
		// S and Shift+S sort, P shows PBs only, Enter plays, Delete deletes (again to confirm), F2 renames, O opens the
		// folder, Escape goes back. in the search field only Up, Down, the page keys, Enter and Escape act.
		void key( std::int32_t key, bool shift = false );

		void select( std::int32_t index );

		// the map filter: -1 every map, else into maps( ).
		void select_map( std::int32_t map );
		void set_pbs_only( bool pbs_only );
		void search( const char* text );

		// sorts by a column; the column it already sorts by turns around.
		void sort_by( sort_t sort );

		// the screen goes away while the demo plays.
		bool play( );

		// renames the selected demo's file, keeping its folder; an empty name or the same one changes nothing. false
		// when it didn't.
		bool rename( const char* name );

		// one step: ask, ask again for a PB, then delete. a run's demo takes all the others of the run along.
		void request_delete( );
		void cancel_delete( );
		bool open_folder( );

		// plays any demo of the index by its file name, open or not (the console command), and selects a listed one.
		// false when the index doesn't hold it or it couldn't play.
		bool play_file( const char* file );

		// -- what it shows --

		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

		sort_t sort( ) const noexcept {
			return static_cast< sort_t >( m_sort );
		}

		bool descending( ) const noexcept {
			return m_descending;
		}

		confirm_t confirm( ) const noexcept {
			return static_cast< confirm_t >( m_confirm );
		}

		const demo_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_row_count;
		}

		// how many demos and personal bests it lists, and that it is only the newest when the index has more.
		const char* subtitle( ) const noexcept {
			return m_subtitle;
		}

		// the maps that have demos, in game order.
		const std::vector< std::string >& maps( ) const noexcept {
			return m_maps;
		}

		// the map filter's list; its one row's id is 0.
		Dropdown& map_list( ) noexcept {
			return m_map_list;
		}

		const demo_t& demo( std::int32_t index ) const noexcept {
			return m_index[ static_cast< std::size_t >( index ) ];
		}

	private:
		// demos_screen_files.cpp: renaming and deleting a demo, and opening its folder.

		void bind_values( model_binder_t& bind );
		void bind_card( model_binder_t& bind );
		void bind_map_list( model_binder_t& bind );
		void bind_events( model_binder_t& bind );

		// what the document's events call.
		void focus_search( std::int32_t focused );  // while it has the focus, letters are its own
		void sort_column( std::int32_t column );
		void show_pbs_only( std::int32_t on );
		void start_rename( );  // F2: the name field gets the focus
		void leave_rename( );  // it lost it: F2 can put it back

		// what the map list calls; it has one row, so the row is never looked at.
		bool fill_maps( std::int32_t row, Dropdown& list ) const;
		void pick_map( std::int32_t row, std::size_t entry );

		// plays a demo of the index, listed or not.
		bool play_demo( const demo_t& chosen );

		// what the watch and the game's frames call.
		bool play_path( const char* path, const char* title );
		void on_frame( const frame_event_t& event );

		// the index as the store has it now, and what of it is listed: the newest, with their files' sizes and maps.
		void read_index( );
		void list_newest( );
		void list_maps( );

		// a demo's file in bytes, missing_file without one.
		std::int64_t file_size( const demo_t& demo ) const;

		// everything shown, from the index.
		void build( );
		void write_subtitle( );
		void write_card( );
		void read_stamp( );
		void publish( );

		void        set_selected( std::int32_t index );  // -1: none
		void        move_selection( std::int32_t step );
		std::size_t selected_row( ) const noexcept;  // m_row_count when it isn't listed
		void        drop_deleted( );                 // what a delete took, and the next row is selected
		void        ask( confirm_t step ) noexcept;

		bool name_taken( const char* file, std::size_t except ) const;

		// a toast.
		void notify( const char* text, toast_t kind );

		// says why the name can't be, and shows the old one again.
		bool refuse_rename( const char* why );

		std::atomic_bool m_enabled{ true };

		sources_t   m_sources{ };
		std::string m_folder;
		ui_model_t  m_model{ invalid_model };
		bool        m_open{ };
		bool        m_installed{ };

		// a demo played from here: the screen comes back once it ended (boards/demo_watch.h).
		boards::DemoWatch m_watch;

		// the index as it was read at open; the first m_index_count are listed, with each file's size and their maps.
		std::vector< demo_t >       m_index;
		std::size_t                 m_index_count{ };
		std::vector< std::int64_t > m_sizes;
		std::vector< std::string >  m_maps;

		// bound: the list, its filters and its order.
		char                      m_subtitle[ 96 ]{ };
		std::vector< demo_row_t > m_rows;
		std::size_t               m_row_count{ };
		std::int32_t              m_total{ };
		std::int32_t              m_map_filter{ -1 };
		map_row_t                 m_map_row{ };  // the map list's one row: id 0, the filter's name
		std::size_t               m_map_row_count{ 1 };
		Dropdown                  m_map_list;
		bool                      m_pbs_only{ };
		char                      m_search[ 64 ]{ };
		bool                      m_searching{ };  // the search field has the focus
		std::int32_t              m_sort{ static_cast< std::int32_t >( sort_t::date ) };
		bool                      m_descending{ true };

		// bound: the selected demo's card.
		std::int32_t   m_selected{ -1 };  // into the index
		std::int32_t   m_confirm{ };      // confirm_t
		bool           m_can_open_folder{ };
		char           m_rename[ max_demo_name + 8 ]{ };  // the demo's name, as the field shows it
		bool           m_rename_focus{ };                 // F2 put the focus in the name field
		char           m_name[ workshop::max_shown_name ]{ };
		char           m_file[ max_store_path ]{ };
		char           m_category[ 40 ]{ };
		char           m_time[ 24 ]{ };
		char           m_date[ 24 ]{ };
		char           m_size[ 16 ]{ };
		bool           m_pb{ };
		bool           m_in_run{ };  // one of a run's: Delete takes the whole run
		bool           m_missing{ };
		screen_badge_t m_badge;

		ChamberBackdrop m_backdrop;  // the selected demo's map

		// the selected demo's verification data, read on a worker.
		StampReader     m_stamp_reader;
		std::string     m_stamp_path;  // what it was asked for
		stamp_summary_t m_stamp{ };
	};
}
