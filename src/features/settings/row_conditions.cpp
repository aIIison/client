#include "row_conditions.h"

#include "text.h"

#include <cstring>

namespace p2sr::settings {
	namespace {
		constexpr condition_t groups[]{ only_in::players, only_in::colours, only_in::modes };

		// the "<setting>=" entry of a list: where its words start, or null.
		const char* entry_words( const char* list, const char* setting ) noexcept {
			const std::size_t length = std::strlen( setting );
			for( const char* entry = list; entry && *entry; ) {
				const char* end = std::strchr( entry, ';' );
				if( std::strncmp( entry, setting, length ) == 0 && entry[ length ] == '=' )
					return entry + length + 1;

				entry = end ? end + 1 : nullptr;
			}

			return nullptr;
		}
	}

	condition_t possible_conditions( const play_t& play ) noexcept {
		const condition_t modes = play.m_practice ? only_in::practice : only_in::challenge_mode | only_in::fullgame;
		if( !play.m_in_level )
			return only_in::players | only_in::colours | modes;

		condition_t possible = play.m_coop ? only_in::coop : only_in::single_player;
		if( play.m_coop && play.m_blue )
			possible |= only_in::blue;
		if( play.m_coop && play.m_orange )
			possible |= only_in::orange;
		if( play.m_practice )
			return possible | only_in::practice;

		return possible | ( play.m_challenge_mode ? only_in::challenge_mode : only_in::fullgame );
	}

	bool condition_holds( condition_t condition, condition_t possible ) noexcept {
		for( const condition_t group : groups ) {
			if( ( condition & group ) && !( condition & group & possible ) )
				return false;
		}

		return true;
	}

	void condition_tag( condition_t condition, char* out, std::size_t size ) noexcept {
		if( !out || size == 0 )
			return;

		out[ 0 ] = '\0';
		std::string tag;

		for( const condition_t group : groups ) {
			if( !( condition & group ) )
				continue;

			bool first = true;
			if( !tag.empty( ) )
				tag += " \xC2\xB7 ";  // U+00B7, the middle dot

			for( const condition_name_t& name : condition_names ) {
				if( !( name.m_bit & group & condition ) )
					continue;

				// the first label keeps its capital, the rest go on in lowercase.
				if( !first )
					tag += " or ";

				const std::size_t start = tag.size( );
				tag += name.m_label;
				if( !first )
					tag[ start ] = lowercase( tag[ start ] );

				first = false;
			}
		}

		copy_text( out, size, tag );
	}

	std::string condition_words( condition_t condition ) {
		std::string words;
		for( const condition_name_t& name : condition_names ) {
			if( !( condition & name.m_bit ) )
				continue;

			if( !words.empty( ) )
				words += '+';

			words += name.m_word;
		}

		return words;
	}

	condition_t parse_condition( const char* words ) noexcept {
		condition_t condition = only_in::anywhere;
		for( const char* word = words; word && *word; ) {
			const char*       end    = word + std::strcspn( word, "+;" );
			const std::size_t length = static_cast< std::size_t >( end - word );

			for( const condition_name_t& name : condition_names ) {
				if( std::strlen( name.m_word ) == length && std::strncmp( word, name.m_word, length ) == 0 )
					condition |= name.m_bit;
			}

			if( *end != '+' )
				break;

			word = end + 1;
		}

		return condition;
	}

	condition_t find_condition( const char* list, const char* setting ) noexcept {
		if( !list || !setting || !setting[ 0 ] )
			return only_in::anywhere;

		return parse_condition( entry_words( list, setting ) );
	}

	std::string with_condition( const char* list, const char* setting, condition_t condition ) {
		// every other entry as it was, then this row's.
		std::string       result;
		const std::string prefix = std::string{ setting ? setting : "" } + "=";

		for( const char* entry = list; entry && *entry; ) {
			const char*       end    = std::strchr( entry, ';' );
			const std::string text   = end ? std::string{ entry, end } : std::string{ entry };
			const bool        others = !text.empty( ) && text.compare( 0, prefix.size( ), prefix ) != 0;

			if( others ) {
				if( !result.empty( ) )
					result += ';';

				result += text;
			}

			entry = end ? end + 1 : nullptr;
		}

		const std::string words = condition_words( condition & only_in::every );
		if( setting && setting[ 0 ] && !words.empty( ) ) {
			if( !result.empty( ) )
				result += ';';

			result += prefix + words;
		}

		return result;
	}
}
