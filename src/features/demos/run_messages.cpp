#include "run_messages.h"

#include "text.h"

#include <algorithm>

// builds a demo's messages about its fullgame run, reads them back and adds the run up.
namespace p2sr::demos::stamp {
	namespace {
		using fullgame::visit_end_t;
		using fullgame::visit_t;

		std::string id_text( const run_id_t& id ) {
			return hex_text( id.data( ), id.size( ) );
		}

		void put_ticks( MessageWriter& out, std::int32_t ticks ) noexcept {
			out.u32( static_cast< std::uint32_t >( ticks ) );
		}

		bool read_ticks( message_reader_t& reader, std::int32_t& ticks ) noexcept {
			std::uint32_t value{ };
			const bool    read = reader.u32( value );
			ticks              = static_cast< std::int32_t >( value );

			return read;
		}
	}

	// -- the rules --

	MessageWriter run_rules( const run_id_t& id, const std::string& rules ) noexcept {
		MessageWriter out = message( message_run_rules );
		out.bytes( id.data( ), id.size( ) );
		out.text( rules.c_str( ) );

		return out;
	}

	// -- the visits --

	namespace {
		// the most visits a message's count byte says.
		constexpr std::size_t max_visits{ 255 };

		void put_visit( MessageWriter& out, const visit_t& visit ) noexcept {
			out.text( visit.m_map );
			out.byte( static_cast< std::uint8_t >( visit.m_end ) );
			out.u32( visit.m_time_here );
			out.u32( visit.m_split );

			put_ticks( out, visit.m_ticks );
			put_ticks( out, visit.m_paused );
			put_ticks( out, visit.m_adjusted );
			put_ticks( out, visit.m_total );
		}

		bool read_visit( message_reader_t& reader, visit_t& visit ) {
			std::string  map;
			std::uint8_t end{ };

			if( !reader.text( map ) || !reader.byte( end ) || end > static_cast< std::uint8_t >( visit_end_t::run_over ) )
				return false;

			copy_text( visit.m_map, map.c_str( ) );
			visit.m_end = static_cast< visit_end_t >( end );

			if( !reader.u32( visit.m_time_here ) || !reader.u32( visit.m_split ) )
				return false;

			return read_ticks( reader, visit.m_ticks ) && read_ticks( reader, visit.m_paused ) &&
			       read_ticks( reader, visit.m_adjusted ) && read_ticks( reader, visit.m_total );
		}

		// the visits from first on, as many as said.
		MessageWriter visits_message( const run_id_t& id, const fullgame::run_history_t& history, std::size_t first,
		                              std::size_t count ) noexcept {
			MessageWriter out = message( message_run_visits );
			out.bytes( id.data( ), id.size( ) );
			put_ticks( out, history.m_offset );

			// their numbers count from 1.
			out.u32( static_cast< std::uint32_t >( history.m_visits.size( ) ) );
			out.u32( static_cast< std::uint32_t >( first + 1 ) );
			out.byte( static_cast< std::uint8_t >( count ) );

			for( std::size_t index = first; index < first + count; ++index )
				put_visit( out, history.m_visits[ index ] );

			return out;
		}

		struct visits_t {
			run_id_t               m_id{ };
			std::int32_t           m_offset{ };
			std::uint32_t          m_count{ };
			std::uint32_t          m_first{ };
			std::vector< visit_t > m_visits;
		};

		bool read_visits( message_reader_t& reader, visits_t& visits ) {
			std::uint8_t count{ };

			if( !reader.bytes( visits.m_id.data( ), visits.m_id.size( ) ) || !read_ticks( reader, visits.m_offset ) )
				return false;

			if( !reader.u32( visits.m_count ) || !reader.u32( visits.m_first ) || !reader.byte( count ) )
				return false;

			visits.m_visits.resize( count );

			return std::all_of( visits.m_visits.begin( ), visits.m_visits.end( ),
			                    [ & ]( visit_t& visit ) { return read_visit( reader, visit ); } );
		}

		const char* end_text( visit_end_t end ) noexcept {
			switch( end ) {
			case visit_end_t::level_over:
				break;

			case visit_end_t::transition:
				return "to its transition";

			case visit_end_t::chamber:
				return "until challenge mode came on";

			case visit_end_t::run_over:
				return "until the run ended";
			}

			return "to its end";
		}

		// "<number> of <count>, <map> (visit <n>), split <n>: <ticks> ticks to its end, ..., total <ticks>".
		std::string visit_text( const visits_t& visits, std::size_t index ) {
			const visit_t&    visit  = visits.m_visits[ index ];
			const std::string number = std::to_string( visits.m_first + index ) + " of " + std::to_string( visits.m_count );
			const std::string where  = std::string{ visit.m_map } + " (visit " + std::to_string( visit.m_time_here ) + ")";
			const std::string own    = std::to_string( visit.m_ticks ) + " ticks " + end_text( visit.m_end );
			const std::string paused = std::to_string( visit.m_paused ) + " paused, ";
			const std::string added  = paused + std::to_string( visit.m_adjusted ) + " adjusted";

			return number + ", " + where + ", split " + std::to_string( visit.m_split ) + ": " + own + ", " + added +
			       ", total " + std::to_string( visit.m_total );
		}

		bool visits_entry( message_reader_t& reader, entry_t& entry ) {
			visits_t visits;

			if( !read_visits( reader, visits ) )
				return false;

			entry.m_name = "run visits";

			for( std::size_t index = 0; index < visits.m_visits.size( ); ++index )
				entry.m_value += ( index ? "; " : "" ) + visit_text( visits, index );

			return true;
		}
	}

	std::vector< MessageWriter > run_visits( const run_id_t& id, const fullgame::run_history_t& history,
	                                         std::size_t first ) {
		std::vector< MessageWriter > messages;

		while( first < history.m_visits.size( ) ) {
			// as many as fit, and at least one.
			std::size_t   fit = std::min( history.m_visits.size( ) - first, max_visits );
			MessageWriter out = visits_message( id, history, first, fit );

			while( !out.ok( ) && fit > 1 )
				out = visits_message( id, history, first, --fit );

			messages.push_back( out );
			first += fit;
		}

		return messages;
	}

	// -- where the run is --

	MessageWriter run_state( const run_id_t& id, const run_place_t& place ) noexcept {
		MessageWriter out = message( message_run_state );
		out.bytes( id.data( ), id.size( ) );
		out.byte( static_cast< std::uint8_t >( place.m_state ) );
		out.u32( place.m_visits );
		put_ticks( out, place.m_ticks );
		out.text( place.m_map );
		out.text( place.m_why );

		return out;
	}

	namespace {
		struct told_place_t {
			run_id_t      m_id{ };
			run_state_t   m_state{ };
			std::uint32_t m_visits{ };
			std::int32_t  m_ticks{ };
			std::string   m_map;
			std::string   m_why;
		};

		bool read_place( message_reader_t& reader, told_place_t& place ) {
			std::uint8_t state{ };

			if( !reader.bytes( place.m_id.data( ), place.m_id.size( ) ) || !reader.byte( state ) )
				return false;

			if( state > static_cast< std::uint8_t >( run_state_t::reset ) )
				return false;

			place.m_state = static_cast< run_state_t >( state );

			return reader.u32( place.m_visits ) && read_ticks( reader, place.m_ticks ) && reader.text( place.m_map ) &&
			       reader.text( place.m_why );
		}

		std::string state_text( const told_place_t& place ) {
			switch( place.m_state ) {
			case run_state_t::goes_on:
				break;

			case run_state_t::waits:
				return "waits, " + place.m_map + " isn't its level";

			case run_state_t::finished:
				return "finished on " + place.m_map + " by " + place.m_why;

			case run_state_t::reset:
				return "reset on " + place.m_map + " by " + place.m_why;
			}

			return "goes on in " + place.m_map;
		}

		bool state_entry( message_reader_t& reader, entry_t& entry ) {
			told_place_t place;

			if( !read_place( reader, place ) )
				return false;

			entry.m_name  = "run state";
			entry.m_value = state_text( place ) + ", at " + std::to_string( place.m_ticks ) + " ticks after " +
			                std::to_string( place.m_visits ) + " visits, run " + id_text( place.m_id );

			return true;
		}
	}

	// -- whose recording it is --

	bool run_side_t::operator==( const run_side_t& other ) const noexcept {
		return m_role == other.m_role && m_pairing == other.m_pairing && m_earlier_id == other.m_earlier_id;
	}

	MessageWriter run_side( const run_id_t& id, const run_side_t& side ) noexcept {
		MessageWriter out = message( message_run_side );
		out.bytes( id.data( ), id.size( ) );
		out.byte( static_cast< std::uint8_t >( side.m_role ) );
		out.byte( static_cast< std::uint8_t >( side.m_pairing ) );
		out.bytes( side.m_earlier_id.data( ), side.m_earlier_id.size( ) );

		return out;
	}

	namespace {
		const char* pairing_text( pairing_t pairing ) noexcept {
			switch( pairing ) {
			case pairing_t::alone:
				break;

			case pairing_t::sent:
				return "sent this run id to the partner's client";

			case pairing_t::not_sent:
				return "UNRESOLVED, no partner's client was sent the run";

			case pairing_t::received:
				return "got this run id from the host";

			case pairing_t::own_id:
				return "UNRESOLVED, no run id came from the host, this one is the guest's own";

			case pairing_t::no_run:
				return "UNRESOLVED, no run came from the host";
			}

			return "no partner";
		}

		const char* role_text( coop_role_t role ) noexcept {
			switch( role ) {
			case coop_role_t::host:
				return "host: ";

			case coop_role_t::guest:
				return "guest: ";

			case coop_role_t::none:
				break;
			}

			return "";
		}

		bool side_entry( message_reader_t& reader, entry_t& entry ) {
			run_id_t     id{ }, earlier{ };
			std::uint8_t role{ }, pairing{ };

			if( !reader.bytes( id.data( ), id.size( ) ) || !reader.byte( role ) || !reader.byte( pairing ) )
				return false;

			if( !reader.bytes( earlier.data( ), earlier.size( ) ) || pairing > static_cast< std::uint8_t >( pairing_t::no_run ) )
				return false;

			entry.m_name  = "run pairing";
			entry.m_value = std::string{ role_text( static_cast< coop_role_t >( role ) ) } +
			                pairing_text( static_cast< pairing_t >( pairing ) );

			if( id != run_id_t{ } )
				entry.m_value += ", run " + id_text( id );

			if( earlier != run_id_t{ } )
				entry.m_value += ", until the host's id came " + id_text( earlier );

			return true;
		}

		bool rules_entry( message_reader_t& reader, entry_t& entry ) {
			run_id_t id{ };
			entry.m_name = "run rules";

			return reader.bytes( id.data( ), id.size( ) ) && reader.text( entry.m_value );
		}
	}

	// -- reading --

	bool run_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry ) {
		switch( type ) {
		case message_run_rules:
			return rules_entry( reader, entry );

		case message_run_visits:
			return visits_entry( reader, entry );

		case message_run_state:
			return state_entry( reader, entry );

		case message_run_side:
			return side_entry( reader, entry );

		default:
			return false;
		}
	}

	namespace {
		told_run_t& run_of( const run_id_t& id, std::vector< told_run_t >& runs ) {
			for( told_run_t& run : runs ) {
				if( run.m_id == id )
					return run;
			}

			told_run_t& run = runs.emplace_back( );
			run.m_id        = id;

			return run;
		}
	}

	void tell_run( std::uint8_t type, message_reader_t reader, std::vector< told_run_t >& runs ) {
		if( type == message_run_visits ) {
			visits_t visits;

			if( !read_visits( reader, visits ) )
				return;

			told_run_t& run = run_of( visits.m_id, runs );
			run.m_offset    = visits.m_offset;
			run.m_count     = std::max( run.m_count, visits.m_count );

			for( std::size_t index = 0; index < visits.m_visits.size( ); ++index )
				run.m_visits[ visits.m_first + static_cast< std::uint32_t >( index ) ] = visits.m_visits[ index ];
		}

		if( type == message_run_state ) {
			told_place_t place;

			if( !read_place( reader, place ) )
				return;

			told_run_t& run = run_of( place.m_id, runs );
			run.m_count     = std::max( run.m_count, place.m_visits );
			run.m_state     = place.m_state;
			run.m_ticks     = place.m_ticks;
		}
	}

	// -- adding a run up --

	namespace {
		// the numbers from first up to before one the demo has: none when it is the next one.
		void add_gap( std::string& text, std::uint32_t first, std::uint32_t before ) {
			if( before > first )
				text += ( text.empty( ) ? "visits " : ", " ) + std::to_string( first ) + " to " + std::to_string( before - 1 );
		}

		// "visits 41 to 50, 61 to 62"; empty when the demo has them all.
		std::string missing_visits( const told_run_t& run ) {
			std::string   text;
			std::uint32_t next = 1;

			for( const auto& [ number, visit ] : run.m_visits ) {
				add_gap( text, next, number );
				next = number + 1;
			}

			add_gap( text, next, run.m_count + 1 );

			return text;
		}

		// the first visit whose total isn't the one before it and its own ticks; 0 when all of them add up.
		std::uint32_t wrong_visit( const told_run_t& run ) noexcept {
			std::int64_t total = run.m_offset;

			for( const auto& [ number, visit ] : run.m_visits ) {
				total += std::int64_t{ visit.m_ticks } + visit.m_paused + visit.m_adjusted;

				if( total != visit.m_total )
					return number;
			}

			return 0;
		}

		std::string run_line( const told_run_t& run ) {
			const std::string head  = "run " + id_text( run.m_id ) + ": ";
			const std::string count = std::to_string( run.m_count );

			if( const std::string missing = missing_visits( run ); !missing.empty( ) )
				return head + "INCOMPLETE, " + missing + " of " + count + " are missing";

			if( const std::uint32_t wrong = wrong_visit( run ) )
				return head + "DOESN'T ADD UP at visit " + std::to_string( wrong );

			// the start's time, the visits and what a reset or a load after them counted.
			const std::int32_t last = run.m_visits.empty( ) ? run.m_offset : run.m_visits.rbegin( )->second.m_total;

			return head + std::to_string( run.m_offset ) + " ticks at the start, all " + count + " visits " +
			       std::to_string( last - run.m_offset ) + ", after them " + std::to_string( run.m_ticks - last ) + ": " +
			       std::to_string( run.m_ticks ) + " ticks";
		}
	}

	std::vector< std::string > run_lines( const report_t& report ) {
		std::vector< std::string > lines;

		for( const told_run_t& run : report.m_runs )
			lines.push_back( run_line( run ) );

		// an older client's demo names its run and says nothing of its visits.
		if( lines.empty( ) && find( report, message_run_id ) )
			lines.emplace_back( "the run's visits: not recorded" );

		return lines;
	}
}
