#pragma once

#include "private_member.h"
#include "workshop/workshop_finish.h"
#include "workshop/workshop_run.h"
#include "workshop/workshop_screen.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// what the Workshop's screens show, which only their documents read.
namespace p2sr::tests {
	using workshop::WorkshopScreen;

	using page_rows_t = std::array< WorkshopScreen::row_t, WorkshopScreen::row_capacity >;

	inline std::int32_t WorkshopScreen::* g_page_list{ };
	inline std::int32_t WorkshopScreen::* g_page_players{ };
	inline std::int32_t WorkshopScreen::* g_page_total{ };
	inline std::int32_t WorkshopScreen::* g_page_marked{ };
	inline std::uint32_t WorkshopScreen::* g_page_request{ };
	inline page_rows_t WorkshopScreen::* g_page_rows{ };
	inline WorkshopScreen::card_t WorkshopScreen::* g_page_card{ };
	inline WorkshopScreen::progress_t WorkshopScreen::* g_page_progress{ };
	inline workshop::MapAbout WorkshopScreen::* g_page_about{ };
	inline ChamberBackdrop WorkshopScreen::* g_page_backdrop{ };
	inline bool WorkshopScreen::* g_page_confirm{ };
	inline bool WorkshopScreen::* g_page_empty{ };
	inline char ( WorkshopScreen::*g_page_note )[ 160 ]{ };
	inline const workshop::map_t* ( WorkshopScreen::*g_page_map )( std::int32_t row ) const noexcept { };

	template struct private_member_t< g_page_list, &WorkshopScreen::m_list >;
	template struct private_member_t< g_page_players, &WorkshopScreen::m_players >;
	template struct private_member_t< g_page_total, &WorkshopScreen::m_total >;
	template struct private_member_t< g_page_marked, &WorkshopScreen::m_marked >;
	template struct private_member_t< g_page_request, &WorkshopScreen::m_request >;
	template struct private_member_t< g_page_rows, &WorkshopScreen::m_rows >;
	template struct private_member_t< g_page_card, &WorkshopScreen::m_card >;
	template struct private_member_t< g_page_progress, &WorkshopScreen::m_progress >;
	template struct private_member_t< g_page_about, &WorkshopScreen::m_about >;
	template struct private_member_t< g_page_backdrop, &WorkshopScreen::m_backdrop >;
	template struct private_member_t< g_page_confirm, &WorkshopScreen::m_confirm >;
	template struct private_member_t< g_page_empty, &WorkshopScreen::m_empty >;
	template struct private_member_t< g_page_note, &WorkshopScreen::m_note >;
	template struct private_member_t< g_page_map, &WorkshopScreen::map >;

	class WorkshopPage {
	public:
		explicit WorkshopPage( const WorkshopScreen& screen ) noexcept : m_screen{ screen } {
		}

		workshop::list_t list( ) const noexcept {
			return static_cast< workshop::list_t >( m_screen.*g_page_list );
		}

		workshop::players_t players( ) const noexcept {
			return static_cast< workshop::players_t >( m_screen.*g_page_players );
		}

		// the number of the question whose answer it takes.
		std::uint32_t request( ) const noexcept {
			return m_screen.*g_page_request;
		}

		std::int32_t map_count( ) const noexcept {
			return m_screen.*g_page_total;
		}

		// null without such a row.
		const workshop::map_t* map( std::int32_t row ) const noexcept {
			return ( m_screen.*g_page_map )( row );
		}

		// a bound row.
		const WorkshopScreen::row_t& row( std::int32_t row ) const noexcept {
			return ( m_screen.*g_page_rows )[ row_window_slot( row, WorkshopScreen::row_capacity ) ];
		}

		std::int32_t marked( ) const noexcept {
			return m_screen.*g_page_marked;
		}

		const WorkshopScreen::card_t& card( ) const noexcept {
			return m_screen.*g_page_card;
		}

		// the card's facts, description and comments.
		const workshop::MapAbout::shown_t& about( ) const noexcept {
			return ( m_screen.*g_page_about ).shown( );
		}

		// whether Delete waits for its second press.
		bool confirming( ) const noexcept {
			return m_screen.*g_page_confirm;
		}

		const ChamberBackdrop& backdrop( ) const noexcept {
			return m_screen.*g_page_backdrop;
		}

		const WorkshopScreen::progress_t& progress( ) const noexcept {
			return m_screen.*g_page_progress;
		}

		// what the empty list says; "" while it has maps.
		const char* note( ) const noexcept {
			return m_screen.*g_page_empty ? m_screen.*g_page_note : "";
		}

	private:
		const WorkshopScreen& m_screen;
	};

	// -- a map's end --

	inline workshop::finish_view_t workshop::FinishScreen::* g_finish_view{ };
	inline workshop::result_t workshop::WorkshopRun::* g_run_result{ };

	template struct private_member_t< g_finish_view, &workshop::FinishScreen::m_view >;
	template struct private_member_t< g_run_result, &workshop::WorkshopRun::m_result >;

	// the attempt that runs, or the last one.
	inline const workshop::result_t& run_result( const workshop::WorkshopRun& run ) noexcept {
		return run.*g_run_result;
	}

	// what the panel says of it.
	inline const workshop::finish_view_t& shown_finish( const workshop::FinishScreen& panel ) noexcept {
		return panel.*g_finish_view;
	}
}
