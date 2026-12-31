#include "hud_timer.h"

#include "checkpoints.h"
#include "client.h"
#include "coop/coop_link.h"
#include "report.h"
#include "text.h"
#include "triggers/split_triggers.h"
#include "workshop/local_maps.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace p2sr::hud {
	namespace {
		constexpr auto most_splits = static_cast< std::int32_t >( TimerElement::max_splits );

		constexpr option_t splits_option{
		    "splits", "Splits shown", option_type_t::number, most_splits, 0, most_splits, 1, nullptr, 0, nullptr, nullptr };

		// the choice's index plus one.
		constexpr setting_choice_t decimal_choices[]{ { "1", "1" }, { "2", "2" } };
		constexpr option_t         decimals_option{
            "decimals", "Decimal places", option_type_t::choice, 1, 0, 0, 0, decimal_choices, 2, nullptr, nullptr };

		// the hit that completed the checkpoint named name; split_count( )
		// while it isn't reached.
		std::size_t checkpoint_hit( const timer::Timer& timer, const char* name ) noexcept {
			std::size_t index = timer.split_count( );
			while( index > 0 ) {
				player_split_t player{ };
				const char*    hit = timer.splits( )[ --index ].m_split.m_name;
				if( std::strcmp( hit, name ) == 0 ||
				    ( player_split( hit, player ) && std::strcmp( player.m_checkpoint, name ) == 0 ) )
					return index;
			}

			return timer.split_count( );
		}

		// a time against another as shown: both rounded first, so the delta is
		// what the two times on the screen differ by.
		struct shown_delta_t {
			char m_text[ 16 ]{ };
			bool m_known{ };
			bool m_ahead{ };
			bool m_behind{ };
		};

		shown_delta_t delta_of( std::int32_t ticks, std::int32_t reference, float interval_per_tick ) noexcept {
			shown_delta_t delta{ };
			std::int64_t  centiseconds{ };
			delta.m_known = timer::delta_centiseconds( ticks, reference, centiseconds, interval_per_tick );
			if( !delta.m_known )
				return delta;

			timer::format_delta_centiseconds( centiseconds, delta.m_text, sizeof( delta.m_text ) );
			delta.m_ahead  = centiseconds < 0;
			delta.m_behind = centiseconds > 0;

			return delta;
		}

		// the coop partner's delta at the attempt's split index: the shared run's
		// time there against the partner's PB time at it. unknown without a linked
		// partner or a PB time there.
		shown_delta_t partner_delta( const coop::Link& link, const timer::Timer& timer, std::size_t index ) noexcept {
			if( index >= timer.split_count( ) )
				return { };

			return delta_of( timer.splits( )[ index ].m_split.m_ticks, link.partner_pb_split( index ),
			                 timer.interval_per_tick( ) );
		}

		// which of the attempt's first count checkpoints has that name; count for none.
		std::size_t find_checkpoint( const timer::Timer& timer, std::size_t count, const char* name ) noexcept {
			std::size_t index = 0;
			while( index < count && std::strcmp( timer.checkpoints( )[ index ].m_split.m_name, name ) != 0 )
				++index;

			return index;
		}
	}

	void trim_decimals( char* text, std::size_t decimals ) noexcept {
		char* point = text ? std::strchr( text, '.' ) : nullptr;
		if( !point )
			return;

		// the digits after the point, then whatever follows them.
		std::size_t digits = 0;
		while( decimal_digit( point[ 1 + digits ] ) )
			++digits;

		if( digits <= decimals )
			return;

		// cut them, and the point too when none stay.
		char* keep = decimals ? point + 1 + decimals : point;
		std::memmove( keep, point + 1 + digits, std::strlen( point + 1 + digits ) + 1 );
	}

	std::size_t split_window( std::size_t count, std::size_t focus, std::size_t shown ) noexcept {
		if( shown >= count )
			return 0;

		// the focus row and the next one end the window when they can.
		const std::size_t end = focus + 2 < shown ? shown : focus + 2;
		return std::min( end - shown, count - shown );
	}

	TimerElement::TimerElement( ) : HudElement{ "timer", "Timer" } {
		place( anchor_t::top_left, margin_x, margin_y );
		placed_before( 0.025f, 0.044f );
		hidden_in( layout_id_t::fullgame );
		shared_with_mods( "hud" );

		option( on( "chamber", "Chamber name" ) );
		option( on( "pace", "Pace" ) );
		option( on( "comparison", "Comparison" ) );
		option( splits_option, m_most_splits );
		option( decimals_option, m_decimals );
		option( off( "sum_of_best", "Sum of best" ) );
		option( on( "gold_flash", "Gold highlight" ), m_gold_flash );

		// the time and its deltas.
		value( "chamber", m_chamber );
		value( "time", m_time_parts.m_whole );
		value( "time_fraction", m_time_parts.m_fraction );
		value( "delta", m_delta );
		value( "delta_ahead", m_delta_ahead );
		value( "delta_behind", m_delta_behind );
		value( "partner_delta", m_partner_delta );
		value( "partner", m_partner );
		value( "partner_ahead", m_partner_ahead );
		value( "partner_behind", m_partner_behind );
		value( "partner_orange", m_partner_orange );

		// what is compared, and the splits.
		value( "comparison_name", m_comparison_name );
		value( "comparison_place", m_comparison_place );
		value( "comparison_time", m_comparison_time );
		value( "sum_of_best", m_sum_of_best );
		value( "partner_column", m_partner_column );
		value( "split_pills", m_split_pills );

		ui_field_t fields[ 13 + pill_field_count ]{
		    { "name", ui_value_t::text, offsetof( split_row_t, m_name ), sizeof( split_row_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( split_row_t, m_time ), sizeof( split_row_t::m_time ) },
		    { "delta", ui_value_t::text, offsetof( split_row_t, m_delta ), sizeof( split_row_t::m_delta ) },
		    { "target", ui_value_t::toggle, offsetof( split_row_t, m_target ), 0 },
		    { "current", ui_value_t::toggle, offsetof( split_row_t, m_current ), 0 },
		    { "ahead", ui_value_t::toggle, offsetof( split_row_t, m_ahead ), 0 },
		    { "behind", ui_value_t::toggle, offsetof( split_row_t, m_behind ), 0 },
		    { "gold", ui_value_t::toggle, offsetof( split_row_t, m_gold ), 0 },
		    { "partner_delta", ui_value_t::text, offsetof( split_row_t, m_partner_delta ),
		      sizeof( split_row_t::m_partner_delta ) },
		    { "partner", ui_value_t::toggle, offsetof( split_row_t, m_partner ), 0 },
		    { "partner_ahead", ui_value_t::toggle, offsetof( split_row_t, m_partner_ahead ), 0 },
		    { "partner_behind", ui_value_t::toggle, offsetof( split_row_t, m_partner_behind ), 0 },
		    { "flash", ui_value_t::toggle, offsetof( split_row_t, m_flash ), 0 },
		};

		pill_fields( offsetof( split_row_t, m_blue ), offsetof( split_row_t, m_orange ), fields + 13 );
		rows( "splits", fields, m_rows, m_row_count );
	}

	const timer::Timer& TimerElement::cm_timer( ) const noexcept {
		return get< timer::Timer >( );
	}

	const coop::Link& TimerElement::link( ) const noexcept {
		return get< coop::Link >( );
	}

	TimerElement::basis_t TimerElement::basis( ) const noexcept {
		const timer::Timer& timer = cm_timer( );

		return { timer.state( ), timer.split_count( ), timer.revision( ), get< triggers::SplitTriggers >( ).matcher( ).revision( ),
		         link( ).partner_pb_ticks( ) };
	}

	void TimerElement::level_started( const char* map ) {
		copy_text( m_level, get< workshop::LocalMaps >( ).names( ).shown( map ) );
		m_level_new = true;

		// a restart or a new map: none of this level's splits is reached until an attempt runs. a watched demo's map
		// loading again (a seek back) keeps its run.
		const timer::Timer& timer = cm_timer( );

		if( timer.state( ) != timer::timer_state_t::running && !timer.watching( ) )
			m_hits_stale = true;
	}

	void TimerElement::report( Report& report ) const {
		HudElementBase::report( report );

		// what the splits and their colours are measured against. a board run's name is a player's, so its time stands for it.
		const timer::Timer& timer = cm_timer( );
		report.value( "comparison", timer::comparison_id( timer.comparison( ) ) );
		report.value( "comparison_ticks", timer.compare_ticks( ) );
		report.value( "comparison_splits", static_cast< int >( timer.compare_split_count( ) ) );
		report.value( "partner_delta", m_partner );
	}

	void TimerElement::update( const hud_frame_t& frame ) {
		const timer::Timer& timer = cm_timer( );

		// a new attempt's splits are its own.
		if( timer.state( ) == timer::timer_state_t::running || timer.watching( ) )
			m_hits_stale = false;

		// a gold's highlight ends with its animation.
		const bool flash_over = m_flashing && frame.m_clock >= m_flash_until;
		if( flash_over )
			m_flashing = false;

		// only these work the splits out again; the ticks alone never do.
		const basis_t now = basis( );

		if( fresh( ) || m_level_new || flash_over || now != m_basis ) {
			flash_new_golds( frame.m_clock );
			m_basis       = now;
			m_level_new   = false;
			m_checkpoints = timer.checkpoint_count( );

			update_splits( );
			m_sample = frame.m_editing && m_row_count == 0;

			if( m_sample )
				add_sample_rows( );

			keep_in_view( );
			show_comparison( );

			// the editor has a name and a comparison even without a map.
			copy_text( m_chamber, m_level[ 0 ] == '\0' && frame.m_editing ? "Chamber" : m_level );

			if( m_comparison[ 0 ] == '\0' && frame.m_editing )
				copy_text( m_comparison, "PB" );

			name_comparison( );
		}

		m_partner_orange = frame.m_state.m_coop_role == coop_role_t::host;
		show_pace( );
		show_time( );
	}

	// a split just reached that set a gold lights its row up;
	// a restart takes the lit one away.
	void TimerElement::flash_new_golds( double now ) {
		const timer::Timer& timer = cm_timer( );
		const bool          flash = m_gold_flash && !fresh( ) && !m_hits_stale;
		m_flashing                = m_flashing && m_flash_split < timer.checkpoint_count( );

		for( std::size_t index = m_checkpoints; flash && index < timer.checkpoint_count( ); ++index ) {
			if( !timer.checkpoints( )[ index ].m_new_gold )
				continue;

			m_flashing    = true;
			m_flash_split = index;
			m_flash_until = now + gold_flash_seconds;
		}
	}

	// what the comparison gives once the splits are worked out: the sum of
	// best, this player's and the partner's delta, and what is compared.
	void TimerElement::show_comparison( ) {
		const timer::Timer& timer = cm_timer( );

		// the sum of best with this attempt's golds.
		if( m_sample )
			copy_text( m_sum_of_best, "8.83" );
		else
			display::format_time( timer.chamber_sum_of_best( ), m_sum_of_best, sizeof( m_sum_of_best ),
			                      timer.interval_per_tick( ) );

		trim( m_sum_of_best );

		// the last split reached.
		const std::size_t          reached = reached_count( );
		const timer::live_split_t* last    = reached ? &timer.checkpoints( )[ reached - 1 ] : nullptr;
		show_split_delta( last );
		show_partner_delta( last );

		// what is compared and its final time: "AngerySnek (WR)" and "16.31".
		copy_text( m_comparison, timer.compare_label( ) );
		m_comparison_time[ 0 ] = '\0';

		if( timer.compare_ticks( ) != no_time )
			display::format_time( timer.compare_ticks( ), m_comparison_time, sizeof( m_comparison_time ),
			                      timer.interval_per_tick( ) );

		trim( m_comparison_time );
		m_pace = no_time;
	}

	// "AngerySnek (WR)" in its two parts. a name can have a parenthesis of its own, so the place is the last one, and
	// what is too long for a place belongs to the name.
	void TimerElement::name_comparison( ) {
		const char* place = std::strrchr( m_comparison, '(' );
		if( !place || place == m_comparison || place[ -1 ] != ' ' || std::strlen( place ) >= sizeof( m_comparison_place ) )
			place = "";

		copy_text( m_comparison_place, place );
		copy_text( m_comparison_name, m_comparison );

		// without the space before the place.
		if( place[ 0 ] )
			m_comparison_name[ place - m_comparison - 1 ] = '\0';
	}

	// the pace: a finished attempt's time against the comparison's
	// final time, else the last split's delta against the comparison.
	void TimerElement::show_split_delta( const timer::live_split_t* last ) {
		const timer::Timer& timer = cm_timer( );
		shown_delta_t       delta{ };

		if( timer.state( ) == timer::timer_state_t::finished )
			delta = delta_of( timer.ticks( ), timer.compare_ticks( ), timer.interval_per_tick( ) );
		else if( last ) {
			const split_t* compare = timer::find_split( timer.compare_splits( ), timer.compare_split_count( ),
			                                            last->m_split.m_name );
			if( compare )
				delta = delta_of( last->m_split.m_ticks, compare->m_ticks, timer.interval_per_tick( ) );
		}

		// nothing to compare: empty.
		copy_text( m_delta, delta.m_text );
		trim( m_delta );
		m_delta_ahead  = delta.m_ahead;
		m_delta_behind = delta.m_behind;
	}

	// the partner's pace under this player's, at the same split.
	void TimerElement::show_partner_delta( const timer::live_split_t* last ) {
		const timer::Timer& timer = cm_timer( );
		shown_delta_t       delta{ };

		if( last )
			delta = partner_delta( link( ), timer, checkpoint_hit( timer, last->m_split.m_name ) );

		copy_text( m_partner_delta, delta.m_text );
		trim( m_partner_delta );
		m_partner        = delta.m_known;
		m_partner_ahead  = delta.m_ahead;
		m_partner_behind = delta.m_behind;
	}

	// against a board run without splits, the pace stands in for the
	// split delta while running: formatted only when it moves.
	void TimerElement::show_pace( ) {
		const timer::Timer& timer = cm_timer( );

		// did it move?
		const std::int32_t pace = timer.state( ) == timer::timer_state_t::running ? timer.pace( ) : no_time;
		if( pace == no_time || pace == m_pace )
			return;

		m_pace = pace;
		timer::format_delta( pace, m_delta, sizeof( m_delta ), timer.interval_per_tick( ) );
		trim( m_delta );
		m_delta_ahead  = pace < 0;
		m_delta_behind = pace > 0;
	}

	// the time changes every tick while running; formatted only then.
	void TimerElement::show_time( ) {
		const timer::Timer& timer = cm_timer( );
		const std::int32_t  ticks = timer.state( ) == timer::timer_state_t::idle ? 0 : timer.ticks( );
		if( ticks == m_ticks && !fresh( ) )
			return;

		m_ticks = ticks;
		display::format_time( ticks, m_time, sizeof( m_time ), timer.interval_per_tick( ) );
		trim( m_time );
		display::split_time( m_time, m_time_parts );
	}

	// how many of the timer's checkpoints this attempt reached: after a
	// restart, the last attempt's splits are no hits of this one.
	std::size_t TimerElement::reached_count( ) const noexcept {
		return m_hits_stale ? 0 : cm_timer( ).checkpoint_count( );
	}

	void TimerElement::update_splits( ) {
		const timer::Timer& timer         = cm_timer( );
		const split_t*      compare       = timer.compare_splits( );
		const std::size_t   compare_count = timer.compare_split_count( );
		const std::size_t   live_count    = reached_count( );
		m_row_count                       = 0;

		// a comparison known by its final time only (a WR) has no split times.
		const bool compare_timed = std::any_of( compare, compare + compare_count,
		                                        []( const split_t& split ) { return split.m_ticks != no_time; } );

		// the map's split triggers from its load, hit or not.
		const char*       rules[ max_splits ];
		const std::size_t rule_count = get< triggers::SplitTriggers >( ).matcher( ).split_names( rules, max_splits );

		std::array< split_t, max_splits > names{ };
		std::array< split_t, max_splits > route{ };

		for( std::size_t index = 0; index < rule_count; ++index )
			copy_text( names[ index ].m_name, rules[ index ] );

		// a row for each of their checkpoints.
		const std::size_t route_count = fold_checkpoints( names.data( ), rule_count, route.data( ), route.size( ) );

		for( std::size_t index = 0; index < route_count; ++index ) {
			const char*       name       = route[ index ].m_name;
			const std::size_t live_index = find_checkpoint( timer, live_count, name );
			add_split_row( name, live_index, timer::find_split( compare, compare_count, name ), compare_timed );
		}

		// a split that isn't in the set (a mod's) follows them.
		for( std::size_t index = 0; index < live_count; ++index ) {
			const char* name = timer.checkpoints( )[ index ].m_split.m_name;
			if( !timer::find_split( route.data( ), route_count, name ) )
				add_split_row( name, index, timer::find_split( compare, compare_count, name ), compare_timed );
		}

		// without a set: the comparison's splits past this attempt's.
		for( std::size_t index = live_count; route_count == 0 && index < compare_count; ++index )
			add_split_row( compare[ index ].m_name, live_count, &compare[ index ], compare_timed );
	}

	// one row: a split this attempt reached (live_index below reached_count( )) or one ahead, against the comparison's
	// split of the same name (reference). a row the comparison never reached, for either player, shows only once this
	// attempt reaches it.
	void TimerElement::add_split_row( const char* name, std::size_t live_index, const split_t* reference,
	                                  bool compare_timed ) {
		if( m_row_count == max_splits )
			return;

		// its name and the players' pills.
		const timer::Timer& timer    = cm_timer( );
		const float         interval = timer.interval_per_tick( );
		const auto* const   live     = live_index < reached_count( ) ? &timer.checkpoints( )[ live_index ] : nullptr;
		split_row_t&        out      = m_rows[ m_row_count ];
		out                          = { };
		name_split_row( name, out );

		// does it show? a trigger set's split the comparison lacks is in its route
		// without a time.
		const bool timed    = reference && reference->m_ticks != no_time;
		const bool reached  = live || out.m_blue.m_reached || out.m_orange.m_reached;
		const bool compared = timed || out.m_blue.m_compared || out.m_orange.m_compared;
		if( !split_row_shown( reached, compared, compare_timed ) )
			return;

		++m_row_count;

		// not reached: the comparison's time is the target, in the time column, and
		// the delta waits for the split. the first such row is the next to reach.
		if( !live ) {
			const bool first = std::none_of( m_rows.begin( ), m_rows.begin( ) + ( m_row_count - 1 ),
			                                 []( const split_row_t& row ) { return row.m_current; } );
			out.m_current    = timer.state( ) == timer::timer_state_t::running && first;
			out.m_target     = timed;
			display::format_time( timed ? reference->m_ticks : no_time, out.m_time, sizeof( out.m_time ), interval );

			return;
		}

		// reached: this attempt's time, and whether it set a gold.
		display::format_time( live->m_split.m_ticks, out.m_time, sizeof( out.m_time ), interval );
		out.m_gold  = live->m_new_gold;
		out.m_flash = m_flashing && live_index == m_flash_split;

		// missing where the comparison has no time (the WR has no splits).
		shown_delta_t delta{ };
		if( reference )
			delta = delta_of( live->m_split.m_ticks, reference->m_ticks, interval );

		copy_text( out.m_delta, delta.m_known ? delta.m_text : display::missing_text );
		out.m_ahead  = delta.m_ahead;
		out.m_behind = delta.m_behind;

		// the partner's.
		const shown_delta_t partner = partner_delta( link( ), timer, checkpoint_hit( timer, name ) );
		copy_text( out.m_partner_delta, partner.m_text );
		out.m_partner        = partner.m_known;
		out.m_partner_ahead  = partner.m_ahead;
		out.m_partner_behind = partner.m_behind;
	}

	// a coop checkpoint's players, each against the same player in the
	// comparison; a row of one player's only is named without
	// its colour, which its pill shows.
	void TimerElement::name_split_row( const char* name, split_row_t& out ) const {
		const timer::Timer&  timer = cm_timer( );
		timer::row_players_t row{ };
		timer.players( name, row );

		// after a restart nobody has reached it yet.
		if( m_hits_stale ) {
			for( timer::player_pill_t& pill : row.m_players ) {
				pill.m_ticks = no_time;
				pill.m_gold  = false;
			}
		}

		copy_text( out.m_name, row.m_name );
		pill_view( row.m_players[ 0 ], out.m_blue, timer.interval_per_tick( ) );
		pill_view( row.m_players[ 1 ], out.m_orange, timer.interval_per_tick( ) );
	}

	// as many rows as the options ask for, with the one that counts now among them.
	void TimerElement::keep_in_view( ) {
		// the partner's column shows while any split has their delta, unless
		// the players' pills show: they hold the partner's delta already.
		const auto rows_end = m_rows.begin( ) + m_row_count;

		m_split_pills    = std::any_of( m_rows.begin( ), rows_end, []( const split_row_t& row ) {
            return row.m_blue.m_shown || row.m_orange.m_shown;
        } );
		m_partner_column = !m_split_pills && std::any_of( m_rows.begin( ), rows_end, []( const split_row_t& row ) {
			return row.m_partner;
		} );

		// the row to keep in view: the next to reach, else the first not
		// reached (before a run), else the end.
		std::size_t focus = 0;
		while( focus < m_row_count && !m_rows[ focus ].m_current )
			++focus;

		if( focus == m_row_count ) {
			focus = 0;
			while( focus < m_row_count && m_rows[ focus ].m_delta[ 0 ] != '\0' )
				++focus;
		}

		// the rows around it move to the front.
		const std::size_t shown = std::min( m_row_count, static_cast< std::size_t >( m_most_splits ) );
		const auto        first = m_rows.begin( ) + split_window( m_row_count, focus, shown );

		if( first != m_rows.begin( ) )
			std::copy( first, first + shown, m_rows.begin( ) );

		m_row_count = shown;

		// with the decimals the options ask for.
		for( std::size_t index = 0; index < m_row_count; ++index ) {
			split_row_t& row = m_rows[ index ];
			trim( row.m_time );
			trim( row.m_delta );
			trim( row.m_partner_delta );
			trim( row.m_blue.m_text );
			trim( row.m_orange.m_text );
		}
	}

	void TimerElement::format_splits( char* line, std::size_t size ) const noexcept {
		if( !line || size == 0 )
			return;

		// "Entry x, Button -*": reached, or not, and the next.
		line[ 0 ]        = '\0';
		std::size_t used = 0;
		for( std::size_t index = 0; index < m_row_count && used < size; ++index ) {
			const split_row_t& row     = m_rows[ index ];
			const char*        comma   = index ? ", " : "";
			const char*        reached = row.m_delta[ 0 ] ? "x" : "-";
			const char*        next    = row.m_current ? "*" : "";

			const int written = std::snprintf( line + used, size - used, "%s%s %s%s", comma, row.m_name, reached,
			                                   next );
			if( written < 0 )
				break;

			used += static_cast< std::size_t >( written );
		}
	}

	// what an attempt in progress shows.
	void TimerElement::add_sample_rows( ) {
		split_row_t& entry = m_rows[ m_row_count++ ];
		entry              = { };
		copy_text( entry.m_name, "Entry" );
		copy_text( entry.m_time, "1.96" );
		copy_text( entry.m_delta, "-0.04" );
		entry.m_ahead = true;
		entry.m_gold  = true;

		split_row_t& button = m_rows[ m_row_count++ ];
		button              = { };
		copy_text( button.m_name, "Button" );
		copy_text( button.m_time, "5.12" );
		copy_text( button.m_delta, "+0.11" );
		button.m_behind = true;

		split_row_t& exit = m_rows[ m_row_count++ ];
		exit              = { };
		copy_text( exit.m_name, "Exit" );
		copy_text( exit.m_time, "9.41" );
		exit.m_target  = true;
		exit.m_current = true;
	}
}
