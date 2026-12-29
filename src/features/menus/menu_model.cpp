#include "menu_model.h"

#include "challenge_mode/cm_model.h"
#include "cm_maps.h"
#include "display_format.h"
#include "text.h"
#include "run/timer.h"
#include "workshop/workshop_run.h"

#include <array>
#include <cstdio>
#include <cstring>

namespace p2sr::menu {
	namespace {
		const char* chamber_name( const char* map ) noexcept {
			const cm_map_t* chamber = find_cm_map( map );
			return chamber ? chamber->m_name : map;
		}

		// the last chamber, with the player's PB when the store has one.
		void build_continue( const Store& store, const char* map, const cm::board_entry_t& board, menu_view_t& view ) {
			view.m_has_continue = true;
			copy_text( view.m_continue_map, map );
			copy_text( view.m_continue_name, chamber_name( map ) );
			display::format_time( board.m_world_record_ticks, view.m_world_record, sizeof( view.m_world_record ) );

			if( board.m_rank > 0 )
				display::format_rank( board.m_rank, view.m_rank, sizeof( view.m_rank ) );

			chamber_stats_t stats{ };
			if( !store.chamber( map, "cm", stats ) )
				return;

			bool behind{ };
			display::format_time( stats.m_pb_ticks, view.m_pb, sizeof( view.m_pb ) );
			display::format_gap( stats.m_pb_ticks, board.m_world_record_ticks, view.m_gap, sizeof( view.m_gap ), behind );
		}
	}

	void build_view( const Store& store, const char* last_map, const cm::board_entry_t& board, menu_view_t& view ) {
		// nothing known yet.
		view = { };
		copy_text( view.m_pb, display::missing_text );
		copy_text( view.m_world_record, display::missing_text );
		copy_text( view.m_gap, display::missing_text );

		if( last_map && last_map[ 0 ] )
			build_continue( store, last_map, board, view );
	}
}
