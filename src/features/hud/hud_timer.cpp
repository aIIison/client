#include "hud_elements.h"

#include "checkpoints.h"
#include "coop/coop_link.h"
#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

// the HUD's challenge mode timer: the time, the pace against what is compared, the splits and the
// coop partner's deltas.
namespace p2sr::hud {
	namespace {
		// the timer's decimal places: the choice's index plus one.
		constexpr setting_choice_t decimal_choices[]{ { "1", "1" }, { "2", "2" } };
		constexpr option_t         timer_table[]{
            on( "chamber", "Chamber name" ),
            on( "pace", "Pace" ),
            on( "comparison", "Comparison" ),
            { "splits", "Splits shown", option_type_t::number, static_cast< std::int32_t >( Hud::max_splits ), 0,
		              static_cast< std::int32_t >( Hud::max_splits ), 1, nullptr, 0, nullptr, nullptr },
            { "decimals", "Decimal places", option_type_t::choice, 1, 0, 0, 0, decimal_choices, 2, nullptr, nullptr },
            on( "sum_of_best", "Sum of best" ),
            on( "gold_flash", "Gold highlight" ),
        };

		// the values' indexes of the options the HUD itself reads.
		constexpr std::size_t timer_splits{ common_option_count + 3 };
		constexpr std::size_t timer_decimals{ common_option_count + 4 };
		constexpr std::size_t timer_gold_flash{ common_option_count + 6 };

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

		// the coop partner's delta at the attempt's split index: the shared
		// run's time there against the partner's PB time at it, worked out
		// and formatted as this player's own is, so both subtract the times
		// as shown. hidden without a linked partner or a PB time there.
		void partner_values( const coop::Link* link, const timer::Timer& timer, std::size_t index, char* text,
		                     std::size_t size, bool& shown, bool& ahead, bool& behind ) noexcept {
			std::int64_t centiseconds{ };
			shown = link && index < timer.split_count( ) &&
			        timer::delta_centiseconds( timer.splits( )[ index ].m_split.m_ticks,
			                                   link->partner_pb_split( index ), centiseconds,
			                                   timer.interval_per_tick( ) );
			ahead = behind = false;
			text[ 0 ]      = '\0';

			if( !shown )
				return;

			timer::format_delta_centiseconds( centiseconds, text, size );
			ahead  = centiseconds < 0;
			behind = centiseconds > 0;
		}
	}

	const option_table_t timer_options{ timer_table, std::size( timer_table ) };

	void trim_decimals( char* text, std::size_t decimals ) noexcept {
		char* point = text ? std::strchr( text, '.' ) : nullptr;
		if( !point )
			return;

		// the digits after the point, then whatever follows them.
		std::size_t digits = 0;
		while( point[ 1 + digits ] >= '0' && point[ 1 + digits ] <= '9' )
			++digits;

		if( digits <= decimals )
			return;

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

	void Hud::bind_timer( model_binder_t& bind ) {
		ui_field_t split_fields[ 13 + pill_field_count ]{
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

		pill_fields( offsetof( split_row_t, m_blue ), offsetof( split_row_t, m_orange ), split_fields + 13 );

		bind.value( "chamber", m_chamber );
		bind.value( "challenge_mode", m_challenge_mode );
		bind.value( "time", m_time );
		bind.value( "delta", m_delta );
		bind.value( "delta_ahead", m_delta_ahead );
		bind.value( "delta_behind", m_delta_behind );
		bind.value( "partner_delta", m_partner_delta );
		bind.value( "partner", m_partner );
		bind.value( "partner_ahead", m_partner_ahead );
		bind.value( "partner_behind", m_partner_behind );
		bind.value( "comparison", m_comparison );
		bind.value( "sum_of_best", m_sum_of_best );
		bind.list( "splits", split_fields, m_splits.data( ), m_split_count );
	}

	void Hud::timer_options_changed( const option_values_t& before, const option_values_t& view ) {
		if( before[ timer_splits ] == view[ timer_splits ] && before[ timer_decimals ] == view[ timer_decimals ] )
			return;

		// the next frame works the comparison out again.
		show_timer( );
		m_last_split_count = static_cast< std::size_t >( -1 );
	}

	void Hud::update_timer( ) {
		const timer::Timer& timer = *m_sources.m_timer;

		// splits, a state change or a new comparison (or a map change) work
		// the splits out again; the ticks alone never do. the partner's PB
		// comes with the run's start and splits, but the host may learn it
		// from the guest's setting only later.
		const auto          timer_state    = static_cast< std::int32_t >( timer.state( ) );
		const std::int32_t  partner_pb     = m_sources.m_link ? m_sources.m_link->partner_pb_ticks( ) : no_time;
		const std::uint32_t route_revision = m_sources.m_triggers ? m_sources.m_triggers->revision( ) : 0;

		if( timer.state( ) == timer::timer_state_t::running || timer.watching( ) )
			m_hits_stale = false;

		// a gold's highlight ends with its animation; still, this is one branch.
		if( m_flashing && m_clock >= m_flash_until ) {
			m_flashing         = false;
			m_last_split_count = static_cast< std::size_t >( -1 );
		}

		if( timer.split_count( ) != m_last_split_count || timer_state != m_last_timer_state ||
		    partner_pb != m_last_partner_pb || timer.revision( ) != m_last_timer_revision ||
		    route_revision != m_last_route_revision ) {
			flash_new_golds( );
			m_last_route_revision   = route_revision;
			m_last_split_count      = timer.split_count( );
			m_last_checkpoint_count = timer.checkpoint_count( );
			m_last_timer_state      = timer_state;
			m_last_partner_pb       = partner_pb;
			m_last_timer_revision   = timer.revision( );

			update_splits( );
			show_comparison( );
		}

		show_pace( );
		show_time( );
	}

	// a split just reached that set a gold lights its row up;
	// a restart takes the lit one away.
	void Hud::flash_new_golds( ) {
		const timer::Timer& timer = *m_sources.m_timer;
		const bool          flash = m_last_split_count != static_cast< std::size_t >( -1 ) && !m_hits_stale &&
		                   m_views[ timer_element ][ timer_gold_flash ] != 0;
		m_flashing = m_flashing && m_flash_split < timer.checkpoint_count( );

		for( std::size_t index = m_last_checkpoint_count; flash && index < timer.checkpoint_count( ); ++index ) {
			if( !timer.checkpoints( )[ index ].m_new_gold )
				continue;

			m_flashing    = true;
			m_flash_split = index;
			m_flash_until = m_clock + gold_flash_seconds;
		}
	}

	// what the comparison gives once the splits are worked out: the sum of
	// best, this player's and the partner's delta, and what is compared.
	void Hud::show_comparison( ) {
		const timer::Timer& timer = *m_sources.m_timer;

		// the sum of best with this attempt's golds.
		display::format_time( timer.chamber_sum_of_best( ), m_sum_of_best_full, sizeof( m_sum_of_best_full ),
		                      timer.interval_per_tick( ) );
		trim_into( m_sum_of_best, sizeof( m_sum_of_best ), m_sum_of_best_full );
		push( "sum_of_best" );

		// the last split reached.
		const timer::live_split_t* last = timer.checkpoint_count( ) && !m_hits_stale
		                                      ? &timer.checkpoints( )[ timer.checkpoint_count( ) - 1 ]
		                                      : nullptr;
		show_split_delta( last );

		// what is compared and its final time: "vs AngerySnek (WR) 16.31".
		char target[ 16 ];
		timer::format_time( timer.compare_ticks( ), target, sizeof( target ), timer.interval_per_tick( ) );
		trim_decimals( target, decimals( ) );

		if( timer.compare_ticks( ) == no_time )
			std::snprintf( m_comparison, sizeof( m_comparison ), "vs %s", timer.compare_label( ) );
		else
			std::snprintf( m_comparison, sizeof( m_comparison ), "vs %s %s", timer.compare_label( ), target );

		push( "comparison" );
		m_last_pace = no_time;

		show_partner_delta( last );
	}

	// the pace: a finished attempt's time against the comparison's
	// final time, else the last split's delta against the comparison.
	void Hud::show_split_delta( const timer::live_split_t* last ) {
		const timer::Timer& timer    = *m_sources.m_timer;
		const bool          finished = timer.state( ) == timer::timer_state_t::finished;
		const split_t*      compare  = last ? timer::find_split( timer.compare_splits( ), timer.compare_split_count( ),
		                                                         last->m_split.m_name )
		                                    : nullptr;
		std::int64_t        centiseconds{ };
		m_delta_full[ 0 ] = '\0';
		m_delta_ahead = m_delta_behind = false;

		const bool known = finished ? timer::delta_centiseconds( timer.ticks( ), timer.compare_ticks( ), centiseconds,
		                                                         timer.interval_per_tick( ) )
		                            : last && compare &&
		                                  timer::delta_centiseconds( last->m_split.m_ticks, compare->m_ticks,
		                                                             centiseconds, timer.interval_per_tick( ) );
		if( known ) {
			timer::format_delta_centiseconds( centiseconds, m_delta_full, sizeof( m_delta_full ) );
			m_delta_ahead  = centiseconds < 0;
			m_delta_behind = centiseconds > 0;
		}

		trim_into( m_delta, sizeof( m_delta ), m_delta_full );
		push( "delta" );
		push( "delta_ahead" );
		push( "delta_behind" );
	}

	// the partner's pace under this player's, at the same split; pushed only while
	// shown or just hidden, so without a partner it costs nothing.
	void Hud::show_partner_delta( const timer::live_split_t* last ) {
		const timer::Timer& timer = *m_sources.m_timer;
		const bool          shown = m_partner;
		partner_values( last ? m_sources.m_link : nullptr, timer,
		                last ? checkpoint_hit( timer, last->m_split.m_name ) : 0, m_partner_delta_full,
		                sizeof( m_partner_delta_full ), m_partner, m_partner_ahead, m_partner_behind );
		trim_into( m_partner_delta, sizeof( m_partner_delta ), m_partner_delta_full );

		if( m_partner || shown ) {
			push( "partner_delta" );
			push( "partner" );
			push( "partner_orange" );
			push( "partner_ahead" );
			push( "partner_behind" );
		}
	}

	// against a board run without splits, the pace stands in for the
	// split delta while running: formatted only when it moves.
	void Hud::show_pace( ) {
		const timer::Timer& timer = *m_sources.m_timer;
		const std::int32_t  pace  = timer.state( ) == timer::timer_state_t::running ? timer.pace( ) : no_time;
		if( pace == no_time || pace == m_last_pace )
			return;

		m_last_pace = pace;
		timer::format_delta( pace, m_delta_full, sizeof( m_delta_full ), timer.interval_per_tick( ) );
		trim_into( m_delta, sizeof( m_delta ), m_delta_full );
		m_delta_ahead  = pace < 0;
		m_delta_behind = pace > 0;
		push( "delta" );
		push( "delta_ahead" );
		push( "delta_behind" );
	}

	// the time changes every tick while running; formatted only then.
	void Hud::show_time( ) {
		const timer::Timer& timer = *m_sources.m_timer;
		const std::int32_t  ticks = timer.state( ) == timer::timer_state_t::idle ? 0 : timer.ticks( );
		if( ticks != m_last_ticks ) {
			m_last_ticks = ticks;
			timer::format_time( ticks, m_time_full, sizeof( m_time_full ), timer.interval_per_tick( ) );
			trim_into( m_time, sizeof( m_time ), m_time_full );
			push( "time" );
		}
	}

	// how many of the timer's checkpoints this attempt reached: after a
	// restart, the last attempt's splits are no hits of this one.
	std::size_t Hud::reached_count( ) const noexcept {
		return m_hits_stale ? 0 : m_sources.m_timer->checkpoint_count( );
	}

	void Hud::update_splits( ) {
		const timer::Timer& timer         = *m_sources.m_timer;
		const split_t*      compare       = timer.compare_splits( );
		const std::size_t   compare_count = timer.compare_split_count( );
		const std::size_t   live_count    = reached_count( );
		m_row_count                       = 0;

		// a comparison known by its final time only (a WR) has no split times.
		const bool compare_timed = std::any_of( compare, compare + compare_count,
		                                        []( const split_t& split ) { return split.m_ticks != no_time; } );
		const auto live_index    = [ & ]( const char* name ) {
            std::size_t index = 0;
            while( index < live_count && std::strcmp( timer.checkpoints( )[ index ].m_split.m_name, name ) != 0 )
                ++index;

            return index;
		};

		// the map's split triggers from its load, hit or not; a split that
		// isn't in the set (a mod's) follows them.
		const char*       rules[ max_splits ];
		const std::size_t rule_count = m_sources.m_triggers ? m_sources.m_triggers->split_names( rules, max_splits )
		                                                    : 0;
		std::array< split_t, max_splits > names{ };
		std::array< split_t, max_splits > route{ };

		for( std::size_t index = 0; index < rule_count; ++index )
			copy_text( names[ index ].m_name, rules[ index ] );

		const std::size_t route_count = fold_checkpoints( names.data( ), rule_count, route.data( ), route.size( ) );
		for( std::size_t index = 0; index < route_count; ++index ) {
			const char* name = route[ index ].m_name;
			add_split_row( name, live_index( name ), timer::find_split( compare, compare_count, name ), compare_timed );
		}

		for( std::size_t index = 0; index < live_count; ++index ) {
			const char* name = timer.checkpoints( )[ index ].m_split.m_name;
			if( !timer::find_split( route.data( ), route_count, name ) )
				add_split_row( name, index, timer::find_split( compare, compare_count, name ), compare_timed );
		}

		// without a set: the comparison's splits past this attempt's.
		for( std::size_t index = live_count; route_count == 0 && index < compare_count; ++index )
			add_split_row( compare[ index ].m_name, live_count, &compare[ index ], compare_timed );

		show_splits( );
	}

	// one row: a split this attempt reached (live_index below reached_count( ))
	// or one ahead, against the comparison's split of the same name (reference).
	// a row the comparison never reached, for either player, shows only once
	// this attempt reaches it.
	void Hud::add_split_row( const char* name, std::size_t live_index, const split_t* reference, bool compare_timed ) {
		if( m_row_count == max_splits )
			return;

		const timer::Timer& timer    = *m_sources.m_timer;
		const float         interval = timer.interval_per_tick( );
		const auto* const   live     = live_index < reached_count( ) ? &timer.checkpoints( )[ live_index ] : nullptr;
		split_row_t&        out      = m_rows[ m_row_count ];
		out                          = { };
		name_split_row( name, out );

		// a trigger set's split the comparison lacks is in its route without a time.
		const bool timed   = reference && reference->m_ticks != no_time;
		const bool reached = live || out.m_blue.m_reached || out.m_orange.m_reached;

		const bool compared = timed || out.m_blue.m_compared || out.m_orange.m_compared;
		if( !split_row_shown( reached, compared, compare_timed ) )
			return;

		++m_row_count;

		if( !live ) {
			// the comparison's time is the target, in the time column; the
			// delta waits for the split. the first such row is the next to reach.
			out.m_current = timer.state( ) == timer::timer_state_t::running &&
			                std::none_of( m_rows.begin( ), m_rows.begin( ) + ( m_row_count - 1 ),
			                              []( const split_row_t& row ) { return row.m_current; } );
			out.m_target = timed;
			display::format_time( timed ? reference->m_ticks : no_time, out.m_time, sizeof( out.m_time ), interval );

			return;
		}

		// missing where the comparison has no time (the WR has no splits).
		timer::format_time( live->m_split.m_ticks, out.m_time, sizeof( out.m_time ), interval );
		out.m_gold  = live->m_new_gold;
		out.m_flash = m_flashing && live_index == m_flash_split;
		std::int64_t centiseconds{ };

		if( reference &&
		    timer::delta_centiseconds( live->m_split.m_ticks, reference->m_ticks, centiseconds, interval ) ) {
			timer::format_delta_centiseconds( centiseconds, out.m_delta, sizeof( out.m_delta ) );
			out.m_ahead  = centiseconds < 0;
			out.m_behind = centiseconds > 0;
		}
		else
			copy_text( out.m_delta, display::missing_text );

		partner_values( m_sources.m_link, timer, checkpoint_hit( timer, name ), out.m_partner_delta,
		                sizeof( out.m_partner_delta ), out.m_partner, out.m_partner_ahead, out.m_partner_behind );
	}

	// a coop checkpoint's players, each against the same player in the
	// comparison; a row of one player's only is named without
	// its colour, which its pill shows.
	void Hud::name_split_row( const char* name, split_row_t& out ) const {
		const timer::Timer&  timer = *m_sources.m_timer;
		timer::row_players_t row{ };
		timer.players( name, row );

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

	std::size_t Hud::decimals( ) const noexcept {
		return static_cast< std::size_t >( m_views[ timer_element ][ timer_decimals ] ) + 1;
	}

	void Hud::trim_into( char* shown, std::size_t size, const char* full ) const noexcept {
		copy_text( shown, size, full );
		trim_decimals( shown, decimals( ) );
	}

	void Hud::show_splits( ) {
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

		const std::size_t shown = std::min( m_row_count,
		                                    static_cast< std::size_t >( m_views[ timer_element ][ timer_splits ] ) );
		const std::size_t first = split_window( m_row_count, focus, shown );
		const std::size_t keep  = decimals( );

		for( std::size_t index = 0; index < shown; ++index ) {
			split_row_t& row = m_splits[ index ];
			row              = m_rows[ first + index ];
			trim_decimals( row.m_time, keep );
			trim_decimals( row.m_delta, keep );
			trim_decimals( row.m_partner_delta, keep );
			trim_decimals( row.m_blue.m_text, keep );
			trim_decimals( row.m_orange.m_text, keep );
		}

		m_split_count = shown;
		push( "splits" );

		// the partner's column shows while any split has their delta, unless
		// the players' pills show: they hold the partner's delta already, and
		// the panel keeps its solo width.
		bool partner = false;
		bool pills   = false;

		for( std::size_t index = 0; index < m_row_count; ++index ) {
			partner = partner || m_rows[ index ].m_partner;
			pills   = pills || m_rows[ index ].m_blue.m_shown || m_rows[ index ].m_orange.m_shown;
		}

		partner = partner && !pills;
		if( partner != m_partner_column ) {
			m_partner_column = partner;
			push( "partner_column" );
			push( "partner_orange" );
		}
	}

	void Hud::show_timer( ) {
		show_splits( );
		trim_into( m_time, sizeof( m_time ), m_time_full );
		trim_into( m_delta, sizeof( m_delta ), m_delta_full );
		trim_into( m_partner_delta, sizeof( m_partner_delta ), m_partner_delta_full );
		trim_into( m_sum_of_best, sizeof( m_sum_of_best ), m_sum_of_best_full );
		push( "time" );
		push( "delta" );
		push( "partner_delta" );
		push( "sum_of_best" );
	}

	void Hud::format_splits( char* line, std::size_t size ) const noexcept {
		if( !line || size == 0 )
			return;

		line[ 0 ]        = '\0';
		std::size_t used = 0;
		for( std::size_t index = 0; index < m_split_count && used < size; ++index ) {
			const split_row_t& row     = m_splits[ index ];
			const bool         reached = row.m_delta[ 0 ] != '\0';

			const int written = std::snprintf( line + used, size - used, "%s%s %s%s", index ? ", " : "", row.m_name,
			                                   reached ? "x" : "-", row.m_current ? "*" : "" );
			if( written < 0 )
				break;

			used += static_cast< std::size_t >( written );
		}
	}

	void Hud::preview_splits( ) {
		if( m_row_count == 0 ) {
			const split_row_t samples[]{
			    { "Entry", "1.96", "-0.04", false, false, true, false, true, "", false, false, false, false },
			    { "Button", "5.12", "+0.11", false, false, false, true, false, "", false, false, false, false },
			    { "Exit", "9.41", "", true, true, false, false, false, "", false, false, false, false } };

			for( const split_row_t& sample : samples )
				m_rows[ m_row_count++ ] = sample;

			show_splits( );
			copy_text( m_sum_of_best_full, "8.83" );
			trim_into( m_sum_of_best, sizeof( m_sum_of_best ), m_sum_of_best_full );
		}

		if( m_comparison[ 0 ] == '\0' )
			copy_text( m_comparison, "vs PB" );
	}

	void Hud::clear_preview_splits( ) {
		m_comparison[ 0 ] = '\0';
		copy_text( m_sum_of_best_full, display::missing_text );
		copy_text( m_sum_of_best, display::missing_text );
		m_row_count        = 0;
		m_split_count      = 0;
		m_last_split_count = static_cast< std::size_t >( -1 );
		m_last_timer_state = -1;
		m_last_partner_pb  = no_time;
	}
}
