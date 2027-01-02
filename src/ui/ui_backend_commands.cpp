#include "ui_backend.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <iterator>
#include <utility>

// the UiBackend's commands: what Ui queues on any thread, and running them on
// the presenting one.

namespace p2sr {
	namespace {
		// a command about one HUD element, named by its id.
		bool hud_command( ui_command_t::kind_t kind ) noexcept {
			using kind_t = ui_command_t::kind_t;

			switch( kind ) {
			case kind_t::add_hud:
			case kind_t::remove_hud:
			case kind_t::hud_visible:
			case kind_t::hud_position:
			case kind_t::hud_anchor:
			case kind_t::hud_style:
				return true;
			default:
				return false;
			}
		}

		// takes the commands that belong to something from the one that made it
		// on; false when that one isn't queued any more.
		template < typename made_t, typename belongs_t >
		bool take_back( std::vector< ui_command_t >& commands, const made_t& made, const belongs_t& belongs ) {
			const auto first = std::find_if( commands.begin( ), commands.end( ), made );
			if( first == commands.end( ) )
				return false;

			commands.erase( std::remove_if( first, commands.end( ), belongs ), commands.end( ) );
			return true;
		}
	}

	std::vector< std::pair< ui_command_t::kind_t, std::string > > UiBackend::queued_commands( ) {
		std::vector< std::pair< ui_command_t::kind_t, std::string > > commands;
		const std::lock_guard                                         lock{ m_command_mutex };

		for( const ui_command_t& queued : m_commands )
			commands.emplace_back( queued.m_kind, queued.m_name );

		return commands;
	}

	void UiBackend::drop_commands( ) {
		const std::lock_guard lock{ m_command_mutex };
		m_commands.clear( );

		// a screen counts as open once it is asked for.
		m_open_screens.store( 0, std::memory_order_relaxed );
	}

	// a model destroyed before it was ever built (no device yet, or
	// never one, as in the tests): drop what was queued for it and
	// free its slot now, so models that come and go never run out.
	bool UiBackend::drop_unbuilt_model( ui_model_t model ) {
		const auto creates = [ model ]( const ui_command_t& queued ) {
			return queued.m_kind == ui_command_t::kind_t::create_model && queued.m_model == model;
		};

		const auto belongs = [ model ]( const ui_command_t& queued ) { return queued.m_model == model; };
		if( !take_back( m_commands, creates, belongs ) )
			return false;

		m_models[ model - 1 ].m_variable_count.store( 0, std::memory_order_relaxed );
		m_models[ model - 1 ].m_used.store( false, std::memory_order_release );

		return true;
	}

	// the same for a HUD element removed before it was ever added, so
	// elements that come and go never fill the queue.
	bool UiBackend::drop_unbuilt_hud( const std::string& id ) {
		const auto adds = [ &id ]( const ui_command_t& queued ) {
			return queued.m_kind == ui_command_t::kind_t::add_hud && queued.m_name == id;
		};

		const auto belongs = [ &id ]( const ui_command_t& queued ) {
			return hud_command( queued.m_kind ) && queued.m_name == id;
		};

		return take_back( m_commands, adds, belongs );
	}

	void UiBackend::hold_toasts( bool held ) {
		std::vector< ui_command_t > toasts;
		const auto                  stays = []( const ui_command_t& queued ) { return queued.m_kind != ui_command_t::kind_t::toast; };

		{
			const std::lock_guard lock{ m_command_mutex };
			m_toasts_wait = held;

			if( held ) {
				// the ones that no frame has shown yet wait too.
				const auto first = std::stable_partition( m_commands.begin( ), m_commands.end( ), stays );
				std::move( first, m_commands.end( ), std::back_inserter( m_waiting_toasts ) );
				m_commands.erase( first, m_commands.end( ) );
			}
			else
				toasts.swap( m_waiting_toasts );
		}

		for( ui_command_t& toast : toasts )
			queue( std::move( toast ) );
	}

	void UiBackend::queue( ui_command_t command ) {
		// the model's events still queued for the game thread are dropped
		// from now on (run_events), whether or not the command fits.
		if( command.m_kind == ui_command_t::kind_t::destroy_model && valid_model( command.m_model ) )
			m_models[ command.m_model - 1 ].m_generation.fetch_add( 1, std::memory_order_relaxed );

		{
			const std::lock_guard lock{ m_command_mutex };

			if( command.m_kind == ui_command_t::kind_t::toast && m_toasts_wait ) {
				m_waiting_toasts.push_back( std::move( command ) );
				return;
			}

			// nobody drains the queue: drop it.
			if( m_commands.size( ) >= max_queued_commands ) {
				m_warnings.fetch_add( 1, std::memory_order_relaxed );
				return;
			}

			// taking away what was never built takes its commands back instead.
			if( command.m_kind == ui_command_t::kind_t::destroy_model && drop_unbuilt_model( command.m_model ) )
				return;

			if( command.m_kind == ui_command_t::kind_t::remove_hud && drop_unbuilt_hud( command.m_name ) )
				return;

			// the keys held now began before the screen showed.
			if( command.m_kind == ui_command_t::kind_t::open ) {
				m_open_screens.fetch_add( 1, std::memory_order_relaxed );
				m_stale_keys.screen_opened( );
			}

			m_commands.push_back( std::move( command ) );
		}

		m_has_commands.store( true, std::memory_order_release );
	}

	void UiBackend::apply_commands( ) {
		std::vector< ui_command_t > commands;

		// take them all; when the queue is busy they wait for the next frame.
		{
			const std::unique_lock lock{ m_command_mutex, std::try_to_lock };
			if( lock.owns_lock( ) ) {
				commands.swap( m_commands );
				m_has_commands.store( false, std::memory_order_release );
			}
		}

		// a switch closes one screen and opens another. every document the batch opens is loaded before any of
		// it applies: a big page takes up to a second, and loading it in between would let the closing screen
		// fade out first and show what is behind.
		for( const ui_command_t& command : commands ) {
			if( command.m_kind != ui_command_t::kind_t::open )
				continue;

			if( screen_t* screen = find_screen( command.m_name ) )
				load( *screen );
		}

		for( ui_command_t& command : commands )
			apply( command );

		step_back( );
	}

	void UiBackend::apply( ui_command_t& command ) {
		using kind_t = ui_command_t::kind_t;

		switch( command.m_kind ) {
		case kind_t::add_screen: {
			screen_t screen{ };
			screen.m_id   = command.m_name;
			screen.m_path = command.m_text;
			put_screen( m_screens, std::move( screen ), [ this ]( screen_t& old ) { drop_screen( old ); } );
			break;
		}
		case kind_t::remove_screen:
			erase_screen( m_screens, command.m_name, [ this ]( screen_t& old ) { drop_screen( old ); } );
			route_pointer( );
			break;
		case kind_t::preload:
			m_preload.push_back( command.m_name );
			break;
		case kind_t::open:
			open_screen( command.m_name );
			break;
		case kind_t::close:
			close_screen( command.m_name );
			break;
		case kind_t::close_all:
			close_screens( );
			break;
		case kind_t::create_model:
			create_model( command );
			break;
		case kind_t::destroy_model:
			destroy_model( command.m_model );
			break;
		case kind_t::bind:
			bind_value( command );
			break;
		case kind_t::bind_list:
			bind_list( command );
			break;
		case kind_t::bind_event:
			bind_event( command );
			break;
		case kind_t::fade_in_picture:
			m_shade.settle( 1.0f, ui_clock( ) );
			m_shade.start( 0.0f, ui_clock( ) );
			m_shaded = true;
			break;
		case kind_t::hold_picture:
			hold_picture( command.m_value != 0 );
			break;
		case kind_t::toast:
			show_toast( command.m_text, command.m_value );
			break;
		case kind_t::progress:
			show_progress( command.m_text, command.m_x );
			break;
		case kind_t::add_hud:
			add_hud( command.m_name, command.m_text );
			break;
		case kind_t::remove_hud:
			remove_hud( command.m_name );
			break;
		case kind_t::hud_visible:
		case kind_t::hud_position:
		case kind_t::hud_anchor:
		case kind_t::hud_style:
			for( hud_t& element : m_hud ) {
				if( element.m_id == command.m_name && element.m_document )
					change_hud( element, command );
			}

			break;
		case kind_t::add_stylesheet:
			add_stylesheet( command.m_name, command.m_text );
			break;
		case kind_t::remove_stylesheet:
			remove_stylesheet( command.m_name );
			break;
		case kind_t::add_font:
			// m_value 1: a fallback face, for the characters no other face has.
			Rml::LoadFontFace( command.m_text, command.m_value != 0 );
			break;
		case kind_t::probe:
			probe( command.m_name, command.m_text );
			break;
		case kind_t::release_image:
			Rml::ReleaseTexture( command.m_text );
			break;
		}
	}

	void UiBackend::close_screen( const std::string& id ) {
		screen_t* screen = find_screen( id );
		if( !screen || !screen->m_open )
			return;

		hide_screen( *screen );
		m_open_screens.fetch_sub( 1, std::memory_order_relaxed );
	}

	void UiBackend::close_screens( ) {
		for( screen_t& screen : m_screens ) {
			if( screen.m_open )
				hide_screen( screen );
		}

		m_open_screens.store( 0, std::memory_order_relaxed );
	}
}
