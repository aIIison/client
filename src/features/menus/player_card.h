#pragma once

#include "component.h"
#include "config.h"
#include "events.h"
#include "fullgame/speedrun_boards.h"
#include "player_card_view.h"
#include "render/avatar_cache.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <string>

// the player card: who the player is on the challenge mode boards and on speedrun.com, whose name they give once. its
// own data model, "player", feeds the main menu's card (theme/player_card.rml) and the profile box in the other
// screens' top bars (theme/profile_box.rml). game thread only.
namespace p2sr::menu {
	class PlayerCard : public SelfAdding< PlayerCard, Component > {
	public:
		// the label the speedrun.com name's Settings row is found by.
		static constexpr const char* name_label{ "Your speedrun.com name" };

		// how long the name has to rest before it is looked up: Settings changes it letter by letter.
		static constexpr float settle_seconds{ 1.0f };

		PlayerCard( );
		~PlayerCard( ) override;

		// before the screens that show it, whose documents look for its model.
		void install( ) override;
		void remove( ) override;

		// builds the card again, and asks for what is too old. the main menu does so when it opens, and the card itself
		// when the boards answered.
		void refresh( std::int64_t now );

		// the player's picture, a new name and speedrun.com's answers; true when the card changed.
		bool tick( float seconds );

		// what its clicks open: the player's page on the boards' website, the challenge mode browser, a run's category on
		// the Full game screen, and the speedrun.com name in Settings.
		bool open_profile( );
		bool open_browser( );
		bool open_run( std::int32_t index );
		bool open_name( );

		const player_card_view_t& view( ) const noexcept {
			return m_view;
		}

		// speedrun.com knows the player by the name they gave.
		bool runner_found( ) const noexcept {
			return m_found;
		}

		// what stands in for the runs; empty while they show.
		const char* runs_note( ) const noexcept {
			return m_noted ? m_runs_note : "";
		}

	private:
		std::uint64_t steam_id( ) const;

		bool bind( );
		void frame( const frame_event_t& event );
		void publish( );

		const char* speedrun_name( ) const;
		void        ask_runs( );
		void        take_runs( const speedrun::result_t& result );
		void        say( const char* note, const char* button = nullptr );
		void        say_nothing( );

		ui_model_t    m_model{ invalid_model };
		std::uint32_t m_board_revision{ };
		setting_id_t  m_name_setting{ invalid_setting };
		AvatarCache   m_avatars;

		// speedrun.com: the name last asked for, when, and the request out.
		speedrun::Boards       m_speedrun;
		std::string            m_asked_name;
		std::int64_t           m_asked_at{ };
		speedrun::request_id_t m_request{ speedrun::invalid_request };
		std::int64_t           m_now{ };
		bool                   m_found{ };  // it answered with a player

		// the name as Settings has it now, and how long it has been that.
		std::string m_typed_name;
		float       m_name_age{ };

		// bound values.
		player_card_view_t m_view{ };
		char               m_avatar[ 48 ]{ };
		bool               m_known{ };    // the boards answered
		bool               m_waiting{ };  // their first answer is still out

		// what stands in for the runs, and a button under it. their texts stay while they fade out.
		bool m_noted{ };
		bool m_buttoned{ };
		char m_runs_note[ 96 ]{ };
		char m_button[ 32 ]{ };
	};
}
