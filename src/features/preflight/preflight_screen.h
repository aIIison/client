#pragma once

#include "callback.h"
#include "events.h"
#include "game_state.h"
#include "preflight/preflight.h"
#include "screen_shared.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the pre-run check screen (#611): opens over the menus or the pause menu
// from any run badge, lists the lines of preflight.h in two groups (what
// keeps an attempt from counting, what only shows as not verified), each
// with its fix, and says Run · legal when there is nothing left. it reads
// the setup when it opens, after every fix and whenever the badge changes;
// a map starting or ending under it, or the game resuming, closes it.
// Everything on the game thread.
namespace p2sr::preflight {
	// what the screen asks of the client. any may be null.
	struct preflight_actions_t {
		void ( *m_read )( void* context, setup_t& setup );
		// carry out a line's fix; feature is the row for feature_off.
		bool ( *m_fix )( void* context, fix_t fix, feature_t feature );
		// in a map, the game's UI is still up (the pause menu); null: always.
		bool ( *m_paused )( void* context );
		void* m_context;
	};

	class PreflightScreen {
	public:
		static constexpr const char* screen_id  = "preflight";
		static constexpr const char* model_name = "preflight";
		static constexpr const char* document   = "screens/preflight/preflight.rml";

		struct sources_t {
			Ui*                 m_ui;
			Events*             m_events;  // null: it never closes by itself
			const game_state_t* m_state;   // whether a map runs when it opens; null: none does
			preflight_actions_t m_actions;
		};

		PreflightScreen( ) = default;
		~PreflightScreen( );
		PreflightScreen( const PreflightScreen& )            = delete;
		PreflightScreen& operator=( const PreflightScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// reads the setup and shows it; true when it is up.
		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// the badge changed: read again while open.
		void refresh( );

		// carry out the fix of the line at this index (line_t::m_index);
		// false when it has none or it failed. the setup is read again.
		bool fix( std::int32_t index );

		// keyboard: Up/Down move through the lines with a fix, Enter fixes
		// the focused one, Escape closes.
		void key( std::int32_t key );

		std::int32_t focus( ) const noexcept {
			return m_focus;
		}

		// every line, the counting ones first.
		std::size_t line_count( ) const noexcept {
			return m_count;
		}

		const line_t& line( std::size_t index ) const noexcept {
			return m_lines[ index ];
		}

		bool legal( ) const noexcept {
			return m_count == 0;
		}

		// p2sr_preflight, for development and the game tests: the setup read
		// again, then one line per line of the check, or that it is legal.
		void print( print_fn_t print, void* context );

	private:
		void read( );
		void publish( );
		void move_focus( std::int32_t step );

		static void on_frame( void* context, const frame_event_t& event );

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_installed{ };
		bool       m_open{ };
		bool       m_in_map{ };  // a map ran when it opened

		// every line, and the two lists bound to the document.
		std::array< line_t, max_lines > m_lines{ };
		std::size_t                     m_count{ };
		std::array< line_t, max_lines > m_counting{ };
		std::size_t                     m_counting_count{ };
		std::array< line_t, max_lines > m_unverified{ };
		std::size_t                     m_unverified_count{ };
		screen_badge_t                  m_badge;
		bool                            m_clear{ true };  // nothing to fix: Run · legal
		std::int32_t                    m_focus{ -1 };
	};
}
