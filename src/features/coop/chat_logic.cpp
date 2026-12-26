#include "chat_logic.h"

#include "coop/hide_sar_chat.h"
#include "text.h"

#include <algorithm>
#include <cstring>

// the client's chat as plain data: what shows, what is kept, what is sent.
namespace p2sr::chat {
	namespace {
		// the byte where a cut must stop so it keeps whole characters.
		std::size_t whole( const char* text, std::size_t length ) noexcept {
			while( length > 0 && ( static_cast< unsigned char >( text[ length ] ) & 0xC0 ) == 0x80 )
				--length;

			return length;
		}

		// text[ from, to ) clamped into out.
		void part( char* out, std::size_t capacity, const char* text, std::size_t from, std::size_t to ) noexcept {
			copy_text( out, capacity, text + from, to > from ? to - from : 0 );
		}

		// a text's three parts around what is selected of it, each m_capacity long.
		struct parts_t {
			char*       m_before;
			char*       m_marked;
			char*       m_after;
			std::size_t m_capacity;
		};

		// splits [ begin, end ) of text around the selected [ from, to ).
		void split( const char* text, std::size_t begin, std::size_t end, std::size_t from, std::size_t to,
		            const parts_t& parts ) noexcept {
			const std::size_t start = std::clamp( from, begin, end );
			const std::size_t stop  = std::clamp( to, start, end );

			part( parts.m_before, parts.m_capacity, text, begin, start );
			part( parts.m_marked, parts.m_capacity, text, start, stop );
			part( parts.m_after, parts.m_capacity, text, stop, end );
		}
	}

	const char* verdict_name( verdict_t verdict ) noexcept {
		switch( verdict ) {
		case verdict_t::shown:
			return "shown";

		case verdict_t::game_filter:
			return "game filter";

		case verdict_t::client_rename:
			return "client rename";

		case verdict_t::sar_sync:
			return "SAR sync";

		default:
			return "unknown";
		}
	}

	std::size_t clean_text( const char* text, char* out, std::size_t capacity ) noexcept {
		if( !out || capacity == 0 )
			return 0;

		// every character but the control ones, while there is room.
		std::size_t length{ };
		const char* at = text;

		for( ; at && *at; ++at ) {
			const auto byte = static_cast< unsigned char >( *at );
			if( byte < 0x20u || byte == 0x7Fu )
				continue;

			if( length + 1 >= capacity )
				break;

			out[ length++ ] = *at;
		}

		// a character cut by the end of out goes whole: its bytes kept so far go with it.
		if( at && ( static_cast< unsigned char >( *at ) & 0xC0 ) == 0x80 ) {
			while( length > 0 && ( static_cast< unsigned char >( out[ length - 1 ] ) & 0xC0 ) == 0x80 )
				--length;

			if( length > 0 )
				--length;
		}

		out[ length ] = '\0';
		return length;
	}

	sender_t split_sender( const char* text ) noexcept {
		if( !text )
			return { 0, 0 };

		const char* colon = std::strchr( text, ':' );
		if( !colon )
			return { 0, 0 };

		// the name ends before the colon and its spaces.
		std::size_t name = static_cast< std::size_t >( colon - text );
		while( name > 0 && text[ name - 1 ] == ' ' )
			--name;

		// the message starts after them.
		std::size_t message = static_cast< std::size_t >( colon - text ) + 1;
		while( text[ message ] == ' ' )
			++message;

		return { name, message };
	}

	verdict_t judge_line( std::int32_t player, std::int32_t filter, const char* text,
	                      const line_context_t& context ) noexcept {
		// a player's own words: only SAR's machine talk is kept out.
		if( player > 0 && filter == 0 ) {
			const sender_t sender = split_sender( text );
			return sar_chat_line( text + sender.m_message ) ? verdict_t::sar_sync : verdict_t::shown;
		}

		// a name change the client made.
		if( filter & filter_name_change ) {
			for( std::size_t index = 0; index < context.m_client_name_count; ++index ) {
				const char* name = context.m_client_names[ index ];
				if( name && name[ 0 ] && text && std::strstr( text, name ) )
					return verdict_t::client_rename;
			}
		}

		// what the game's own filters drop.
		const bool never  = ( filter & filter_never_shown ) != 0;
		const bool wanted = ( filter & context.m_filter_flags ) != 0;
		if( filter != 0 && ( never || !wanted ) )
			return verdict_t::game_filter;

		return verdict_t::shown;
	}

	bool say_line( const char* text, bool team, char* out, std::size_t capacity ) noexcept {
		if( !out || capacity == 0 )
			return false;

		out[ 0 ] = '\0';

		// the text, without the spaces around it.
		char        clean[ line_t::text_capacity ];
		std::size_t length = clean_text( text, clean, sizeof( clean ) );
		std::size_t start{ };

		while( start < length && clean[ start ] == ' ' )
			++start;

		while( length > start && clean[ length - 1 ] == ' ' )
			--length;

		if( start == length )
			return false;

		// is there room for the command and its quotes? a long text is cut at a whole character.
		const char* command = team ? "say_team \"" : "say \"";
		const auto  prefix  = std::strlen( command );
		if( capacity < prefix + 3 )
			return false;

		if( prefix + ( length - start ) + 2 > capacity )
			length = start + whole( clean + start, capacity - prefix - 2 );

		// say "<text>", its own quotes made single.
		std::memcpy( out, command, prefix );
		std::size_t at = prefix;

		for( std::size_t index = start; index < length; ++index )
			out[ at++ ] = clean[ index ] == '"' ? '\'' : clean[ index ];

		out[ at++ ] = '"';
		out[ at ]   = '\0';

		return true;
	}

	void Renames::note( const char* name, double now ) noexcept {
		if( !name || !name[ 0 ] )
			return;

		// the name as the game took it: name2 drops these.
		char        kept[ name_capacity * 4 ];
		std::size_t length{ };

		for( const char* at = name; *at && length + 1 < sizeof( kept ); ++at ) {
			const auto byte = static_cast< unsigned char >( *at );
			if( byte >= 0x20u && byte != 0x7Fu && byte != '"' && byte != ';' )
				kept[ length++ ] = *at;
		}

		kept[ length ] = '\0';
		if( length == 0 )
			return;

		// it takes the oldest one's place.
		entry_t& entry = m_entries[ m_next ];
		copy_text( entry.m_name, kept );
		entry.m_until = now + keep_seconds;
		m_next        = ( m_next + 1 ) % capacity;
	}

	std::size_t Renames::names( double now, const char* ( &names )[ capacity ] ) const noexcept {
		std::size_t count{ };
		for( const entry_t& entry : m_entries ) {
			if( entry.m_name[ 0 ] && now < entry.m_until )
				names[ count++ ] = entry.m_name;
		}

		return count;
	}

	bool History::add( const char* text, std::int32_t player, double now, const void* source ) noexcept {
		if( !text || !text[ 0 ] )
			return false;

		// split screen's second HUD prints the same line again.
		if( m_count > 0 ) {
			const line_t& last   = newest( );
			const bool    recent = now - last.m_time < duplicate_seconds;
			const bool    same   = last.m_player == player && std::strcmp( last.m_text, text ) == 0;
			if( last.m_source != source && recent && same )
				return false;
		}

		// the oldest makes room.
		if( m_count == capacity ) {
			m_first = ( m_first + 1 ) % capacity;
			--m_count;
		}

		// the line at the end.
		line_t& line = m_lines[ ( m_first + m_count ) % capacity ];
		++m_count;
		copy_text( line.m_text, text );

		// who said it, and when.
		const sender_t sender = player > 0 ? split_sender( line.m_text ) : sender_t{ 0, 0 };
		line.m_name_length    = sender.m_name_length;
		line.m_message        = sender.m_message;
		line.m_player         = player;
		line.m_time           = now;
		line.m_sequence       = ++m_sequence;
		line.m_source         = source;

		return true;
	}

	void History::clear( ) noexcept {
		m_first = 0;
		m_count = 0;
	}

	const line_t* History::find( std::uint64_t sequence ) const noexcept {
		// is it still kept?
		if( m_count == 0 || sequence < at( 0 ).m_sequence || sequence > newest( ).m_sequence )
			return nullptr;

		return &at( static_cast< std::size_t >( sequence - at( 0 ).m_sequence ) );
	}

	void make_row( const line_t& line, const console::OutputSelection& selection, row_t& row ) noexcept {
		const std::size_t length = std::strlen( line.m_text );
		std::size_t       from{ };
		std::size_t       to{ };

		// nothing selected: the whole line is before the selection.
		if( !selection.range( line.m_sequence, length, from, to ) )
			from = to = length;

		// the sender's name and the message, each around the selected part.
		const parts_t     name_parts{ row.m_name_before, row.m_name_marked, row.m_name_after, sizeof( row.m_name_before ) };
		const parts_t     text_parts{ row.m_before, row.m_marked, row.m_after, sizeof( row.m_before ) };
		const std::size_t name = line.m_name_length < length ? line.m_name_length : length;
		split( line.m_text, 0, name, from, to, name_parts );
		split( line.m_text, name, length, from, to, text_parts );

		copy_text( row.m_text, line.m_text );
		row.m_player = line.m_player;
		row.m_line   = line.m_sequence;
	}

	std::string selection_text( const History& history, const console::OutputSelection& selection,
	                            std::size_t& lines ) {
		std::string text;
		lines = 0;

		for( std::size_t index = 0; index < history.size( ); ++index ) {
			const line_t&     line   = history.at( index );
			const std::size_t length = std::strlen( line.m_text );
			std::size_t       from{ };
			std::size_t       to{ };

			// is any of it selected?
			if( !selection.range( line.m_sequence, length, from, to ) )
				continue;

			if( lines++ > 0 )
				text += '\n';

			text.append( line.m_text + from, to > from ? to - from : 0 );
		}

		return text;
	}

}
