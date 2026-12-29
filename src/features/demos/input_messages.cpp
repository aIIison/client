#include "input_messages.h"

#include "recorded_commands.h"
#include "settings/settings_keys.h"
#include "stamp_messages.h"

#include <algorithm>
#include <cstdlib>

namespace p2sr::demos::stamp {
	// -- a command --

	namespace {
		// the most bytes of a variable's value.
		constexpr std::size_t max_value{ 160 };

		std::string key_text( std::int32_t code ) {
			const char* const name = settings::engine_key_name( code );
			return name ? name : "with code " + std::to_string( code );
		}

		std::string source_text( const command_asker_t& source ) {
			switch( source.m_origin ) {
			case command_origin_t::key:
				return "key " + key_text( source.m_number );

			case command_origin_t::client:
				return "the client";

			case command_origin_t::console:
				return "the client's console";

			case command_origin_t::action:
				return "custom action " + std::to_string( source.m_number );

			case command_origin_t::release:
				return "the client's release for key " + key_text( source.m_number );

			case command_origin_t::place:
				return "a value by place";

			case command_origin_t::unknown:
				break;
			}

			return "the game's console, a script or the game";
		}

		// whether a variable has the value it was given: as text, or as a number ("90" and "90.0").
		bool same_value( std::string_view asked, const char* value ) {
			if( asked.size( ) > 1 && asked.front( ) == '"' && asked.back( ) == '"' )
				asked = asked.substr( 1, asked.size( ) - 2 );

			if( asked == value )
				return true;

			const std::string text{ asked };
			char*             asked_end{ };
			char*             value_end{ };
			const float       asked_number = std::strtof( text.c_str( ), &asked_end );
			const float       number       = std::strtof( value, &value_end );

			return asked_end != text.c_str( ) && value_end != value && asked_number == number;
		}

		// never more than the client saw: that a command ran doesn't say what it did.
		std::string result_text( const seen_command_t& seen, bool whole ) {
			if( !seen.m_value || !whole )
				return "asked";

			const std::string now = std::string{ seen.m_value }.substr( 0, max_value );

			return same_value( seen.m_arguments, seen.m_value ) ? "applied, now " + now : "asked, and is " + now;
		}
	}

	MessageWriter command( const seen_command_t& seen, const char* refusal ) {
		const bool        whole = recorded( seen.m_name, seen.m_arguments, seen.m_flags ) == recorded_t::whole;
		const std::string text  = recorded_text( seen.m_name, seen.m_arguments, seen.m_flags );

		MessageWriter out = message( message_command );
		out.text( text.c_str( ) );
		out.text( source_text( seen.m_source ).c_str( ) );
		out.text( refusal ? refusal : result_text( seen, whole ).c_str( ) );

		return out;
	}

	const char* refusal_text( int flags, bool guest, bool cheats ) noexcept {
		if( guest && ( flags & sdk::FCVAR_GAMEDLL ) != 0 )
			return "unknown (sent to the host)";

		if( ( flags & sdk::FCVAR_DEVELOPMENTONLY ) != 0 )
			return "blocked (the game doesn't offer it)";

		if( ( flags & sdk::FCVAR_CHEAT ) != 0 && !cheats )
			return "blocked (a cheat, and sv_cheats is 0)";

		return "blocked (the game doesn't say why)";
	}

	// -- the others, all text --

	MessageWriter history_start( const char* why, const std::string& buttons, const std::string& lost ) noexcept {
		MessageWriter out = message( message_history_start );
		out.text( why );
		out.text( buttons.c_str( ) );
		out.text( lost.c_str( ) );

		return out;
	}

	MessageWriter command_sight( const char* problem, const char* refusals_problem ) {
		std::string text = "seen, with the refused ones";

		if( problem )
			text = std::string{ "not seen (" } + problem + ")";
		else if( refusals_problem )
			text = std::string{ "seen, the refused ones not (" } + refusals_problem + ")";

		return text_message( message_command_sight, text.c_str( ) );
	}

	MessageWriter custom_action( std::uint32_t id, const std::string& run ) noexcept {
		return pair_message( message_custom_action, std::to_string( id ).c_str( ), run.c_str( ) );
	}

	MessageWriter buttons_held( const std::string& buttons ) noexcept {
		return text_message( message_buttons_held, buttons.c_str( ) );
	}

	// -- reading --

	namespace {
		// "<command> from <source>: <result>"
		bool command_entry( message_reader_t& reader, entry_t& entry ) {
			std::string text, source, result;

			if( !reader.text( text ) || !reader.text( source ) || !reader.text( result ) )
				return false;

			entry.m_name  = "command";
			entry.m_value = text + " from " + source + ": " + result;

			return !text.empty( );
		}

		// "begins as <why>, buttons held: <buttons>, no room for <lost>"
		bool history_entry( message_reader_t& reader, entry_t& entry ) {
			std::string why, buttons, lost;

			if( !reader.text( why ) || !reader.text( buttons ) || !reader.text( lost ) )
				return false;

			entry.m_name  = "history";
			entry.m_value = "begins as " + why + ", buttons held: " + buttons;

			entry.m_lacks = !lost.empty( );

			if( entry.m_lacks )
				entry.m_value += ", no room for " + lost;

			return true;
		}

		bool action_entry( message_reader_t& reader, entry_t& entry ) {
			std::string id;

			if( !reader.text( id ) || !reader.text( entry.m_value ) )
				return false;

			entry.m_name = "custom action " + id;

			return true;
		}
	}

	bool input_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry ) {
		switch( type ) {
		case message_command:
			return command_entry( reader, entry );

		case message_history_start:
			return history_entry( reader, entry );

		case message_custom_action:
			return action_entry( reader, entry );

		case message_command_sight:
			entry.m_name = "commands";
			break;

		case message_buttons_held:
			entry.m_name = "buttons held:";
			break;

		default:
			return false;
		}

		return reader.text( entry.m_value );
	}

	std::string commands_text( const report_t& report ) {
		const entry_t* const sight = find( report, message_command_sight );

		if( !sight )
			return "not recorded";

		const auto count = std::count_if( report.m_entries.begin( ), report.m_entries.end( ), []( const entry_t& entry ) {
			return entry.m_type == message_command;
		} );

		return sight->m_value + "; " + std::to_string( count ) + " commands";
	}
}
