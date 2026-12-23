#pragma once

#include "boards/demo_watch.h"
#include "menus/chamber_backdrop.h"
#include "elements/dropdown.h"
#include "events.h"
#include "store.h"
#include "ui.h"
#include "ui_bind.h"
#include "menus/screen_shared.h"
#include "demos/stamp_summary.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Demos screen the main menu opens: every recorded demo in the store's
// demo index, newest first or sorted by a column, filtered by map, by a
// search and to PBs only. Play plays one and the screen comes back when the
// demo ends; Delete asks first, and a PB demo asks twice; the card's name
// field renames the file. What it does to the game and the files goes through
// demos_actions_t, which the client provides. Built when it opens (it reads
// each file's size then); while it is closed no frame reaches it. Coming
// back after a demo is the shared watch flow (boards/demo_watch.h).
// Everything on the game thread.
namespace p2sr::demos {
	// the most demos the screen lists: the default keeps 100 that aren't PBs,
	// and PBs come on top.
	inline constexpr std::size_t max_listed{ 512 };

	// a demo's file size for a missing file.
	inline constexpr std::int64_t missing_file{ -1 };

	// the longest name the card's field takes, without its ".dem".
	inline constexpr std::size_t max_demo_name{ 96 };

	// one demo row, as RML binds it.
	struct demo_row_t {
		std::int32_t  m_index;  // into the screen's index, which pick( ) takes
		char          m_map[ 64 ];
		char          m_category[ 24 ];
		char          m_time[ 24 ];  // "1:35.13", or "Reset"
		char          m_date[ 24 ];  // "2026-11-29 14:03", UTC like the file names
		char          m_size[ 16 ];  // "2.4 MB", or "Missing"
		bool          m_pb;
		bool          m_missing;
		std::uint32_t m_map_order;  // not shown: the map's place in the game, for sorting
	};

	// what the rows are cut down to. map null or empty is every map, search
	// null or empty everything; a search matches the map's name, its file
	// name, the category or the demo's file name, ignoring case.
	struct row_filter_t {
		const char* m_map;
		bool        m_pbs_only;
		const char* m_search;
	};

	// the column the rows are sorted by, in the order of the table's heads.
	enum class sort_t : std::int32_t {
		map,       // game order
		category,  // challenge mode, coop, other
		time,      // resets last either way
		date,
		size,  // a missing file counts as the smallest
		count,
	};

	// the order a column sorts in when it is picked: newest and largest
	// first, the rest from the top.
	bool sorts_descending( sort_t sort ) noexcept;

	// the map's name for people ("Portal Carousel"), else the file name.
	const char* map_display_name( const char* map ) noexcept;

	// what a demo of this map is: "Challenge mode" or "Coop" for a chamber,
	// else "Other". The index keeps no category, so it comes from the map.
	const char* demo_category( const char* map ) noexcept;

	// the rows of index (newest first) that pass the filter, in the index's
	// order. sizes holds each entry's file size, missing_file when it isn't
	// there. returns the row count.
	std::size_t build_rows( const demo_t* index, const std::int64_t* sizes, std::size_t count,
	                        const row_filter_t& filter, demo_row_t* rows, std::size_t capacity );

	// sorts built rows by a column; rows that tie keep the index's order.
	void sort_rows( demo_row_t* rows, std::size_t count, const demo_t* index, const std::int64_t* sizes, sort_t sort,
	                bool descending ) noexcept;

	// the name the card's field shows for a file: its own name without the
	// folder and ".dem".
	void demo_name( const char* file, char* buffer, std::size_t size ) noexcept;

	// the file a rename makes: name (spaces around it and a ".dem" it ends
	// with dropped) in the folder file is in, with ".dem". false for a name
	// a file can't have: empty, starting with a dot, ending with one,
	// longer than max_demo_name, or with a path separator, a control
	// character or any of :*?"<>|.
	bool rename_target( const char* file, const char* name, char* target, std::size_t size ) noexcept;

	// the card's verification lines that a read left empty get the em dash,
	// so none is ever blank.
	void fill_missing_lines( stamp_summary_t& summary ) noexcept;

	// what the screen asks of the client. open_folder may be null: the
	// screen then has no Open folder.
	struct demos_actions_t {
		// play a demo file, by its absolute path; title names it for the
		// playback controls.
		bool ( *m_play )( void* context, const char* path, const char* title );
		// delete a demo: its file and its index row.
		bool ( *m_delete )( void* context, const char* file );
		// show the demos folder in the system's file manager.
		bool ( *m_open_folder )( void* context, const char* folder );
		void* m_context;
	};

	class DemosScreen {
	public:
		static constexpr const char* screen_id  = "demos";
		static constexpr const char* model_name = "demos";
		static constexpr const char* document   = "screens/demos/demos.rml";

		// the frames a played demo may take to start before the screen gives
		// up on it and comes back (loads don't count).
		static constexpr std::int32_t start_frames = boards::DemoWatch::start_frames;

		struct sources_t {
			Ui*             m_ui;
			Store*          m_store;   // may be null: the list is empty
			Events*         m_events;  // may be null: it never closes by itself and doesn't come back after a demo
			const char*     m_folder;  // <user data>/demos, which the index's files are relative to
			demos_actions_t m_actions;
		};

		// the map filter as the dropdown template binds it (row.id, row.value).
		struct map_row_t {
			std::int32_t m_id;
			char         m_value[ 64 ];
		};

		// the confirm step Delete is at.
		enum class confirm_t : std::int32_t {
			none,
			ask,     // "Delete this demo?"
			ask_pb,  // a PB demo: "It's a personal best. Delete it anyway?"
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

		// keyboard: Up/Down, Page Up/Down, Home/End the demo, Left/Right the
		// map filter, M the map list, S the next sort column and Shift+S the
		// other way, P PBs only, Enter plays, Delete deletes (again to
		// confirm), F2 renames, O opens the folder, Escape cancels a confirm
		// or goes back to the menu. While the search field has the focus,
		// only Up and Down, the page keys, Enter and Escape act.
		void key( std::int32_t key, bool shift = false );

		void select( std::int32_t index );
		// the map filter: -1 every map, else into maps( ).
		void select_map( std::int32_t map );
		void set_pbs_only( bool pbs_only );
		void search( const char* text );
		// sorts by a column; the column it already sorts by turns around.
		void sort_by( sort_t sort );
		bool play( );
		// renames the selected demo's file, keeping its folder; an empty
		// name or the same one changes nothing. false when it didn't.
		bool rename( const char* name );
		// one step: ask, ask again for a PB, then delete.
		void request_delete( );
		void cancel_delete( );
		bool open_folder( );

		// selects a demo by file name and plays it, open or not (the console
		// command); false for a file the index doesn't hold.
		bool play_file( const char* file );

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
		void bind_values( model_binder_t& bind );
		void bind_map_list( model_binder_t& bind );
		void bind_events( model_binder_t& bind );

		// the name field lost the focus: F2 can put it back.
		void leave_rename( );
		// says why the name can't be, and shows the old one again.
		bool refuse_rename( const char* why );

		// what the document's events and the map list call.
		bool        fill_maps( std::int32_t, Dropdown& list ) const;
		void        focus_search( std::int32_t focused );  // while it has the focus, letters are its own
		void        sort_column( std::int32_t column );
		void        show_pbs_only( std::int32_t on );
		static void on_key( void* context, const char* const* arguments, std::size_t count );

		void read_index( );
		void build( );
		void publish( );
		void move_selection( std::int32_t step );

		static void on_frame( void* context, const frame_event_t& event );

		std::atomic_bool m_enabled{ true };

		sources_t   m_sources{ };
		std::string m_folder;
		ui_model_t  m_model{ invalid_model };
		bool        m_open{ };
		bool        m_installed{ };

		// a demo played from here: the screen comes back once it ended.
		boards::DemoWatch m_watch;

		// the index as it was read at open, with each file's size, and the
		// maps in it.
		std::vector< demo_t >       m_index;
		std::vector< std::int64_t > m_sizes;
		std::size_t                 m_index_count{ };
		std::vector< std::string >  m_maps;

		// bound values.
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
		char                      m_rename[ max_demo_name + 8 ]{ };  // the selected demo's name, as the field shows it
		bool                      m_rename_focus{ };                 // F2 put the focus in the name field
		std::int32_t              m_selected{ -1 };                  // into the index
		std::int32_t              m_confirm{ };                      // confirm_t
		bool                      m_can_open_folder{ };
		char                      m_subtitle[ 96 ]{ };
		char                      m_name[ 64 ]{ };
		char                      m_file[ max_store_path ]{ };
		char                      m_category[ 24 ]{ };
		char                      m_time[ 24 ]{ };
		char                      m_date[ 24 ]{ };
		char                      m_size[ 16 ]{ };
		bool                      m_pb{ };
		bool                      m_missing{ };
		screen_badge_t            m_badge;
		ChamberBackdrop           m_backdrop;  // the selected demo's map

		// the selected demo's verification data, read on a worker.
		StampReader     m_stamp_reader;
		std::string     m_stamp_path;  // what it was asked for
		stamp_summary_t m_stamp{ };
	};
}
