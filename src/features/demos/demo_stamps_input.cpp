#include "demo_stamps.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "custom_actions/key_runs.h"
#include "recorded_commands.h"

// what the player and the client did, in a demo: each command, custom action and change as it comes, and in a
// recording's first file those of the level so far.
namespace p2sr::demos {
	// -- the history --

	// what came before belongs to another level.
	void DemoStamps::restart_history( const char* why ) {
		if( !m_history.empty( ) )
			m_history = { };

		m_history_start = { why, now( ), m_buttons };
	}

	void DemoStamps::remember( const stamp::MessageWriter& message, stream_t stream ) {
		const bool done = stream == stream_t::actions || stream == stream_t::input;

		// what a file starts with is so already, not done now.
		if( !done || m_opening )
			return;

		if( message.ok( ) )
			m_history.hold( stream, message, now( ) );
		else
			m_history.lose( stream, "too long", 1, now( ) );
	}

	// a recording's first file: waited has the runs' own messages, and gets the history around them.
	void DemoStamps::add_history( HeldStamps& waited ) const {
		HeldStamps        since = m_history;
		const std::string lost  = since.take_lost( );
		waited.merge( since );

		// what it begins with goes first. it isn't one of the actions that there is room for.
		const std::string buttons = m_history_start.m_buttons.text( );
		HeldStamps        history;

		history.hold( stream_t::changes, stamp::history_start( m_history_start.m_why, buttons, lost ),
		              m_history_start.m_moment );
		history.append( std::move( waited ) );

		waited = std::move( history );
	}

	// -- a file --

	void DemoStamps::start_input( ) {
		const CommandWatch& watch = game( ).command_watch( );

		write( stamp::command_sight( watch.problem( ), watch.refusals_problem( ) ), stream_t::changes );
		write_buttons( );
	}

	void DemoStamps::write_buttons( ) {
		write( stamp::buttons_held( m_buttons.text( ) ), stream_t::changes );
	}

	// -- what is done --

	void DemoStamps::command_ran( const seen_command_t& command ) {
		seen_command_t seen = command;

		// a key's bind looks like any other command.
		if( seen.m_source.m_origin == command_origin_t::unknown )
			seen.m_source = get< custom_actions::KeyRuns >( ).key_source( seen.m_text );

		if( seen.m_ran ) {
			command_seen( seen, nullptr );
			return;
		}

		// why didn't it run?
		const bool  guest = client( ).game_state( ).m_coop_role == coop_role_t::guest;
		float       cheats{ };
		const bool  known   = client( ).variable_value( "sv_cheats", cheats );
		const char* refusal = stamp::refusal_text( seen.m_flags, guest, !known || cheats != 0.0f );

		command_seen( seen, refusal );
	}

	void DemoStamps::command_seen( const seen_command_t& command, const char* refusal ) {
		const recorded_t how = recorded( command.m_name, command.m_arguments, command.m_flags );

		if( how == recorded_t::never )
			return;

		// a variable's name alone only prints it.
		if( command.m_value && command.m_arguments.empty( ) )
			return;

		const bool button = button_command( command.m_name ) && how == recorded_t::whole;

		if( button && !refusal )
			m_buttons.ran( command.m_text );

		write( stamp::command( command, refusal ), button ? stream_t::input : stream_t::actions );
	}

	void DemoStamps::action_ran( std::uint32_t id, const std::string& run ) {
		// the actions are there before the demos are: what could run then is in each file's start.
		if( !works( ) )
			return;

		write( stamp::custom_action( id, run ), stream_t::actions );
	}

	void DemoStamps::input( bool pressed, const char* key, const char* actions ) {
		// the commands themselves are in the level's history.
		put( stamp::input( pressed, key, actions ), stream_t::input );
	}

	void DemoStamps::keys_lost( std::uint32_t count ) {
		m_history.lose( stream_t::input, "too many keys at once", count, now( ) );

		if( m_recording )
			m_held.lose( stream_t::input, "too many keys at once", count, now( ) );
	}
}
