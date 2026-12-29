#pragma once

#include "component.h"
#include "modpacks.h"
#include "settings/settings_search.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the modpacks on Settings' Mods & modpacks page (mods/mods_screen.h, which owns the page): every modpack in its
// order, first wins, with its switch, Up and Down, Reload and Open folder. the keyboard works it as on Settings'
// list; Shift with Up or Down moves a modpack. game thread, when the page is used or a scan comes back.
namespace p2sr::modpacks {
	// one modpack as RML binds it (plain fields, fixed buffers).
	struct page_row_t {
		std::int32_t m_index;  // for toggle( index ), up( index ), down( index )
		bool         m_enabled;
		bool         m_first;
		bool         m_last;
		char         m_name[ 64 ];
		char         m_detail[ 96 ];   // what it holds
		char         m_error[ 256 ];   // why it, or part of it, isn't mounted
		char         m_warning[ 96 ];  // it is mounted, but not approved for runs
	};

	// the row for one modpack.
	void page_row( const pack_info_t& pack, page_row_t& row ) noexcept;

	// the line under the list on the modpacks left out for their names: the first few, long ones cut, how many
	// more there are, and what a name may have.
	std::string left_out_text( const std::vector< std::string >& names );

	// the line under the list on this many modpacks past its end.
	std::string not_shown_text( std::size_t count );

	struct page_sources_t {
		Ui*       m_ui;
		Modpacks* m_modpacks;

		// why the modpacks are off ("switched off for this client"), or null while they are on.
		const char* ( *m_off_reason )( void* context );
		void* m_context;
	};

	class ModpacksPage : public SelfAdding< ModpacksPage, Component > {
	public:
		static constexpr const char* model_name = "modpacks";
		static constexpr std::size_t max_rows{ 64 };

		// room for the longest left_out_text.
		static constexpr std::size_t max_left_out{ 2048 };

		ModpacksPage( );
		~ModpacksPage( ) override;

		void install( ) override;
		void remove( ) override;
		void follow( ) override;

		// makes its model and reads the modpack folder once; false when the UI refused any of it.
		bool install( const page_sources_t& sources );

		// show the modpacks' list and state again.
		void refresh( );

		bool toggle( std::size_t index );
		bool move( std::size_t index, int places );

		// the "Apply changes on their own" switch.
		void toggle_watch( );

		// shows the modpacks folder in the system's file manager.
		bool open_folder( );

		// a key while its rows have the keyboard (active). false for one that leaves them upwards, Up on the first row
		// and Home, which the list above takes.
		bool key( std::int32_t key, bool shift );

		// the keyboard's row: 0 "Apply changes on their own", then each modpack (its index + 1). shown puts the ring on
		// it. its rows have the keyboard from then on, until release.
		void focus( std::int32_t row, bool shown );
		void release( );

		bool active( ) const noexcept {
			return m_active;
		}

		std::int32_t focused( ) const noexcept {
			return m_focus;
		}

		// its rows for the page's search, in the page's section with this place and label.
		void search_entries( std::int32_t section, const char* label, settings::search_add_fn_t add, void* sink ) const;

		const page_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

		// how many are on.
		const char* summary( ) const noexcept {
			return m_status;
		}

		// the lines under the list, empty while they don't show.
		const char* left_out( ) const noexcept {
			return m_has_left_out ? m_left_out : "";
		}

		const char* not_shown( ) const noexcept {
			return m_has_not_shown ? m_not_shown : "";
		}

	private:
		bool bind_model( );
		void bind_events( model_binder_t& bind );
		void refresh_notes( );

		void move_up( std::size_t index );
		void move_down( std::size_t index );
		void reload( );

		// the keys on the load order's rows.
		void move_focus( std::int32_t key, bool shift );
		void switch_focused( std::int32_t key );

		page_sources_t m_sources{ };
		ui_model_t     m_model{ invalid_model };

		// max_rows of each, made once by install, on the heap: the Client that holds the page is half a
		// megabyte already.
		std::vector< page_row_t >  m_rows;
		std::vector< std::string > m_names;  // the modpack each row shows
		std::size_t                m_count{ };

		char         m_status[ 64 ]{ };
		char         m_notice[ 256 ]{ };
		char         m_folder[ 260 ]{ };
		bool         m_busy{ };
		bool         m_watch{ };  // "Apply changes on their own"
		std::int32_t m_focus{ };
		bool         m_focus_shown{ };
		bool         m_active{ };  // its rows have the keyboard

		// the lines under the list. one that goes keeps its text, to fade out with.
		bool m_has_left_out{ };
		bool m_has_not_shown{ };
		char m_left_out[ max_left_out ]{ };
		char m_not_shown[ 96 ]{ };
	};
}
