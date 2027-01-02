#pragma once

#include "chamber_backdrop.h"
#include "config.h"
#include "coop/invite_card.h"
#include "events.h"
#include "feature.h"
#include "game_pictures.h"
#include "menu_model.h"
#include "player_card.h"
#include "screen_shared.h"
#include "store.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the main menu (docs/design.md): shown whenever the game sits at its own menu, with navigation, the last chamber to
// resume, the player's ranks and the Run/Practice switch. Everything on the game thread.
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

	class MenuScreen : public Feature< MenuScreen > {
	public:
		static constexpr const char* screen_id = "main_menu";
		static constexpr const char* document  = "screens/main_menu/main_menu.rml";

		// the config setting that remembers the chamber Continue offers. it is
		// state, not a choice: the '.' keeps it off the Settings screen.
		static constexpr const char* last_chamber_setting = "menu.last_chamber";

		MenuScreen( );
		~MenuScreen( ) override;

		void install( ) override;
		void first_frame( ) override;
		void remove( ) override;

		// over a session that only changes its host, the game is at its menu for a moment.
		void keep_closed( bool closed ) noexcept {
			m_kept_closed = closed;
		}

		// one of the client's screens by its id, as the menu's entries open them.
		bool open_screen( const char* screen );

		// off: it no longer opens at the game's menu, and closes if it is up.
		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// it shows with all of its parts: the startup film is over.
		bool ready( ) const noexcept {
			return m_open && all_parts_there( );
		}

		// the startup film is over the menu: only its background is there, until the player falls through the film's portal
		// into it. then its parts pop up one after another: arrive gives the seconds until all are there.
		void  hold( );
		float arrive( );

		// rebuilds the view from the store and config.
		void refresh( );

		// the run badge in the corner (run_mode.h): its text and level.
		void set_badge( const run_mode::badge_t& badge );

		// keyboard: Up/Down move through the entries, Left/Right between them and the Continue card, Enter activates,
		// Tab switches the mode, C opens the pre-run check, F1 opens the settings, Escape drops Quit's question. key is
		// RmlUi's key identifier.
		void key( std::int32_t key );

		// Quit asks first: its second press quits.
		void activate( entry_t entry );

		bool confirming_quit( ) const noexcept {
			return m_confirm_quit;
		}

		entry_t focus( ) const noexcept {
			return static_cast< entry_t >( m_focus );
		}

		const menu_view_t& view( ) const noexcept {
			return m_view;
		}

		// the pictures behind the menu. it goes through them as long as it is open, also behind another screen.
		const ChamberBackdrop& backdrop( ) const noexcept {
			return m_backdrop;
		}

		GamePictures& pictures( ) noexcept {
			return m_pictures;
		}

		run_mode_t mode( ) const noexcept {
			return m_mode == 0 ? run_mode_t::run : run_mode_t::practice;
		}

	private:
		// install( )'s steps.
		void add_settings( );
		bool bind_model( );
		void bind_events( model_binder_t& bind );

		void publish( );
		void set_focus( std::int32_t focus );
		void move_focus( std::int32_t step );
		void press_quit( );
		void notice( const char* text );

		// what the buttons send.
		void entry_pressed( std::int32_t entry );
		void mode_pressed( std::int32_t mode );

		void map_loaded( const map_loaded_event_t& event );
		void mode_changed( const mode_changed_event_t& event );
		void frame( const frame_event_t& event );
		void bring_parts( float seconds );
		bool all_parts_there( ) const noexcept;
		bool boards_answered( ) const;
		bool store_changed( ) const;

		GamePictures m_pictures;  // the game's own, behind the menu; none of them there: it stays dark
		ui_model_t   m_model{ invalid_model };
		setting_id_t m_last_chamber{ invalid_setting };
		bool         m_open{ };
		bool         m_installed{ };
		bool         m_kept_closed{ };

		// bound values.
		menu_view_t     m_view{ };
		std::int32_t    m_focus{ };
		std::int32_t    m_mode{ };
		screen_badge_t  m_badge;
		std::uint32_t   m_board_revision{ };
		std::uint32_t   m_store_revision{ };
		bool            m_waiting{ };       // bound: Continue's times are on their way
		bool            m_confirm_quit{ };  // bound: Quit asks "Quit the game?"
		ChamberBackdrop m_backdrop;

		// bound: how many of the parts are there after a startup film, or without_film.
		static constexpr std::int32_t without_film{ -1 };
		std::int32_t                  m_arrived{ without_film };
		float                         m_arriving{ -1.0f };  // seconds since arrive( ), below 0 before it
	};
}
