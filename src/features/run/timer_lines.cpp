#include "run/timer.h"

#include "checkpoints.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

// what p2sr_compare and p2sr_status print about the timer and the run history.
namespace p2sr::timer {
	bool compare_command( Timer& timer, const char* id, char* line, std::size_t size ) {
		comparison_t comparison{ };
		if( comparison_named( id, comparison ) ) {
			timer.set_comparison( comparison );
			return true;
		}

		std::snprintf( line, size, "[p2sr] compare: unknown comparison '%s'; use pb, best, wr or run", id ? id : "" );
		return false;
	}

	std::size_t format_attempt_splits( const Timer& timer, char* line, std::size_t size ) {
		if( !line || size == 0 )
			return 0;

		line[ 0 ]        = '\0';
		std::size_t used = 0;

		for( std::size_t index = 0; index < timer.checkpoint_count( ); ++index ) {
			const split_t& split   = timer.checkpoints( )[ index ].m_split;
			const split_t* compare = find_split( timer.compare_splits( ), timer.compare_split_count( ), split.m_name );

			// its time, and how far from the comparison's.
			char         time[ 16 ];
			char         delta[ 16 ];
			std::int64_t centiseconds{ };
			format_time( split.m_ticks, time, sizeof( time ), timer.interval_per_tick( ) );

			if( compare &&
			    delta_centiseconds( split.m_ticks, compare->m_ticks, centiseconds, timer.interval_per_tick( ) ) )
				format_delta_centiseconds( centiseconds, delta, sizeof( delta ) );
			else
				copy_text( delta, "-" );

			// add it; a full line ends there.
			const int written = std::snprintf( line + used, size - used, "%s%s %s (%s)",
			                                   index == 0 ? "[p2sr] compare: " : ", ", split.m_name, time, delta );
			if( written < 0 || static_cast< std::size_t >( written ) >= size - used )
				break;

			used += static_cast< std::size_t >( written );
		}

		return used;
	}

	namespace {
		// a caller's line written piece by piece; what doesn't fit is cut.
		struct line_writer_t {
			char*       m_line;
			std::size_t m_size;
			std::size_t m_used{ };

			void add( const char* text ) noexcept {
				const int written = std::snprintf( m_line + m_used, m_size - m_used, "%s", text );
				if( written > 0 )
					m_used = std::min( m_used + static_cast< std::size_t >( written ), m_size - 1 );
			}
		};

		// whether a split before this one belongs to the same checkpoint.
		bool row_listed( const Timer& timer, std::size_t index, const char* checkpoint ) noexcept {
			for( std::size_t earlier = 0; earlier < index; ++earlier ) {
				player_split_t other{ };

				if( player_split( timer.splits( )[ earlier ].m_split.m_name, other ) &&
				    std::strcmp( other.m_checkpoint, checkpoint ) == 0 )
					return true;
			}

			return false;
		}

		// " Blue 2.35 (+0.03)", with "-" for what isn't known.
		void add_player( line_writer_t& writer, const char* name, const player_pill_t& pill, float interval ) noexcept {
			char time[ 16 ];
			char delta[ 16 ];
			copy_text( time, "-" );
			copy_text( delta, "-" );

			if( pill.m_ticks != no_time )
				format_time( pill.m_ticks, time, sizeof( time ), interval );

			std::int64_t centiseconds{ };
			if( delta_centiseconds( pill.m_ticks, pill.m_compare, centiseconds, interval ) )
				format_delta_centiseconds( centiseconds, delta, sizeof( delta ) );

			char text[ 48 ];
			std::snprintf( text, sizeof( text ), " %s %s (%s)", name, time, delta );
			writer.add( text );
		}
	}

	std::size_t format_player_rows( const Timer& timer, char* line, std::size_t size ) {
		if( !line || size == 0 )
			return 0;

		line[ 0 ] = '\0';
		line_writer_t writer{ line, size };

		for( std::size_t index = 0; index < timer.split_count( ); ++index ) {
			player_split_t player{ };
			if( !player_split( timer.splits( )[ index ].m_split.m_name, player ) )
				continue;

			// each row once: at its first player's split.
			if( row_listed( timer, index, player.m_checkpoint ) )
				continue;

			// a solo chamber's "Orange Portal Trigger" has no players.
			row_players_t players{ };
			timer.players( player.m_checkpoint, players );

			const player_pill_t& blue   = players.m_players[ 0 ];
			const player_pill_t& orange = players.m_players[ 1 ];

			if( !blue.m_split[ 0 ] && !orange.m_split[ 0 ] )
				continue;

			// the row's name, then who reached it.
			writer.add( writer.m_used == 0 ? "[p2sr] compare: players " : "; " );
			writer.add( players.m_name );
			writer.add( ":" );

			if( blue.m_split[ 0 ] )
				add_player( writer, "Blue", blue, timer.interval_per_tick( ) );

			if( orange.m_split[ 0 ] )
				add_player( writer, "Orange", orange, timer.interval_per_tick( ) );
		}

		return writer.m_used;
	}

	std::size_t format_history( const Store& store, const char* map, char* line, std::size_t size,
	                            float interval_per_tick ) {
		if( !line || size == 0 )
			return 0;

		// without a store nothing is kept.
		if( !store.opened( ) ) {
			const int written = std::snprintf( line, size,
			                                   "[p2sr]   run history: unavailable, so no attempt is saved" );

			return written < 0 ? 0 : std::min( static_cast< std::size_t >( written ), size - 1 );
		}

		// this session, over all chambers.
		session_stats_t session{ };
		store.session( session );

		const char* attempts = session.m_attempts == 1 ? "attempt" : "attempts";
		const char* pbs      = session.m_pbs == 1 ? "PB" : "PBs";

		int written = std::snprintf( line, size, "[p2sr]   run history: this session %u %s, %u %s",
		                             static_cast< unsigned >( session.m_attempts ), attempts,
		                             static_cast< unsigned >( session.m_pbs ), pbs );
		if( written < 0 )
			return 0;

		// is there a chamber, and room for it?
		const std::size_t used = static_cast< std::size_t >( written );
		if( used >= size )
			return size - 1;

		if( !map || !map[ 0 ] )
			return used;

		// the chamber's attempts, its PB and the PB's splits.
		chamber_stats_t stats{ };
		if( !store.chamber( map, cm_category, stats ) )
			stats = { no_time, 0, 0, 0, 0, no_time, no_time, no_time };

		std::array< split_t, max_store_splits > splits{ };

		const std::size_t split_count = store.pb_splits( map, cm_category, splits.data( ), splits.size( ) );
		char              pb[ 16 ];
		format_time( stats.m_local_pb_ticks, pb, sizeof( pb ), interval_per_tick );

		// newest first: the first demo that was a PB when it was recorded is the PB's.
		std::vector< demo_t > demos( max_store_history );
		const std::size_t     demo_count = store.demos( map, demos.data( ), demos.size( ) );

		const char* pb_demo = nullptr;
		for( std::size_t index = 0; index < demo_count && !pb_demo; ++index ) {
			if( demos[ index ].m_pb )
				pb_demo = demos[ index ].m_file;
		}

		// a line too long for size is cut there.
		const char* chamber_attempts = stats.m_attempts == 1 ? "attempt" : "attempts";
		const char* splits_label     = split_count == 1 ? "split" : "splits";

		written = std::snprintf( line + used, size - used, "; %s: %u %s, %u finished, PB %s with %u %s, PB demo %s",
		                         map, static_cast< unsigned >( stats.m_attempts ), chamber_attempts,
		                         static_cast< unsigned >( stats.m_finished ), pb,
		                         static_cast< unsigned >( split_count ), splits_label, pb_demo ? pb_demo : "none" );

		return written < 0 ? used : std::min( used + static_cast< std::size_t >( written ), size - 1 );
	}

	std::size_t format_comparison( const Timer& timer, char* line, std::size_t size ) {
		if( !line || size == 0 )
			return 0;

		// the times as text.
		char final_time[ 16 ];
		format_time( timer.compare_ticks( ), final_time, sizeof( final_time ), timer.interval_per_tick( ) );

		char pace[ 16 ];
		format_delta( timer.pace( ), pace, sizeof( pace ), timer.interval_per_tick( ) );

		char pb[ 16 ];
		format_time( timer.pb_ticks( ), pb, sizeof( pb ), timer.interval_per_tick( ) );

		char local[ 16 ];
		format_time( timer.local_pb_ticks( ), local, sizeof( local ), timer.interval_per_tick( ) );

		// all of it, or nothing when it doesn't fit.
		const int written = std::snprintf(
		    line, size,
		    "[p2sr] compare: %s (%s) on %s, %u splits, final %s, path %u points, pace %s; this attempt %u splits; your "
		    "PB %s from %s with %u splits, the client's %s",
		    comparison_id( timer.comparison( ) ), timer.compare_label( ), timer.map( )[ 0 ] ? timer.map( ) : "no map",
		    static_cast< unsigned >( timer.compare_split_count( ) ), final_time,
		    static_cast< unsigned >( timer.compare_path_count( ) ), pace,
		    static_cast< unsigned >( timer.split_count( ) ), pb,
		    timer.pb_from_board( ) ? "your board run" : "the client",
		    static_cast< unsigned >( timer.pb_split_count( ) ), local );
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			line[ 0 ] = '\0';
			return 0;
		}

		return static_cast< std::size_t >( written );
	}
}
