#pragma once

#include "config.h"
#include "menus/screen.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// the runner checklist: what a runner brings along at the first start, a line each. Enter does the picked line, Down
// skips it, and a line that is done gets a tick and hands on to the next open one. what the lines say and do is in
// checklist_lines.cpp. game thread only.
namespace p2sr::menu {
	enum class checklist_step_t : std::int32_t {
		board_times,  // comes by itself
		sar,
		livesplit,
		auto_submit,
		speedrun_name,  // typed in its line
		hud,
	};

	inline constexpr std::size_t checklist_step_count{ 6 };

	// how a line stands.
	struct checklist_state_t {
		bool        m_there{ true };  // false: there is nothing to do for this player, so it doesn't show
		bool        m_done{ };
		bool        m_problem{ };  // the note says what is wrong
		std::string m_note{ };
		const char* m_button{ "" };  // "" when there is nothing to press
	};

	// a line as RML binds it.
	struct checklist_line_t {
		std::int32_t m_index;
		bool         m_shown;
		bool         m_done;
		bool         m_problem;
		bool         m_picked;
		bool         m_typed;  // it has a text field
		char         m_label[ 32 ];
		char         m_note[ 160 ];
		char         m_button[ 16 ];
	};

	class RunnerChecklist : public Screen< RunnerChecklist > {
	public:
		// the state that remembers it was shown. its name is from the import offer it replaced: who answered that one
		// isn't asked again.
		static constexpr const char* shown_setting = "menu.import_offered";

		// how often the lines are asked how they stand, while it shows.
		static constexpr float refresh_seconds{ 0.25f };

		RunnerChecklist( );

		void install( ) override;
		void first_frame( ) override;

		// opens it the way a first start does: over the main menu once that is all there. the boards' own first import
		// can take minutes, so it doesn't wait for that.
		void open_with_menu( );

		// it was shown on this config before.
		bool shown_before( ) const noexcept;

		// moves to a line, checklist_step_count for Done; a line that isn't pressed can't be picked.
		void pick( std::size_t place );

		// does a line: its import opens, or its field takes the keys.
		void press( std::size_t index );

		// the speedrun.com name as its field gives it, empty for a cancelled edit; and the field lost the keys.
		void set_name( const char* name );
		void name_left( );

		// Up and Down move, Enter does the line or closes at Done, Escape closes. key is RmlUi's key identifier.
		void key( std::int32_t key );

		// asks the lines how they stand.
		void refresh( );

		const checklist_line_t& line( checklist_step_t step ) const noexcept {
			return m_lines[ static_cast< std::size_t >( step ) ];
		}

		// the picked line, checklist_step_count for the Done button.
		std::size_t picked( ) const noexcept {
			return m_picked;
		}

	protected:
		// what the client says and does (checklist_lines.cpp); tests answer themselves.
		virtual void              add_settings_row( );
		virtual bool              opens_by_itself( ) const;
		virtual void              look_for_setup( );
		virtual checklist_state_t state_of( checklist_step_t step );
		virtual void              act( checklist_step_t step );
		virtual std::string       restart_keys( ) const;

	private:
		void bind_values( model_binder_t& bind ) override;
		void prepare( bool again ) override;
		void frame( const frame_event_t& event ) override;
		void open_first( const frame_event_t& event );
		void show_lines( );

		bool        pressable( std::size_t index ) const noexcept;
		std::size_t next_open( std::size_t from ) const noexcept;
		void        read_lines( );
		void        move( std::int32_t step );

		// checklist_lines.cpp
		void              open_from_settings( std::int32_t button );
		checklist_state_t board_times( ) const;
		checklist_state_t livesplit( ) const;
		checklist_state_t auto_submit( ) const;
		checklist_state_t speedrun_name( ) const;
		void              open_sar_review( );
		void              set_up_auto_submit( );

		setting_id_t m_shown{ invalid_setting };
		bool         m_hud_seen{ };  // its HUD line opened the layout editor
		float        m_age{ };       // seconds since the last refresh

		// what its document shows.
		std::array< checklist_line_t, checklist_step_count > m_lines{ };
		std::size_t                                          m_line_count{ checklist_step_count };
		std::size_t                                          m_picked{ };
		bool                                                 m_finished{ };  // Done is picked
		bool                                                 m_typing{ };    // the name's field takes the keys
		char                                                 m_name[ 64 ]{ };
		char                                                 m_footer[ 96 ]{ };
	};
}
