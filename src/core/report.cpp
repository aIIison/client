#include "report.h"

#include <cstdio>
#include <cstring>

// finds the states that changed since the last pass, and makes their texts.
namespace p2sr {
	// -- what a component says --

	void Report::state( const char* name, const char* word ) noexcept {
		end_state( );

		m_name = name;
		m_word = word;
		m_hash = 0;

		// both are the same text for as long as they are the same address.
		mix( reinterpret_cast< std::uintptr_t >( name ) );
		mix( reinterpret_cast< std::uintptr_t >( word ) );
	}

	void Report::value( const char* name, bool on ) noexcept {
		add( name, kind_t::toggle, on ? 1.0 : 0.0 );
	}

	void Report::value( const char* name, int value ) noexcept {
		add( name, kind_t::number, value );
	}

	void Report::value( const char* name, double value ) noexcept {
		add( name, kind_t::decimal, value );
	}

	void Report::value( const char* name, const char* text ) noexcept {
		if( !text || !text[ 0 ] )
			text = "none";

		const std::size_t begin = m_text_size;
		std::uint32_t     hash{ 2166136261u };

		for( ; *text; ++text ) {
			if( m_text_size + 1 >= max_text ) {
				m_text_size = begin;
				cut( );
				return;
			}

			const char letter        = *text == ' ' ? '_' : *text;
			hash                     = ( hash ^ static_cast< std::uint8_t >( letter ) ) * 16777619u;
			m_texts[ m_text_size++ ] = letter;
		}

		m_texts[ m_text_size++ ] = '\0';

		// where a text begins says nothing of it.
		mix( hash );
		add( name, kind_t::text, static_cast< double >( begin ) );
	}

	void Report::add( const char* name, kind_t kind, double number ) noexcept {
		if( m_value_count == max_values ) {
			cut( );
			return;
		}

		m_values[ m_value_count++ ] = { name, kind, number };

		std::uint64_t bits{ };
		std::memcpy( &bits, &number, sizeof( bits ) );
		mix( reinterpret_cast< std::uintptr_t >( name ) );
		mix( bits );
	}

	void Report::mix( std::uint64_t bits ) noexcept {
		m_hash = ( m_hash ^ bits ) * 0x9e3779b97f4a7c15u;
		m_hash ^= m_hash >> 32;
	}

	// a value of this state has no room. the state is another one than when it had.
	void Report::cut( ) noexcept {
		if( !m_cut )
			mix( 1 );

		m_cut = true;
	}

	// -- a pass --

	void Report::start( changed_fn_t changed, void* context ) noexcept {
		m_changed    = changed;
		m_context    = context;
		m_name       = nullptr;
		m_place      = 0;
		m_cut_states = 0;
	}

	void Report::finish( ) {
		end_state( );
		m_changed = nullptr;
	}

	// tells of the state that just ended, when it is another than in the pass before.
	void Report::end_state( ) {
		if( !m_name )
			return;

		const bool known = m_place < m_hashes.size( );

		if( !known )
			m_hashes.push_back( m_hash );

		if( !known || m_hashes[ m_place ] != m_hash ) {
			m_hashes[ m_place ] = m_hash;
			m_changed( m_context, m_name, text( ).c_str( ) );
			m_cut_states += m_cut ? 1 : 0;
		}

		++m_place;
		m_name        = nullptr;
		m_value_count = 0;
		m_text_size   = 0;
		m_cut         = false;
	}

	std::string Report::text( ) const {
		std::string text = m_word;

		for( std::size_t index = 0; index < m_value_count; ++index ) {
			const value_t& value = m_values[ index ];
			char           number[ 32 ];

			text += std::string{ " " } + value.m_name + "=";

			switch( value.m_kind ) {
			case kind_t::toggle:
				text += value.m_number != 0.0 ? "on" : "off";
				break;

			case kind_t::number:
				text += std::to_string( static_cast< int >( value.m_number ) );
				break;

			case kind_t::decimal:
				std::snprintf( number, sizeof( number ), "%.6g", value.m_number );
				text += number;
				break;

			case kind_t::text:
				text += &m_texts[ static_cast< std::size_t >( value.m_number ) ];
				break;
			}
		}

		if( m_cut )
			text += " [cut here]";

		return text;
	}
}
