#pragma once

#include "share_code.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// the Share panel of the HUD layout editor and the trigger editor (#616),
// one implementation for both. Its markup is the p2sr-share-panel template
// (ui/screens/share/share_panel.rml), bound into the editor's own data model
// next to the editor's values. Export names what the editor shows and puts
// its code on the clipboard or saves it as a file in <user data>/shared.
// Import reads a code from the clipboard or one of those files: the editor
// previews it at once (the HUD shows the layout, the world the set's
// zones), the panel says what it holds and lets the player name it, Import
// keeps it and Cancel puts back what was there. A code that can't be used
// is refused with a sentence that says why, and nothing changes. Nothing
// here runs per frame. Everything on the game thread.
namespace p2sr::share {
	// what the editor holding the panel does for it. every pointer is needed.
	struct panel_actions_t {
		// the name of what the editor shows: the export's first name.
		void ( *m_name )( void* context, std::string& name );
		// what the editor shows as a payload, named name; false with the
		// reason the player reads.
		bool ( *m_export )( void* context, const std::string& name, std::string& payload, std::string& error );
		// shows a payload instead of what the editor showed. false with the
		// reason the player reads when it can't be used, and nothing
		// changes; else name is its name and summary what it holds.
		bool ( *m_preview )( void* context, const std::string& payload, std::string& name, std::string& summary, std::string& error );
		// keeps what is previewed, under name; false with the reason.
		bool ( *m_keep )( void* context, const std::string& name, std::string& error );
		// drops what is previewed: what the editor showed before comes back.
		void ( *m_drop )( void* context );
		// a side opens, so the editor can put away what the panel would
		// cover; may be null.
		void ( *m_opening )( void* context );
		void* m_context;
	};

	// the panel's two sides; closed while it doesn't show.
	enum class panel_mode_t : std::int32_t {
		closed,
		exporting,
		importing,
	};

	// a shared file the import side lists.
	struct file_row_t {
		std::int32_t m_index;
		char         m_name[ 64 ];
	};

	class SharePanel {
	public:
		// the files listed at most, newest first.
		static constexpr std::size_t max_files{ 6 };

		struct sources_t {
			Ui*          m_ui;
			ui_model_t   m_model;  // the editor's
			kind_t       m_kind;
			std::int32_t m_version;    // the payload format this build writes and reads
			const char*  m_user_data;  // null: no files

			// the clipboard and the file manager; null for the OS's
			// (os/shell.h). the tests hand in their own.
			bool ( *m_copy )( const char* text );
			bool ( *m_paste )( std::string& text );
			bool ( *m_show_folder )( const char* path );

			panel_actions_t m_actions;
		};

		SharePanel( )                              = default;
		SharePanel( const SharePanel& )            = delete;
		SharePanel& operator=( const SharePanel& ) = delete;

		// binds the panel's values (share_*) and events into the editor's
		// model; false when the UI refused any. The model must outlive it.
		// the events are share('verb') for act, share_rename(value) for
		// set_name and share_file(index) for open_file.
		bool bind( const sources_t& sources );
		void unbind( );

		// what a button asks: "toggle" (the export side, or closed), "export",
		// "import", "close", "copy", "save", "paste", "keep" or "folder".
		// false for another verb, or when what it asks failed.
		bool act( const char* verb );

		// opens a side, or switches to it; an import being previewed is
		// dropped first. close drops it too.
		void open( panel_mode_t mode );
		void close( );

		panel_mode_t mode( ) const noexcept {
			return static_cast< panel_mode_t >( m_mode );
		}

		bool showing( ) const noexcept {
			return m_mode != static_cast< std::int32_t >( panel_mode_t::closed );
		}

		// the name field: the export's name, or the import's before it is kept.
		void set_name( const char* name );

		const char* name( ) const noexcept {
			return m_name;
		}

		// export: the code onto the clipboard, or into a file.
		bool copy( );
		bool save( );

		// import: a code from the clipboard, a listed file (its index), or
		// text handed in (what both read). previews it when it can be used.
		bool paste( );
		bool open_file( std::size_t index );
		bool load( const std::string& text );

		// keeps the import previewed under the name, and closes.
		bool keep( );

		// shows <user data>/shared in the file manager.
		bool show_folder( );

		// while it shows the panel takes every key: Escape closes it, Enter
		// keeps an import that is ready. false while it is closed.
		bool key( std::int32_t key );

		// what the panel says: done, or why not (failed).
		const char* note( ) const noexcept {
			return m_note;
		}

		bool failed( ) const noexcept {
			return m_failed;
		}

		// an import is previewed and can be kept; what it holds.
		bool ready( ) const noexcept {
			return m_ready;
		}

		const char* summary( ) const noexcept {
			return m_summary;
		}

		// the last code made, for the tests.
		const std::string& code( ) const noexcept {
			return m_code;
		}

		std::size_t file_count( ) const noexcept {
			return m_file_count;
		}

		// for the tests: their own clipboard in place of the bound one, so a
		// test run never changes the player's.
		void set_clipboard( bool ( *copy )( const char* text ), bool ( *paste )( std::string& text ) ) noexcept {
			m_sources.m_copy  = copy;
			m_sources.m_paste = paste;
		}

	private:
		bool make_code( );
		void drop( );
		void list_files( );
		void say( const std::string& text, bool failed );
		void publish( );

		sources_t                            m_sources{ };
		bool                                 m_bound{ };
		std::string                          m_code;
		std::array< std::string, max_files > m_paths;

		// bound values.
		std::int32_t                        m_mode{ };
		char                                m_name[ 64 ]{ };
		char                                m_summary[ 160 ]{ };
		char                                m_note[ 256 ]{ };
		bool                                m_failed{ };
		bool                                m_ready{ };
		std::array< file_row_t, max_files > m_files{ };
		std::size_t                         m_file_count{ };
	};
}
