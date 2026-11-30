#pragma once

#include "boards/demo_watch.h"
#include "chamber_backdrop.h"
#include "events.h"
#include "store.h"
#include "ui.h"
#include "screen_shared.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Demos screen the main menu opens: every recorded demo in the store's
// demo index, newest first, filtered by map and to PBs only. Play plays one
// and the screen comes back when the demo ends; Delete asks first, and a PB
// demo asks twice. What it does to the game and the files goes through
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

	// one demo row, as RML binds it.
	struct demo_row_t {
		std::int32_t m_index;  // into the screen's index, which pick( ) takes
		char         m_map[ 64 ];
		char         m_category[ 24 ];
		char         m_time[ 24 ];  // "1:35.13", or "Reset"
		char         m_date[ 24 ];  // "2026-11-29 14:03", UTC like the file names
		char         m_size[ 16 ];  // "2.4 MB", or "Missing"
		bool         m_pb;
		bool         m_missing;
	};

	// "812 KB", "2.4 MB", "1.1 GB"; "Missing" for missing_file.
	void format_size( std::int64_t bytes, char* buffer, std::size_t size ) noexcept;

	// "2026-11-29 14:03" in UTC.
	void format_date( std::int64_t unix_time, char* buffer, std::size_t size ) noexcept;

	// the map's name for people ("Portal Carousel"), else the file name.
	const char* map_display_name( const char* map ) noexcept;

	// what a demo of this map is: "Challenge mode" or "Coop" for a chamber,
	// else "Other". The index keeps no category, so it comes from the map.
	const char* demo_category( const char* map ) noexcept;

	// true for a demo of an attempt that was reset (its name ends in _reset.dem).
	bool reset_demo( const char* file ) noexcept;

	// the rows of index (newest first) that pass the filters: map (null or
	// empty for every map) and PBs only. sizes holds each entry's file
	// size, missing_file when it isn't there. returns the row count.
	std::size_t build_rows( const demo_t* index, const std::int64_t* sizes, std::size_t count, const char* map, bool pbs_only, demo_row_t* rows, std::size_t capacity );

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

		void set_badge( const char* text, bool legal );

		// keyboard: Up/Down the demo, Left/Right the map filter, P PBs only,
		// Enter plays, Delete deletes (again to confirm), O opens the folder,
		// Escape cancels a confirm or goes back to the menu.
		void key( std::int32_t key );

		void select( std::int32_t index );
		// the map filter: -1 every map, else into maps( ).
		void select_map( std::int32_t map );
		void set_pbs_only( bool pbs_only );
		bool play( );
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

		const demo_t& demo( std::int32_t index ) const noexcept {
			return m_index[ static_cast< std::size_t >( index ) ];
		}

	private:
		void read_index( );
		void build( );
		void publish( );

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
		char                      m_map_label[ 64 ]{ };
		bool                      m_pbs_only{ };
		std::int32_t              m_selected{ -1 };  // into the index
		std::int32_t              m_confirm{ };      // confirm_t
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
	};
}
