#include "livesplit_file.h"

#include "clock.h"
#include "files.h"
#include "store.h"
#include "store_schema.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace p2sr::livesplit_import {
	namespace {
		// the part of XML a splits file uses: elements, attributes, text,
		// the five named entities and character references, comments,
		// CDATA and the declaration. no namespaces, no DTD.
		struct node_t {
			std::string                                          m_name;
			std::vector< std::pair< std::string, std::string > > m_attributes;
			std::string                                          m_text;
			std::vector< node_t >                                m_children;

			const node_t* child( const char* name ) const noexcept {
				for( const node_t& node : m_children ) {
					if( node.m_name == name )
						return &node;
				}

				return nullptr;
			}

			const std::string* attribute( const char* name ) const noexcept {
				for( const auto& [ key, value ] : m_attributes ) {
					if( key == name )
						return &value;
				}

				return nullptr;
			}
		};

		// deeper than any splits file goes.
		constexpr int max_depth{ 32 };

		// LiveSplit's times are in 100 ns.
		constexpr std::int64_t units_per_second{ 10000000 };

		// the text between these two is read as it is.
		constexpr std::string_view section_start{ "<![CDATA[" };
		constexpr std::string_view section_end{ "]]>" };

		class Reader {
		public:
			explicit Reader( std::string_view text ) noexcept : m_start{ text.data( ) }, m_size{ text.size( ) } {
			}

			// the document's root element.
			bool root( node_t& out ) {
				// a UTF-8 byte order mark.
				if( text( ).substr( 0, 3 ) == "\xEF\xBB\xBF" )
					m_at = 3;

				if( !skip_misc( ) || !element( out, 0 ) )
					return false;

				return skip_misc( ) && m_at == text( ).size( );
			}

		private:
			std::string_view text( ) const noexcept {
				return { m_start, m_size };
			}

			bool starts( std::string_view prefix ) const noexcept {
				return text( ).substr( m_at, prefix.size( ) ) == prefix;
			}

			void skip_space( ) noexcept {
				m_at = std::min( text( ).find_first_not_of( " \t\r\n", m_at ), text( ).size( ) );
			}

			// past the next end, false when there is none.
			bool skip_past( std::string_view end ) noexcept {
				const std::size_t found = text( ).find( end, m_at );
				if( found == std::string_view::npos )
					return false;

				m_at = found + end.size( );
				return true;
			}

			// space, comments, the declaration and a doctype around the root.
			bool skip_misc( ) noexcept {
				for( ;; ) {
					skip_space( );

					if( starts( "<?" ) ) {
						if( !skip_past( "?>" ) )
							return false;
					}
					else if( starts( "<!--" ) ) {
						if( !skip_past( "-->" ) )
							return false;
					}
					else if( starts( "<!DOCTYPE" ) ) {
						if( !skip_past( ">" ) )
							return false;
					}
					else
						return true;
				}
			}

			static bool name_character( char character ) noexcept {
				return letter_or_digit( character ) ||
				       std::string_view{ "_-.:" }.find( character ) != std::string_view::npos;
			}

			bool name( std::string& out ) {
				// a name is the longest run of name characters here, and can't be empty.
				const std::size_t from = m_at;
				while( m_at < text( ).size( ) && name_character( text( )[ m_at ] ) )
					++m_at;

				out.assign( text( ).substr( from, m_at - from ) );
				return !out.empty( );
			}

			// the character a reference names by its number: "#65", or "#x41" in hex.
			static bool character_number( std::string_view entity, std::uint32_t& code ) noexcept {
				const bool hex = entity[ 1 ] == 'x' || entity[ 1 ] == 'X';
				code           = 0;

				for( const char digit : entity.substr( hex ? 2 : 1 ) ) {
					const int value = hex || decimal_digit( digit ) ? hex_value( digit ) : -1;
					if( value < 0 || code > 0x10FFFF )
						return false;

					code = code * ( hex ? 16 : 10 ) + static_cast< std::uint32_t >( value );
				}

				return true;
			}

			// adds what a reference stands for: one of the five named ones, or a character by its number.
			static bool append_entity( std::string_view entity, std::string& out ) {
				std::uint32_t code{ };

				if( entity == "lt" )
					code = '<';
				else if( entity == "gt" )
					code = '>';
				else if( entity == "amp" )
					code = '&';
				else if( entity == "quot" )
					code = '"';
				else if( entity == "apos" )
					code = '\'';
				else if( entity.size( ) < 2 || entity[ 0 ] != '#' || !character_number( entity, code ) )
					return false;

				append_utf8( out, code );
				return true;
			}

			// text up to stop, with its references decoded.
			bool decoded( char stop, std::string& out ) {
				while( m_at < text( ).size( ) && text( )[ m_at ] != stop ) {
					const char character = text( )[ m_at ];

					// a CDATA section ends the plain text; the caller reads it as it is.
					if( stop == '<' && starts( section_start ) )
						break;

					// most characters stand for themselves.
					if( character != '&' ) {
						out += character;
						++m_at;
						continue;
					}

					// a reference is short and ends with a semicolon.
					const std::size_t end = text( ).find( ';', m_at );
					if( end == std::string_view::npos || end - m_at > 12 )
						return false;

					const std::string_view entity = text( ).substr( m_at + 1, end - m_at - 1 );
					m_at                          = end + 1;

					if( !append_entity( entity, out ) )
						return false;
				}

				return m_at < text( ).size( );
			}

			// name="value", in either kind of quotes.
			bool attribute( std::pair< std::string, std::string >& out ) {
				if( !name( out.first ) )
					return false;

				skip_space( );

				if( !starts( "=" ) )
					return false;

				++m_at;
				skip_space( );

				if( !starts( "\"" ) && !starts( "'" ) )
					return false;

				const char quote = text( )[ m_at++ ];
				if( !decoded( quote, out.second ) )
					return false;

				++m_at;
				return true;
			}

			// a tag's attributes and its end; closed when the tag closes itself, so nothing is in it.
			bool attributes( node_t& out, bool& closed ) {
				for( ;; ) {
					skip_space( );

					closed = starts( "/>" );
					if( closed || starts( ">" ) ) {
						m_at += closed ? 2 : 1;
						return true;
					}

					if( !attribute( out.m_attributes.emplace_back( ) ) )
						return false;
				}
			}

			// a CDATA section's text as it is.
			bool plain_section( std::string& out ) {
				m_at += section_start.size( );
				const std::size_t from = m_at;
				if( !skip_past( section_end ) )
					return false;

				out.append( text( ).substr( from, m_at - section_end.size( ) - from ) );
				return true;
			}

			// an end tag, which has to be the open element's.
			bool end_tag( const std::string& open ) {
				m_at += 2;

				std::string closing;
				if( !name( closing ) || closing != open )
					return false;

				skip_space( );

				if( !starts( ">" ) )
					return false;

				++m_at;
				return true;
			}

			// text, CDATA, comments and child elements, to the end tag.
			bool content( node_t& out, int depth ) {
				for( ;; ) {
					if( !decoded( '<', out.m_text ) )
						return false;

					if( starts( "</" ) )
						return end_tag( out.m_name );

					bool read{ };
					if( starts( section_start ) )
						read = plain_section( out.m_text );
					else if( starts( "<!--" ) )
						read = skip_past( "-->" );
					else if( starts( "<?" ) )
						read = skip_past( "?>" );
					else
						read = element( out.m_children.emplace_back( ), depth + 1 );

					if( !read )
						return false;
				}
			}

			bool element( node_t& out, int depth ) {
				// the opening tag, not too deep in the tree.
				if( depth > max_depth || !starts( "<" ) )
					return false;

				++m_at;

				bool closed{ };
				if( !name( out.m_name ) || !attributes( out, closed ) )
					return false;

				return closed || content( out, depth );
			}

			// the document, which outlives its reader.
			const char* m_start{ };
			std::size_t m_size{ };
			std::size_t m_at{ };
		};

		// a node's child's text, trimmed; empty without one.
		std::string_view child_text( const node_t* node, const char* name ) noexcept {
			const node_t* child = node ? node->child( name ) : nullptr;
			return child ? trimmed( child->m_text ) : std::string_view{ };
		}

		// a time element's Game Time or Real Time (RealTime and GameTime
		// children); no_time when it has none.
		std::int32_t time_of( const node_t* node, bool game_time ) noexcept {
			// negative and unreadable times count as none.
			std::int32_t ticks = no_time;
			if( !parse_time( child_text( node, game_time ? "GameTime" : "RealTime" ), ticks ) || ticks < 0 )
				return no_time;

			return ticks;
		}

		bool gives_game_time( const node_t* node ) noexcept {
			return !child_text( node, "GameTime" ).empty( );
		}

		const node_t* personal_best( const node_t& segment ) noexcept {
			const node_t* times = segment.child( "SplitTimes" );
			for( std::size_t index = 0; times && index < times->m_children.size( ); ++index ) {
				const node_t&      time = times->m_children[ index ];
				const std::string* name = time.attribute( "name" );
				if( time.m_name == "SplitTime" && name && *name == "Personal Best" )
					return &time;
			}

			return nullptr;
		}

		bool whole( std::string_view text, std::int64_t& value ) noexcept {
			// 15 digits at most, so nothing made of the value overflows.
			constexpr std::uint64_t largest{ 999999999999999 };

			std::uint64_t number{ };
			if( !parse_digits( text, largest, number ) )
				return false;

			value = static_cast< std::int64_t >( number );
			return true;
		}

		// a whole number that may be negative: LiveSplit gives the PB's
		// times it carried over from before its history attempt ids of 0 and below.
		bool signed_whole( std::string_view text, std::int64_t& value ) noexcept {
			const bool negative = !text.empty( ) && text.front( ) == '-';
			if( negative )
				text.remove_prefix( 1 );

			if( !whole( text, value ) )
				return false;

			value = negative ? -value : value;
			return true;
		}

		// takes the fraction off a time's end, in 100 ns units (LiveSplit writes 7 digits): what follows a dot after the
		// last colon. 0 without one.
		bool take_fraction( std::string_view& text, std::int64_t& fraction ) noexcept {
			const std::size_t colon = text.rfind( ':' );
			const std::size_t dot   = text.rfind( '.' );
			fraction                = 0;

			if( dot == std::string_view::npos || ( colon != std::string_view::npos && dot < colon ) )
				return true;

			const std::string_view digits = text.substr( dot + 1 );
			if( !all_digits( digits ) )
				return false;

			std::int64_t scale = units_per_second / 10;

			for( const char digit : digits ) {
				fraction += ( digit - '0' ) * scale;
				scale /= 10;
			}

			text = text.substr( 0, dot );
			return true;
		}

		// the seconds of [d.]h:m:s, m:s or s; a day comes before a dot in front of the hours.
		bool clock_seconds( std::string_view text, std::int64_t& seconds ) noexcept {
			std::int64_t      days    = 0;
			const std::size_t day_dot = text.find( '.' );

			if( day_dot != std::string_view::npos ) {
				if( !whole( text.substr( 0, day_dot ), days ) )
					return false;

				text = text.substr( day_dot + 1 );
			}

			// split at the colons, three parts at the most.
			std::int64_t parts[ 3 ]{ };
			std::size_t  count = 0;

			for( ;; ) {
				const std::size_t end = text.find( ':' );
				if( count == 3 || !whole( text.substr( 0, end ), parts[ count ] ) )
					return false;

				++count;

				if( end == std::string_view::npos )
					break;

				text = text.substr( end + 1 );
			}

			// add the parts up.
			seconds = 0;

			for( std::size_t index = 0; index < count; ++index )
				seconds = seconds * 60 + parts[ index ];

			seconds += days * seconds_per_day;
			return true;
		}
	}

	bool parse_time( std::string_view text, std::int32_t& ticks ) noexcept {
		text                = trimmed( text );
		const bool negative = !text.empty( ) && text.front( ) == '-';
		if( negative )
			text.remove_prefix( 1 );

		std::int64_t fraction{ };
		std::int64_t seconds{ };
		if( !take_fraction( text, fraction ) || !clock_seconds( text, seconds ) )
			return false;

		// anything past 24 days is no run.
		if( seconds > 24 * seconds_per_day )
			return false;

		// in 100 ns units, then to the nearest tick.
		const std::int64_t units   = seconds * units_per_second + fraction;
		const std::int64_t rounded = ( units * store_ticks_per_second + units_per_second / 2 ) / units_per_second;
		ticks                      = static_cast< std::int32_t >( negative ? -rounded : rounded );

		return true;
	}

	bool parse_date( std::string_view text, std::int64_t& seconds ) noexcept {
		// "MM/dd/yyyy HH:mm:ss" as "yyyy-MM-dd HH:mm:ss", which parse_utc reads.
		text = trimmed( text );

		// is it the one shape LiveSplit writes?
		if( text.size( ) != 19 )
			return false;

		const bool slashes = text[ 2 ] == '/' && text[ 5 ] == '/';

		if( !slashes || text[ 10 ] != ' ' )
			return false;

		char iso[ 20 ]{ };
		std::snprintf( iso, sizeof( iso ), "%.4s-%.2s-%.2s %.8s", text.data( ) + 6, text.data( ), text.data( ) + 3,
		               text.data( ) + 11 );
		seconds = parse_utc( iso );

		return seconds > 0;
	}

	namespace {
		void read_segment( const node_t& segment, lss_run_t& run ) {
			// the segment's name, PB split and best segment.
			lss_segment_t& out = run.m_segments.emplace_back( );
			out.m_name         = std::string{ child_text( &segment, "Name" ) };
			out.m_pb_ticks     = time_of( personal_best( segment ), run.m_game_time );
			out.m_gold_ticks   = time_of( segment.child( "BestSegmentTime" ), run.m_game_time );

			// its time in each attempt; an id that isn't a number is no attempt.
			const node_t* times = segment.child( "SegmentHistory" );
			if( times )
				out.m_history.reserve( times->m_children.size( ) );

			for( std::size_t index = 0; times && index < times->m_children.size( ); ++index ) {
				const node_t&      time    = times->m_children[ index ];
				const std::string* text_id = time.attribute( "id" );

				std::int64_t id{ };
				if( time.m_name == "Time" && text_id && signed_whole( *text_id, id ) )
					out.m_history.push_back( { static_cast< std::int32_t >( id ), time_of( &time, run.m_game_time ) } );
			}

			// the comparisons, named once, in the first segment's order.
			const node_t* split_times = segment.child( "SplitTimes" );
			for( std::size_t index = 0; split_times && index < split_times->m_children.size( ); ++index ) {
				const std::string* name = split_times->m_children[ index ].attribute( "name" );
				if( name && *name != "Personal Best" &&
				    std::find( run.m_comparisons.begin( ), run.m_comparisons.end( ), *name ) ==
				        run.m_comparisons.end( ) )
					run.m_comparisons.push_back( *name );
			}
		}

		void read_metadata( const node_t& metadata, lss_run_t& run ) {
			run.m_platform = std::string{ child_text( &metadata, "Platform" ) };
			run.m_region   = std::string{ child_text( &metadata, "Region" ) };

			const node_t* variables = metadata.child( "Variables" );
			for( std::size_t index = 0; variables && index < variables->m_children.size( ); ++index ) {
				const node_t&      variable = variables->m_children[ index ];
				const std::string* name     = variable.attribute( "name" );
				if( variable.m_name == "Variable" && name )
					run.m_variables.push_back( { *name, std::string{ trimmed( variable.m_text ) } } );
			}
		}

		// its id and final time.
		void read_attempt( const node_t& attempt, lss_run_t& run ) {
			lss_attempt_t out{ 0, time_of( &attempt, run.m_game_time ), 0, 0 };
			std::int64_t  id{ };
			if( const std::string* text_id = attempt.attribute( "id" ); text_id && signed_whole( *text_id, id ) )
				out.m_id = static_cast< std::int32_t >( id );

			// when it started and ended; without an end, the start stands for both.
			std::int64_t when{ };
			if( const std::string* started = attempt.attribute( "started" ); started && parse_date( *started, when ) )
				out.m_started_at = when;

			if( const std::string* ended = attempt.attribute( "ended" ); ended && parse_date( *ended, when ) )
				out.m_ended_at = when;
			else
				out.m_ended_at = out.m_started_at;

			run.m_attempts.push_back( out );
		}
	}

	bool parse_lss( std::string_view text, lss_run_t& run, std::string& problem ) {
		// parse the XML.
		run = { };
		node_t root;

		if( !Reader{ text }.root( root ) ) {
			problem = "it isn't a readable XML file";
			return false;
		}

		// is it a splits file at all?
		const node_t* segments = root.child( "Segments" );
		if( root.m_name != "Run" || !segments ) {
			problem = "it isn't a LiveSplit splits file";
			return false;
		}

		// the run's own details.
		run.m_game     = std::string{ child_text( &root, "GameName" ) };
		run.m_category = std::string{ child_text( &root, "CategoryName" ) };

		std::int32_t offset{ };
		if( parse_time( child_text( &root, "Offset" ), offset ) )
			run.m_offset_ticks = offset;

		std::int64_t count{ };
		if( whole( child_text( &root, "AttemptCount" ), count ) )
			run.m_attempt_count = static_cast< std::uint32_t >( std::min< std::int64_t >( count, UINT32_MAX ) );

		// Game Time when any PB split, best segment or attempt has one.
		const node_t* history = root.child( "AttemptHistory" );

		for( const node_t& segment : segments->m_children )
			run.m_game_time = run.m_game_time || gives_game_time( personal_best( segment ) ) ||
			                  gives_game_time( segment.child( "BestSegmentTime" ) );

		for( std::size_t index = 0; history && index < history->m_children.size( ); ++index )
			run.m_game_time = run.m_game_time || gives_game_time( &history->m_children[ index ] );

		// the segments, then the metadata and the attempts.
		for( const node_t& segment : segments->m_children ) {
			if( segment.m_name == "Segment" )
				read_segment( segment, run );
		}

		if( const node_t* metadata = root.child( "Metadata" ) )
			read_metadata( *metadata, run );

		for( std::size_t index = 0; history && index < history->m_children.size( ); ++index ) {
			const node_t& attempt = history->m_children[ index ];
			if( attempt.m_name == "Attempt" )
				read_attempt( attempt, run );
		}

		// a run without segments has nothing to import.
		if( run.m_segments.empty( ) ) {
			problem = "it has no segments";
			return false;
		}

		return true;
	}

	bool parse_recent_splits( std::string_view text, std::vector< recent_splits_t >& recent ) {
		recent.clear( );

		// parse the XML and find the list.
		node_t root;

		if( !Reader{ text }.root( root ) )
			return false;

		const node_t* list = root.child( "RecentSplits" );
		if( !list )
			return false;

		// LiveSplit adds a file it opens at the end: the newest is last.
		for( auto file = list->m_children.rbegin( ); file != list->m_children.rend( ); ++file ) {
			const std::string_view path = trimmed( file->m_text );
			if( file->m_name != "SplitsFile" || path.empty( ) )
				continue;

			const std::string* game     = file->attribute( "gameName" );
			const std::string* category = file->attribute( "categoryName" );

			recent_splits_t splits{ };
			splits.m_path = std::string{ path };

			if( game )
				splits.m_game = *game;

			if( category )
				splits.m_category = *category;

			recent.push_back( std::move( splits ) );
		}

		return true;
	}

	bool read_lss( const std::string& path, lss_run_t& run, std::string& problem ) {
		// a long history per map runs to tens of megabytes.
		constexpr std::size_t max_lss_size{ 256 * 1024 * 1024 };
		std::string           text;

		if( !read_file( path, text, max_lss_size ) ) {
			problem = "it couldn't be read";
			return false;
		}

		return parse_lss( text, run, problem );
	}
}
