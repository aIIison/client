#pragma once

#include "display.h"
#include "key_overview.h"
#include "settings/settings_model.h"
#include "settings/settings_search.h"
#include "settings/value_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

// the game's own options as Settings pages (Video, Audio, Controls):
// every value is one of the game's cvars or binds, read when a page opens and
// applied with the console commands the stock menu runs, so the game's own
// config stays the source of truth. Portable and UI-free, so the tests drive
// it with made-up sources; game_options_screen binds it to the UI.
namespace p2sr::game_options {
	// the pages, in the navigation's order.
	enum class page_t : std::int32_t {
		video,
		audio,
		// the mouse, then every key a player binds: the game's
		// actions and the client's, whose console commands the game's own
		// binds run, and the Settings rows' binds.
		controls,
	};

	inline constexpr std::size_t page_count{ 3 };

	// what a row is; RML picks its controls by this.
	enum class option_kind_t : std::int32_t {
		toggle,  // a switch
		number,  // - and +, or a typed value
		choice,  // one of a list, picked from a dropdown
		key,     // a key binding: press a key to bind it
		bound,   // a bound key in Your keys: change its key, clear it, go to what set it up
	};

	// the display modes mat_setvideomode sets; unknown when the engine can't
	// say (p2sr_status says why), until the player picks one.
	enum class display_mode_t : std::int32_t {
		unknown = -1,
		fullscreen,
		windowed,
		borderless,
	};

	// the game's video mode as far as it is known.
	struct video_mode_t {
		std::int32_t   m_width;
		std::int32_t   m_height;
		display_mode_t m_display;
	};

	// where the values come from and where changes go. the client reads the
	// engine's cvars and runs commands through the engine bridge; tests and
	// ui_sandbox hand in their own. every callback runs on the game thread.
	struct sources_t {
		// a console variable's value; false when the game has no such variable.
		bool ( *m_variable )( void* context, const char* name, float& value );

		// a console command line, as if typed into the console; it runs at
		// the engine's own point in the frame, so a read right after it may
		// still see the old value.
		bool ( *m_command )( void* context, const char* command );

		// the current video mode; false when not even the size is known.
		bool ( *m_video_mode )( void* context, video_mode_t& mode );

		// the command bound to an engine key code (null or empty for none),
		// as the engine holds it now; binds made in the console count too.
		const char* ( *m_binding )( void* context, std::int32_t code );

		// a value a row set, once its command was sent: the client keeps the
		// options the game forgets at its next start. null for none.
		void ( *m_changed )( void* context, const char* variable, float value );

		// a Settings row's label and description, by its setting's name, for
		// its binds on the Controls page; false for an unknown setting
		// (the row shows the name). null for none.
		bool ( *m_setting_text )( void* context, const char* setting, const char*& label, const char*& description );

		// the section a Settings row shows under ("Timer & splits"), for
		// its binds in Your keys; null or empty for none.
		const char* ( *m_setting_section )( void* context, const char* setting );

		// the player's custom actions, for their section on Controls:
		// the index'th one's bind command and name; false past the last.
		// null for none.
		bool ( *m_custom_action )( void* context, std::size_t index, char* command, std::size_t command_size,
		                           char* name, std::size_t name_size );

		// the custom actions' "Key does..." steps, for Your keys:
		// the index'th one; false past the last. null for none.
		bool ( *m_key_remap )( void* context, std::size_t index, key_remap_t& remap );

		// moves a "Key does..." step to another key, or takes the step away
		// for settings::key_none; false when the action refused. null for none.
		bool ( *m_remap_key )( void* context, std::uint32_t action, std::size_t step, std::int32_t code );

		void* m_context;
	};

	// the keys a key row shows one by one, each with its own remove; more
	// are counted after them.
	inline constexpr std::size_t row_keys{ 4 };

	// the other commands on a row's keys it lists, each with its own remove.
	inline constexpr std::size_t row_others{ 3 };

	// one row as RML binds it (plain fields, fixed buffers).
	struct option_row_t {
		std::int32_t m_id;       // the option, for the events
		std::int32_t m_page;     // page_t
		std::int32_t m_section;  // its sub-section's index on the page (option_section_t::m_index)
		std::int32_t m_kind;     // option_kind_t
		bool         m_heading;
		// one of the client's own Settings rows on the page, or the
		// heading of their sub-section, after the page's own: it keeps the
		// row's place in the sub-sections, the keyboard's order and the
		// search, and the page shows the row itself in Settings' own row
		// markup (SettingsScreen::show_page_rows).
		bool m_client;
		// the part of the page it shows in (0, or 1 after the sub-section the client's rows join); client_slots
		std::int32_t m_seg;
		bool         m_on;          // a toggle's value
		bool         m_capturing;   // a key row waiting for a key
		bool         m_owned;       // a Your keys entry with a row or custom action to go to
		bool         m_conflict;    // a note that needs reading
		bool         m_disabled;    // can't change right now (m_note says why)
		bool         m_resettable;  // has a default: Reset, and Restore defaults, set it
		bool         m_at_default;  // holds its default (Reset has nothing to do)
		float        m_number;      // a number's value, as the game holds it
		float        m_minimum;
		float        m_maximum;
		char         m_label[ 48 ];
		char         m_description[ 160 ];
		char         m_value[ 48 ];  // what the control shows
		char         m_range[ 32 ];  // a number's range, as on Settings' rows: "0% to 100%"
		// why the row can't change, a key it couldn't add, or under a heading what an empty sub-section is for
		char         m_note[ 96 ];
		std::int32_t m_key_count;                    // a key row's keys, all of them
		std::int32_t m_key_codes[ row_keys ];        // the first ones' engine codes
		char         m_key_names[ row_keys ][ 24 ];  // and their names for people
		std::int32_t m_other_count;                  // what else those keys do, all of it
		char         m_others[ row_others ][ 80 ];   // the first ones: "Space also does Use"
		// an option the client keeps in a setting of its own (the FPS cap): that setting, whose values by place the
		// row's tag sums up and the place editor under the row edits (GameOptionsScreen fills these); -1, empty and
		// false for the others.
		std::int32_t m_place;
		bool         m_placing;  // the place editor is open under it
		char         m_tag[ 96 ];
	};

	// one sub-section of a page, as the navigation lists it under the page.
	struct option_section_t {
		std::int32_t m_index;  // its place among its page's, for section( index )
		std::int32_t m_page;   // page_t
		char         m_label[ 32 ];
	};

	// the binds the page knows, one command per engine key code.
	inline constexpr std::size_t bind_code_count{ 114 };  // settings::key_last + 1
	inline constexpr std::size_t max_bind_length{ 512 };  // the longest line the game's console takes

	struct bind_table_t {
		std::array< std::array< char, max_bind_length >, bind_code_count > m_commands{ };
	};

	// the usual name of a size's aspect ratio ("16:9"; "21:9" for the
	// ultrawides around it); null for any other.
	const char* aspect_name( std::int32_t width, std::int32_t height ) noexcept;

	// keyboard navigation: the row after (move 1) or before (-1) the
	// focused one among a page's sub-section's rows (section -1: all the
	// page's rows), focus_first or focus_last for their ends; the
	// first or last row when focus isn't one of them. -1 when there are none.
	inline constexpr std::int32_t focus_first{ -2 };
	inline constexpr std::int32_t focus_last{ 2 };
	std::int32_t next_focus( const option_row_t* rows, std::size_t count, std::int32_t page, std::int32_t section,
	                         std::int32_t focus, std::int32_t move ) noexcept;

	// a resolution as the list shows it: "1920 Ã— 1080 (16:9)"; an unusual
	// ratio shows reduced when its terms are small ("1280 Ã— 768 (5:3)").
	void resolution_label( char* buffer, std::size_t size, std::int32_t width, std::int32_t height ) noexcept;

	struct option_t;  // option_table.h

	class GameOptionsModel {
	public:
		static constexpr std::size_t max_options{ 80 };
		static constexpr std::size_t max_rows{ 360 };
		static constexpr std::size_t max_sections{ 32 };
		// the Settings rows' binds and the custom actions':
		// key options with ids setting_bind_base and custom_action_base up.
		// Controls lists their keys in Your keys, and one waiting for
		// its first key there too, so a key can be captured for it.
		static constexpr std::size_t max_setting_binds{ 32 };
		static constexpr std::size_t setting_bind_base{ max_options };
		static constexpr std::size_t max_custom_actions{ 32 };
		static constexpr std::size_t custom_action_base{ setting_bind_base + max_setting_binds };
		// the client's rows on the pages (option_row_t::m_client):
		// option ids client_row_base and up.
		static constexpr std::size_t max_client_rows{ 16 };
		static constexpr std::size_t max_client_sections{ 8 };
		static constexpr std::size_t client_row_base{ custom_action_base + max_custom_actions };
		// the Controls page's Your keys: every bound key with its jobs
		// (key_overview.h), option ids key_base and up, after the page's
		// other sub-sections. It is listed while there are none too, its
		// heading's note saying so.
		static constexpr std::size_t max_bound_keys{ bind_code_count };
		static constexpr std::size_t key_base{ client_row_base + max_client_rows };
		static constexpr const char* keys_section{ "Your keys" };
		static constexpr const char* no_keys{ "No key is bound yet." };
		// no option: not capturing, no last bind.
		static constexpr std::size_t no_option{ ( std::numeric_limits< std::size_t >::max )( ) };

		GameOptionsModel( ) = default;
		explicit GameOptionsModel( const sources_t& sources );

		// where values come from and changes go; before the first refresh( ).
		void set_sources( const sources_t& sources ) noexcept {
			m_sources = sources;
		}

		// the client's rows on a page: add once per row, in the
		// page's order, with its section's label and index among the page's
		// client sections, and the setting id as the item
		// (SettingsScreen::page_entries). Read at refresh( ); null for none.
		using client_rows_fn_t = void ( * )( void* context, page_t page, settings::search_add_fn_t add, void* sink );
		void set_client_rows( client_rows_fn_t rows, void* context ) noexcept {
			m_client_rows_source  = rows;
			m_client_rows_context = context;
		}

		// a client row's setting by its option id, and the other way; -1
		// for none.
		std::int32_t client_setting( std::int32_t option ) const noexcept;
		std::int32_t client_option( std::int32_t setting ) const noexcept;

		// how many sub-sections a page has of its own: its client rows'
		// come after them.
		std::int32_t own_sections( page_t page ) const noexcept {
			return m_own_sections[ static_cast< std::size_t >( page ) ];
		}

		// where a page shows its client sections, by their index: one with
		// the name of an own sub-section joins it, after the game's rows
		// under its heading (Video's Portal gun and Quality, Controls'
		// Movement); one that none matches comes after the page's own. A
		// page has one such place inside it, the first; a later client
		// section named for another own sub-section goes after them all.
		const settings::page_slot_t* client_slots( page_t page, std::size_t& count ) const noexcept {
			count = m_slot_count[ static_cast< std::size_t >( page ) ];
			return m_slots[ static_cast< std::size_t >( page ) ].data( );
		}

		// reads every value again and rebuilds the rows; an option whose
		// variable the game doesn't have is left out.
		void refresh( );

		// the sizes the display offers (os::display_sizes), for Resolution
		// from the next refresh( ) on; none keeps a fixed list of common ones.
		void set_display_sizes( const os::display_size_t* sizes, std::size_t count ) noexcept;
		bool has_display_sizes( ) const noexcept {
			return m_display_size_count > 0;
		}

		// every page's sub-sections, in order, each page's numbered from 0;
		// one without a shown option is left out.
		const option_section_t* sections( ) const noexcept {
			return m_sections.data( );
		}

		const std::size_t* section_count( ) const noexcept {
			return &m_section_count;
		}

		// a sub-section's index on its page by its label; -1 for none.
		std::int32_t find_section( page_t page, const char* label ) const noexcept;

		// edits; each runs the game's command at once. false for an unknown
		// option, a wrong kind or a value the option can't take. a typed
		// number past an end of its range is moved to that end.
		bool toggle( std::size_t option );
		bool step( std::size_t option, double steps );
		bool set_value( std::size_t option, const char* text );

		// a choice row's list, for its dropdown: how many entries it has (0
		// when it can't change now: not shown, not a choice, or Resolution
		// before the display mode is known), each one's label, and the one
		// the game holds (choice_count( ) for none, e.g. a custom value).
		// choose applies an entry as step( ) does.
		std::size_t choice_count( std::size_t option ) const noexcept;
		bool choice_label( std::size_t option, std::size_t index, char* buffer, std::size_t size ) const noexcept;
		std::size_t current_choice( std::size_t option ) const noexcept;
		bool        choose( std::size_t option, std::size_t index );

		// the Resolution list: the display's sizes (or the fixed ones) and
		// the current size, sorted.
		const os::display_size_t* resolutions( ) const noexcept {
			return m_resolutions.data( );
		}

		std::size_t resolution_count( ) const noexcept {
			return m_resolution_count;
		}

		// an option by its variable (or a key row by its command, Setting
		// binds' included), for the console's p2sr_options; option_count( )
		// when there is none.
		std::size_t find( const char* name ) const noexcept;

		// the other way: what find( ) knows an option by; null for none.
		const char* name_of( std::size_t option ) const noexcept;

		// key rows: capture waits for the next key; Escape cancels it (the
		// game ignores binds on Escape: a run of tests/game/options.cfg left
		// "bind ESCAPE" without effect), a key the engine can name is added
		// to the action's keys, and whatever else the key does stays.
		bool begin_capture( std::size_t option );
		bool capture_key( std::int32_t engine_code );
		void cancel_capture( );

		// unbinds one key of an action, keeping its other keys and whatever
		// else the key does; clear_key unbinds all of them.
		bool remove_key( std::size_t option, std::int32_t engine_code );
		bool clear_key( std::size_t option );

		// the other commands on a key row's keys, in the row's order:
		// takes one of them off its key. false when there is none.
		bool remove_other( std::size_t option, std::size_t index );

		// a row back to its default (option_row_t::m_resettable): a value to
		// the game's, a key row to the game's keys for it, added to what
		// those keys do. restore_defaults does it for every such row of a
		// page; Resolution, Display mode and the detail levels the game
		// picks for the hardware have none, nor have the client's actions.
		// false when nothing could be set.
		bool reset( std::size_t option );
		bool restore_defaults( page_t page );

		// the last Clear, key row Reset or Restore defaults can be taken back:
		// undo sets every value and key it changed back, unless
		// something else changed that one since. undo_text says what it was
		// ("Jump's keys cleared"); forget_undo drops it.
		bool undo( );
		void forget_undo( ) noexcept;

		bool can_undo( ) const noexcept {
			return m_undo_text[ 0 ] != '\0';
		}

		const char* undo_text( ) const noexcept {
			return m_undo_text.data( );
		}

		// counts the undoable edits made, so a page sees a new one.
		std::uint32_t undo_serial( ) const noexcept {
			return m_undo_serial;
		}

		// a new resolution or display mode is on trial until keep_video
		// makes it stay or revert_video goes back to the mode before the
		// first change of the trial. false when there is no trial (or the
		// mode couldn't be set).
		bool video_trial( ) const noexcept {
			return m_trial;
		}

		// counts the modes put on trial, so a page sees a new one.
		std::uint32_t trial_serial( ) const noexcept {
			return m_trial_serial;
		}

		bool keep_video( ) noexcept;
		bool revert_video( );

		// a Your keys entry by its option id; null for none.
		const bound_key_t* bound_key( std::size_t option ) const noexcept;

		// takes every job off a Your keys entry's key: its bind, and the
		// custom actions' remap steps on it. Clear (clear_key) does this for
		// an entry, and a capture on one (begin_capture) moves them all to
		// the key pressed (what that key did stays).
		bool clear_bound( std::size_t option );

		// takes command off every key it is bound to; false when no key had
		// it. The Settings row menu's Remove uses this.
		bool clear_command( const char* command );

		bool capturing( ) const noexcept {
			return m_capturing != no_option;
		}

		// a Settings row's bind (setting_binds.h) as a key option, kept
		// without a key until it gets one (Your keys lists it as Not bound),
		// so a key can be captured for it; clearing its last key takes it
		// away. its
		// option id, or no_option for a command that isn't a setting bind
		// or a full list.
		std::size_t add_setting_bind( const char* command );

		// a number option as its row shows it, for binding a key to two values;
		// false for any other.
		bool value_row( std::size_t option, settings::value_row_t& row ) const;

		// an option's value now as set_value takes it back: a number as its
		// row shows it (a percent in %), a toggle 0 or 1, a choice its value.
		// reads the game first. false for a key row, Resolution, Display
		// mode, or an option the game doesn't have.
		bool current_text( std::size_t option, std::string& text );

		// a number bind's key going down or up, for a game option: the value
		// settings::press_value gives, as typing it.
		bool press_value( settings::bind_kind_t kind, const settings::value_pair_t& pair, bool pressed );

		std::size_t setting_bind_count( ) const noexcept {
			return m_setting_bind_count;
		}

		// how many shown values differ from what the sources hold now (the
		// game test's check); 0 when everything matches.
		std::size_t mismatches( ) const;

		// the keys bound to a command, as the engine names them (", "
		// between them), for p2sr_options and the tests.
		std::string keys_of( const char* command ) const;

		// the same keys named for people ("Mouse 4, C"), as their chips show
		// them; empty when none is.
		std::string key_labels_of( const char* command ) const;

		static std::size_t option_count( ) noexcept;

		// binds a key as the page does (an empty command unbinds it): the
		// SAR setup import's Apply and Undo too. false for a command
		// with a '"' or too long for the console's line.
		bool bind( std::int32_t code, const char* command );

		const option_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}
		option_row_t* rows( ) noexcept {
			return m_rows.data( );
		}

		const std::size_t* row_count( ) const noexcept {
			return &m_count;
		}

	private:
		struct value_t {
			bool  m_present;
			float m_value;
		};

		// a command that shares a key with a row's own.
		struct other_command_t {
			std::int32_t m_code;
			std::string  m_command;
		};

		// what an undoable edit changed, before and after.
		struct value_change_t {
			std::size_t m_option;
			float       m_before;
			float       m_after;
		};

		struct bind_change_t {
			std::int32_t m_code;
			std::string  m_before;
			std::string  m_after;
		};

		// one of the client's rows on a page.
		struct client_row_t {
			page_t       m_page;
			std::int32_t m_setting;
			std::int32_t m_section;  // its index among the page's client sections
			char         m_section_label[ 32 ];
			char         m_label[ 48 ];
			char         m_description[ 160 ];
			char         m_name[ 64 ];
		};

		// a custom action's key option; a Settings row's bind's below.
		struct custom_action_row_t {
			char m_command[ 32 ];
			char m_label[ 48 ];
		};

		struct setting_bind_row_t {
			char m_command[ 96 ];
			char m_label[ 48 ];  // "Ghost: on while held"
			bool m_kept;         // opened by add_setting_bind and waiting for its first key
		};

		std::vector< other_command_t > others_of( std::size_t option ) const;
		std::string                    label_of_command( const std::string& command ) const;

		void        read( );
		void        read_binds( );
		void        read_setting_binds( );  // the kept rows, and every setting bind the game holds
		void        read_custom_actions( );
		static bool key_text( void* context, const std::string& command, key_text_t& named );
		void        read_bound_keys( );  // key_overview.h, after the binds and actions
		// a setting bind's section (m_setting_section); empty for any other command.
		std::string setting_section( const char* command ) const;
		void        read_client_rows( );
		static void add_client_row( void* sink, const settings::search_entry_t& entry );
		// the setting binds and the rows again, after a key changed; a capture
		// keeps its row.
		void        relist( );
		std::string command_of( std::size_t option ) const;  // "" for none
		void        list_again( std::size_t& option, const std::string& command ) const;
		// a setting bind's row no longer waits for its first key.
		void drop_kept( const char* command ) noexcept;

		// page_rows.cpp. page_sections counts each page's sub-sections so far.
		void          build( );
		void          add_section( page_t page, std::int32_t index, const char* label );
		option_row_t& add_row( std::int32_t id, page_t page, std::int32_t section );
		option_row_t& add_heading( page_t page, std::int32_t section, const char* label );
		void          build_options( std::int32_t ( &page_sections )[ page_count ] );
		void          fill_option( option_row_t& row, std::size_t index );
		void          fill_choice( option_row_t& row, const option_t& option, float value ) const;
		void          build_key_row( option_row_t& row, std::size_t option );
		void          note_last_key( option_row_t& row, std::size_t option ) const;
		void          build_keys( std::int32_t section );
		std::size_t   build_waiting_keys( std::int32_t section );

		// each client section: the own sub-section of the same name it joins
		// (-1 for none), and the sub-section after which a page's first such
		// join shows the client's rows. The rest keep a place of their own.
		struct client_joins_t {
			std::int32_t m_own[ page_count ][ max_client_sections ];
			std::int32_t m_split[ page_count ];
		};
		// the client rows' sub-sections and rows, after every page's own.
		void build_client_rows( std::int32_t ( &page_sections )[ page_count ] );
		void join_client_sections( client_joins_t& joins );
		void place_client_sections( client_joins_t& joins );
		void list_client_rows( const client_joins_t& joins, std::int32_t ( &page_sections )[ page_count ] );
		void order_rows( const client_joins_t& joins );

		// a key option's command, label and whether the option is one: the
		// page's own key rows, the Settings rows' binds and the custom
		// actions alike.
		const char* key_command( std::size_t option ) const noexcept;
		const char* key_label_of( std::size_t option ) const noexcept;
		std::string key_names_of( const char* command, const char* ( *name )( std::int32_t ) noexcept ) const;
		bool        key_option( std::size_t option ) const noexcept;

		// every key option id in order, the page's own, then the Settings
		// rows' binds, then the custom actions; past the last, no_option.
		std::size_t option_at( std::size_t position ) const noexcept;
		bool        apply( std::size_t option, float value );
		// the option's default value; false for none.
		bool default_value( std::size_t option, float& value ) const noexcept;
		bool at_default( std::size_t option ) const noexcept;
		bool reset_value( std::size_t option );
		bool reset_keys( std::size_t option );
		// an undoable edit's binds: a command off every key, a key's jobs on
		// another, a page back to its defaults.
		bool unbind_command( const char* command );
		bool move_binds( const bound_key_t& key, std::int32_t code );
		bool reset_page( page_t page );
		// an undoable edit: what it changed is kept, with its text.
		template < typename edit_t >
		bool undoable( const char* text, edit_t edit );
		bool run( const char* command );
		bool set_video_mode( std::int32_t width, std::int32_t height, display_mode_t display );
		bool add_key( std::int32_t code );
		// the captured Your keys entry's jobs onto that key, off its old one.
		bool move_key( std::size_t option, std::int32_t code );
		// binds command to code too, after what the key does already.
		bool also_bind( std::int32_t code, const char* command );

		sources_t                                                   m_sources{ };
		std::array< value_t, max_options >                          m_values{ };
		video_mode_t                                                m_video{ };
		bool                                                        m_video_known{ };
		std::array< os::display_size_t, os::max_display_sizes >     m_display_sizes{ };
		std::size_t                                                 m_display_size_count{ };
		std::array< os::display_size_t, os::max_display_sizes + 1 > m_resolutions{ };
		std::size_t                                                 m_resolution_count{ };
		display_mode_t m_display{ display_mode_t::unknown };  // picked here when the engine can't say
		bind_table_t   m_binds{ };
		std::array< setting_bind_row_t, max_setting_binds >                                m_setting_binds{ };
		std::size_t                                                                        m_setting_bind_count{ };
		std::array< custom_action_row_t, max_custom_actions >                              m_custom_actions{ };
		std::size_t                                                                        m_custom_action_count{ };
		std::vector< bound_key_t >                                                         m_bound_keys;
		client_rows_fn_t                                                                   m_client_rows_source{ };
		void*                                                                              m_client_rows_context{ };
		std::array< client_row_t, max_client_rows >                                        m_client_rows{ };
		std::size_t                                                                        m_client_row_count{ };
		std::array< std::int32_t, page_count >                                             m_own_sections{ };
		std::array< std::array< settings::page_slot_t, max_client_sections >, page_count > m_slots{ };
		std::array< std::size_t, page_count >                                              m_slot_count{ };
		std::size_t                                                                        m_capturing{ no_option };
		std::array< char, 96 >                       m_last_note{ };  // why the last key couldn't be added
		std::size_t                                  m_last_option{ no_option };
		std::array< option_row_t, max_rows >         m_rows{ };
		std::size_t                                  m_count{ };
		std::array< option_section_t, max_sections > m_sections{ };
		std::size_t                                  m_section_count{ };
		std::vector< value_change_t >                m_undo_values;
		std::vector< bind_change_t >                 m_undo_binds;
		std::array< char, 96 >                       m_undo_text{ };
		std::uint32_t                                m_undo_serial{ };
		bool                                         m_trial{ };
		std::uint32_t                                m_trial_serial{ };
		video_mode_t                                 m_trial_from{ };  // the mode before the trial
	};
}
