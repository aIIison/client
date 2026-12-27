#pragma once

#include "chamber_backdrop.h"
#include "config.h"
#include "coop/invite_card.h"
#include "events.h"
#include "menu_model.h"
#include "player_card.h"
#include "store.h"
#include "ui.h"
#include "ui_bind.h"
#include "screen_shared.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the main menu (docs/mockups/main.png): shown whenever the game sits at its own menu, with navigation, the Continue
// card, this session, recent PBs, the Run/Practice switch and a status bar. What it does to the game goes through
// menu_actions_t, which the client provides. Everything on the game thread.
namespace p2sr::menu {
	// the menu's entries, in order.
	enum class entry_t : std::int32_t {
		challenge_mode,
		fullgame,
		practice,
		workshop,
		demos,
		settings,
		quit,
		resume,  // the Continue card
		count
	};

	// what the menu asks of the client. open returns false for a screen that
	// doesn't exist yet; the menu then says so. any may be null.
	struct menu_actions_t {
		bool ( *m_resume )( void* context, const char* map );
		bool ( *m_open )( void* context, const char* screen );
		void ( *m_set_mode )( void* context, run_mode_t mode );
		void ( *m_quit )( void* context );

		// the chamber's world record in ticks from the boards, which
		// the Continue card compares the PB with; false shows display::missing_text.
		bool ( *m_world_record )( void* context, const char* map, std::int32_t& ticks );

		// bumped when the boards' answers changed, so the card is built again.
		std::uint32_t ( *m_board_revision )( void* context );

		// Continue's first board answer is still out: its times show together
		// once it is in; null never waits.
		bool ( *m_board_pending )( void* context, const char* map );
		void* m_context;

		// a Recent PBs row: the challenge mode browser at that chamber.
		bool ( *m_open_chamber )( void* context, const char* map ){ };

		// a status bar item: Settings at the row with that label.
		bool ( *m_open_setting )( void* context, const char* label ){ };
	};

	// the first start's import offer: a card on the main menu with the imports a player coming from SAR or LiveSplit
	// may want, and Not now. Each import opens its own review, as Settings > Import does. A null import
	// isn't offered.
	struct import_offer_t {
		bool m_sar{ };  // a SAR setup is in the game's cfg folder
		void ( *m_import_sar )( void* context ){ };
		void ( *m_import_livesplit )( void* context ){ };
		void* m_context{ };
	};

	// the card's buttons.
	enum class offer_answer_t : std::int32_t {
		sar,
		livesplit,
		not_now
	};

	class MenuScreen {
	public:
		static constexpr const char* screen_id = "main_menu";
		static constexpr const char* document  = "screens/main_menu/main_menu.rml";

		// the config setting that remembers the chamber Continue offers. it is
		// state, not a choice: the '.' keeps it off the Settings screen.
		static constexpr const char* last_chamber_setting = "menu.last_chamber";

		// the config setting that cycles the chamber pictures behind the
		// menu; off shows one still picture.
		static constexpr const char* cycle_pictures_setting = "menu_cycle_pictures";

		// the config setting that remembers the import offer was shown;
		// state, so the '.' keeps it off the Settings screen.
		static constexpr const char* import_offered_setting = "menu.import_offered";

		static constexpr std::size_t max_status{ 6 };

		struct sources_t {
			Ui*            m_ui;
			Store*         m_store;   // may be null: no stats
			Config*        m_config;  // may be null: Continue isn't remembered
			Events*        m_events;  // may be null: shown only when opened by hand
			menu_actions_t m_actions;
			std::int64_t ( *m_unix_time )( );  // null: the system clock

			// whether the Workshop entry shows.
			bool m_workshop{ };

			// a friend's coop invite, with Accept; null: none shows.
			coop_lobby::InviteCard* m_invite_card{ };

			// the player's standing beside Continue, asked for again when the menu opens; null: it stays as it is.
			PlayerCard* m_player_card{ };
		};

		MenuScreen( ) = default;
		~MenuScreen( );
		MenuScreen( const MenuScreen& )            = delete;
		MenuScreen& operator=( const MenuScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: the menu no longer opens at the game's menu, and closes if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// the startup film is over the menu: only its background is there, until the player falls through the film's portal
		// into it. then its parts pop up one after another: arrive gives the seconds until all are there.
		void  hold( );
		float arrive( );

		// rebuilds the view from the store and config.
		void refresh( );

		// the status bar: a few short items with a dot each (on or off). each
		// text is a Settings row's label, which a click opens.
		void set_status( const char* const* texts, const bool* on, std::size_t count );

		// the run badge in the corner (run_mode.h): its text and level.
		void set_badge( const run_mode::badge_t& badge );

		// keyboard: Up/Down move through the entries, Left/Right between them and the Continue card, Enter activates,
		// Tab switches the mode, C opens the pre-run check, F1 opens the settings, Escape drops Quit's question, else
		// the import offer. key is RmlUi's key identifier.
		void key( std::int32_t key );

		// Quit asks first: its second press quits.
		void activate( entry_t entry );

		bool confirming_quit( ) const noexcept {
			return m_confirm_quit;
		}

		// a Recent PBs row's chamber, and a status item's setting.
		bool open_recent( std::int32_t index );
		bool open_status( std::int32_t index );

		entry_t focus( ) const noexcept {
			return static_cast< entry_t >( m_focus );
		}

		const menu_view_t& view( ) const noexcept {
			return m_view;
		}

		// the chamber pictures behind the menu.
		const ChamberBackdrop& backdrop( ) const noexcept {
			return m_backdrop;
		}

		run_mode_t mode( ) const noexcept {
			return m_mode == 0 ? run_mode_t::run : run_mode_t::practice;
		}

		// the import offer. offered: it was shown on this config before. offer_imports shows the card once and
		// remembers it; false when it was shown before or there is nothing to offer. A button (or Escape, for Not now)
		// answers it and the card fades out.
		bool import_offered( ) const noexcept;
		bool offer_imports( const import_offer_t& offer );
		void answer_offer( offer_answer_t answer );

		bool offering( ) const noexcept {
			return m_offer_shown;
		}

		const char* offer_text( ) const noexcept {
			return m_offer_text;
		}

	private:
		struct status_row_t {
			std::int32_t m_index;
			char         m_text[ 48 ];
			bool         m_on;
		};

		// install( )'s steps.
		void add_settings( Config& config );
		bool bind_model( );
		void bind_events( model_binder_t& bind );

		void publish( );
		void set_focus( std::int32_t focus );
		void move_focus( std::int32_t step );
		void set_mode( run_mode_t mode );
		void press_quit( );
		void notice( const char* text );

		// what the buttons send.
		void entry_pressed( std::int32_t entry );
		void mode_pressed( std::int32_t mode );
		void offer_pressed( const char* const* arguments, std::size_t count );

		void map_loaded( const map_loaded_event_t& event );
		void mode_changed( const mode_changed_event_t& event );
		void frame( const frame_event_t& event );
		void bring_parts( float seconds );
		bool all_parts_there( ) const noexcept;
		bool boards_answered( ) const;
		bool store_changed( ) const;

		// set_enabled( ): read by the frame handler.
		std::atomic_bool m_enabled{ true };

		sources_t      m_sources{ };
		ui_model_t     m_model{ invalid_model };
		setting_id_t   m_last_chamber{ invalid_setting };
		setting_id_t   m_cycle_pictures{ invalid_setting };
		setting_id_t   m_import_offered{ invalid_setting };
		import_offer_t m_offer{ };
		bool           m_open{ };
		bool           m_installed{ };

		// bound values.
		menu_view_t                            m_view{ };
		std::int32_t                           m_focus{ };
		std::int32_t                           m_mode{ };
		screen_badge_t                         m_badge;
		char                                   m_version[ 24 ]{ };
		std::array< status_row_t, max_status > m_status{ };
		std::size_t                            m_status_count{ };
		std::uint32_t                          m_board_revision{ };
		std::uint32_t                          m_store_revision{ };
		bool                                   m_waiting{ };       // bound: Continue's times are on their way
		bool                                   m_confirm_quit{ };  // bound: Quit asks "Quit the game?"
		bool                                   m_offer_shown{ };   // bound: the import offer's card
		bool                                   m_offer_sar{ };     // bound: it offers the SAR setup
		bool                                   m_offer_livesplit{ };
		char                                   m_offer_text[ 256 ]{ };
		ChamberBackdrop                        m_backdrop;

		// bound: how many of the parts are there after a startup film, or without_film.
		static constexpr std::int32_t without_film{ -1 };
		std::int32_t                  m_arrived{ without_film };
		float                         m_arriving{ -1.0f };  // seconds since arrive( ), below 0 before it
	};
}
