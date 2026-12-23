#include "chat.h"

#include "qpc.h"
#include "screen_input.h"
#include "shell.h"
#include "text.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::chat {
	namespace {
		// RmlUi's key identifiers the chat box reads beyond ui_key's.
		constexpr std::int32_t key_backspace{ 69 };
		constexpr std::int32_t key_insert{ 98 };

		// mouse buttons, as RmlUi numbers them.
		constexpr std::int32_t left_button{ 0 };
		constexpr std::int32_t right_button{ 1 };

		// lines a wheel notch moves.
		constexpr float wheel_lines{ 3.0f };

		// the say lines kept for p2sr_chat.
		constexpr std::size_t sent_kept{ 8 };

		// a whole number event argument that can't be negative.
		bool argument_size( const char* const* arguments, std::size_t count, std::size_t& value,
		                    std::size_t index ) noexcept {
			std::int32_t number{ };
			if( !argument_number( arguments, count, number, index ) || number < 0 )
				return false;

			value = static_cast< std::size_t >( number );
			return true;
		}
	}

	Chat::~Chat( ) {
		remove( );
	}

	bool Chat::install( const chat_sources_t& sources ) {
		if( !sources.m_ui || !sources.m_events || !sources.m_run )
			return false;

		remove( );
		m_sources = sources;
		if( m_sources.m_config ) {
			Config& config = *m_sources.m_config;
			m_line_setting = config.find( line_seconds_setting );
			if( m_line_setting == invalid_setting )
				m_line_setting = config.add(
				    { line_seconds_setting, "client", "Chat", "Seconds a chat line stays",
				      "How long a chat line stays at the bottom left of the screen, in seconds, before it fades.",
				      setting_type_t::integer, default_line_seconds, 1.0, max_line_seconds, nullptr } );
			m_listening_config = config.add_listener( &on_setting, this );
		}

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const ui_field_t row_fields[]{
		    { "name_before", ui_value_t::text, offsetof( row_t, m_name_before ), sizeof( row_t::m_name_before ) },
		    { "name_marked", ui_value_t::text, offsetof( row_t, m_name_marked ), sizeof( row_t::m_name_marked ) },
		    { "name_after", ui_value_t::text, offsetof( row_t, m_name_after ), sizeof( row_t::m_name_after ) },
		    { "before", ui_value_t::text, offsetof( row_t, m_before ), sizeof( row_t::m_before ) },
		    { "marked", ui_value_t::text, offsetof( row_t, m_marked ), sizeof( row_t::m_marked ) },
		    { "after", ui_value_t::text, offsetof( row_t, m_after ), sizeof( row_t::m_after ) },
		    { "player", ui_value_t::integer, offsetof( row_t, m_player ), 0 },
		    { "faded", ui_value_t::toggle, offsetof( row_t, m_faded ), 0 },
		};
		constexpr std::size_t row_field_count = sizeof( row_fields ) / sizeof( row_fields[ 0 ] );

		bool bound = ui.bind_text( m_model, "input_before", m_input_view.m_before, sizeof( m_input_view.m_before ) ) &&
		             ui.bind_text( m_model, "input_marked", m_input_view.m_marked, sizeof( m_input_view.m_marked ) ) &&
		             ui.bind_text( m_model, "input_after", m_input_view.m_after, sizeof( m_input_view.m_after ) ) &&
		             ui.bind_toggle( m_model, "input_caret_first", &m_input_view.m_caret_first ) &&
		             ui.bind_toggle( m_model, "team", &m_team_view ) &&
		             ui.bind_toggle( m_model, "focus_input", &m_focus_input ) &&
		             ui.bind_toggle( m_model, "scrolled", &m_scrolled ) &&
		             ui.bind_list( m_model, "feed", row_fields, row_field_count, m_feed_rows, sizeof( row_t ),
		                           &m_feed_count ) &&
		             ui.bind_list( m_model, "lines", row_fields, row_field_count, m_history_rows, sizeof( row_t ),
		                           &m_history_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t control{ };
			std::int32_t shift{ };
			argument_number( arguments, count, control, 1 );
			argument_number( arguments, count, shift, 2 );
			if( argument_number( arguments, count, key ) )
				static_cast< Chat* >( context )->key( key, control != 0, shift != 0 );
		} );
		event( "text", []( void* context, const char* const* arguments, std::size_t count ) {
			if( count > 0 )
				static_cast< Chat* >( context )->text( arguments[ 0 ] );
		} );
		event( "scroll", []( void* context, const char* const* arguments, std::size_t count ) {
			if( count > 0 && arguments[ 0 ] )
				static_cast< Chat* >( context )->scroll( std::strtof( arguments[ 0 ], nullptr ) * wheel_lines );
		} );
		// a press on the line: the left button puts the caret under the mouse
		// (Shift selects to it) and starts a drag; the right one pastes.
		// arguments: text offset, button, shift.
		event( "field_press", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t  offset{ console::LineEditor::capacity };
			std::int32_t button{ };
			std::int32_t shift{ };
			if( !argument_number( arguments, count, button, 1 ) )
				return;
			argument_size( arguments, count, offset, 0 );
			argument_number( arguments, count, shift, 2 );
			auto&                 chat = *static_cast< Chat* >( context );
			const std::lock_guard lock{ chat.m_mutex };
			chat.m_history_focus = false;
			if( button == right_button )
				chat.m_paste = true;
			else if( button == left_button ) {
				chat.m_input.place( offset, shift != 0 );
				chat.m_drag = drag_t::input;
			}
			++chat.m_state_revision;
		} );
		event( "field_drag", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t offset{ };
			if( !argument_size( arguments, count, offset, 0 ) )
				return;
			auto&                 chat = *static_cast< Chat* >( context );
			const std::lock_guard lock{ chat.m_mutex };
			if( chat.m_drag != drag_t::input )
				return;
			chat.m_input.place( offset, true );
			++chat.m_state_revision;
		} );
		// a press on a line above the box: the left button starts a selection
		// there (Shift extends the one there is); the right one copies it.
		// arguments: row, text offset, button, shift.
		event( "line_press", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t  row{ };
			std::size_t  offset{ };
			std::int32_t button{ };
			std::int32_t shift{ };
			if( !argument_size( arguments, count, row, 0 ) || !argument_number( arguments, count, button, 2 ) )
				return;
			argument_size( arguments, count, offset, 1 );
			argument_number( arguments, count, shift, 3 );
			auto&                 chat = *static_cast< Chat* >( context );
			const std::lock_guard lock{ chat.m_mutex };
			chat.m_history_focus = true;
			if( button == right_button )
				chat.m_copy = true;
			else if( button == left_button ) {
				chat.press_history( row, offset, shift != 0 );
				chat.m_drag = drag_t::history;
			}
			++chat.m_state_revision;
		} );
		event( "line_drag", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t   row{ };
			std::size_t   offset{ };
			std::uint64_t line{ };
			if( !argument_size( arguments, count, row, 0 ) || !argument_size( arguments, count, offset, 1 ) )
				return;
			auto&                 chat = *static_cast< Chat* >( context );
			const std::lock_guard lock{ chat.m_mutex };
			if( chat.m_drag != drag_t::history || !chat.row_line( row, line ) )
				return;
			chat.m_selection.extend( { line, offset } );
			++chat.m_state_revision;
		} );
		event( "release", []( void* context, const char* const*, std::size_t ) {
			auto&                 chat = *static_cast< Chat* >( context );
			const std::lock_guard lock{ chat.m_mutex };
			chat.m_drag = drag_t::none;
		} );
		event( "action", []( void* context, const char* const* arguments, std::size_t count ) {
			auto&                 chat = *static_cast< Chat* >( context );
			const std::lock_guard lock{ chat.m_mutex };
			const char*           action = count > 0 && arguments[ 0 ] ? arguments[ 0 ] : "";
			if( std::strcmp( action, "close" ) == 0 )
				chat.m_close = true;
			else if( std::strcmp( action, "newest" ) == 0 )
				chat.m_scroll = 0;
			++chat.m_state_revision;
		} );

		bound = bound && ui.add_screen( screen_id, document ) && ui.add_hud_element( feed_element, feed_document ) &&
		        m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		if( !bound ) {
			remove( );
			return false;
		}

		// the feed grows up from its bottom left corner, above the game's
		// own HUD at the bottom; hidden until a line comes.
		ui.set_hud_element_anchor( feed_element, 0.0f, 1.0f );
		ui.set_hud_element_position( feed_element, feed_x, feed_y );
		ui.set_hud_element_visible( feed_element, false );
		m_installed = true;
		return true;
	}

	void Chat::remove( ) {
		close( );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_config && m_listening_config )
			m_sources.m_config->remove_listener( &on_setting, this );
		m_listening_config = false;
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->remove_hud_element( feed_element );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model         = invalid_model;
		m_line_setting  = invalid_setting;
		m_installed     = false;
		m_feed_shown    = false;
		m_feed_count    = 0;
		m_feed_flushing = false;
		m_feed_dirty    = false;
		m_feed_last     = 0;
		m_history.clear( );
		m_sources = { };
	}

	// ---- the game's lines and binds -------------------------------------------------

	bool Chat::receive( std::int32_t player, std::int32_t filter, const char* text, const void* source ) {
		if( !m_installed || ( m_sources.m_hud && !m_sources.m_hud( m_sources.m_context ) ) )
			return false;

		char clean[ line_t::text_capacity ];
		clean_text( text, clean, sizeof( clean ) );

		const double   time = now( );
		const char*    names[ Renames::capacity ]{ };
		line_context_t context{ };
		context.m_filter_flags      = m_sources.m_filter_flags ? m_sources.m_filter_flags( m_sources.m_context )
		                                                       : default_filter_flags;
		context.m_client_names      = names;
		context.m_client_name_count = m_renames.names( time, names );

		const verdict_t   verdict = judge_line( player, filter, clean, context );
		const std::size_t index   = static_cast< std::size_t >( verdict );
		++m_judged[ index ];
		if( verdict != verdict_t::shown ) {
			copy_text( m_kept_out[ index ], clean );
			return true;
		}

		if( m_history.add( clean, player, time, source ) )
			m_feed_dirty = true;
		return true;
	}

	void Chat::client_renamed( const char* name ) {
		// taking a name back names the one given, which that line names too.
		m_renames.note( name ? name : m_partner_name, now( ) );
		copy_text( m_partner_name, name ? name : "" );
	}

	bool Chat::open( bool team ) {
		if( !m_installed || ( m_sources.m_hud && !m_sources.m_hud( m_sources.m_context ) ) )
			return false;

		Ui& ui = *m_sources.m_ui;
		if( !ui.available( ) || !( ui.open( screen_id ) || ui.showing( screen_id ) ) )
			return false;

		m_open = true;
		m_swallow_text.store( true, std::memory_order_relaxed );
		{
			const std::lock_guard lock{ m_mutex };
			m_team          = team;
			m_history_focus = false;
			m_drag          = drag_t::none;
			m_scroll        = 0;
			m_close         = false;
			m_copy          = false;
			m_paste         = false;
			m_input.clear( );
			m_selection.clear( );
			m_pending.clear( );
			++m_state_revision;
		}
		// the feed hides while the box shows the same lines.
		m_feed_dirty = true;
		frame( );
		return true;
	}

	void Chat::close( ) {
		if( !m_open )
			return;

		m_open = false;
		if( m_sources.m_ui )
			m_sources.m_ui->close( screen_id );
		// the feed shows again from its next frame.
		m_feed_dirty = true;
	}

	// ---- the screen's input ---------------------------------------------------------

	void Chat::key( std::int32_t key, bool control, bool shift ) {
		const std::lock_guard lock{ m_mutex };
		m_swallow_text.store( false, std::memory_order_relaxed );
		if( control ) {
			// Ctrl+A and Ctrl+C act on the lines above after a press in them.
			if( key == ui_key::a && m_history_focus )
				m_selection.select_all( );
			else if( key == ui_key::a )
				m_input.select_all( );
			else if( key == ui_key::c && !m_history_focus )
				copy_field( false );
			else if( key == ui_key::c )
				m_copy = true;
			else if( key == ui_key::x )
				copy_field( true );
			else if( key == ui_key::v )
				m_paste = true;
			else if( key == ui_key::left )
				m_input.word_left( shift );
			else if( key == ui_key::right )
				m_input.word_right( shift );
			++m_state_revision;
			return;
		}

		if( shift && key == key_insert ) {
			m_paste = true;
			++m_state_revision;
			return;
		}

		if( key != ui_key::page_up && key != ui_key::page_down )
			m_history_focus = false;

		switch( key ) {
		case ui_key::enter:
		case ui_key::numpad_enter: {
			// Enter sends and closes, as the game's box does; a blank line
			// only closes.
			char line[ console::LineEditor::capacity + 16 ];
			if( say_line( m_input.text( ), m_team, line, sizeof( line ) ) )
				m_pending.emplace_back( line );
			m_input.clear( );
			m_close = true;
			break;
		}
		case ui_key::escape:
			m_close = true;
			break;
		case ui_key::page_up:
			scroll_by( static_cast< std::ptrdiff_t >( box_rows - 1 ) );
			break;
		case ui_key::page_down:
			scroll_by( -static_cast< std::ptrdiff_t >( box_rows - 1 ) );
			break;
		case ui_key::left:
			m_input.left( shift );
			break;
		case ui_key::right:
			m_input.right( shift );
			break;
		case ui_key::home:
			m_input.home( shift );
			break;
		case ui_key::end:
			m_input.end( shift );
			break;
		case key_backspace:
			m_input.backspace( );
			break;
		case ui_key::del:
			m_input.erase( );
			break;
		default:
			return;
		}
		++m_state_revision;
	}

	void Chat::text( const char* text ) {
		if( !text || !text[ 0 ] )
			return;

		// the say bind's own character, typed as it opened the box: no key
		// went down since.
		if( m_swallow_text.exchange( false, std::memory_order_relaxed ) )
			return;

		insert( text );
	}

	void Chat::insert( const char* text ) {
		const std::lock_guard lock{ m_mutex };
		m_history_focus = false;
		if( m_input.insert( text ) )
			++m_state_revision;
	}

	void Chat::scroll( float lines ) {
		const std::lock_guard lock{ m_mutex };
		// the wheel's delta is positive towards the user: down, to newer lines.
		scroll_by( static_cast< std::ptrdiff_t >( -lines ) );
	}

	void Chat::scroll_by( std::ptrdiff_t lines ) {
		if( lines < 0 && static_cast< std::size_t >( -lines ) >= m_scroll )
			m_scroll = 0;
		else
			m_scroll += static_cast< std::size_t >( lines );
		++m_state_revision;
	}

	void Chat::set_input( const char* text ) {
		const std::lock_guard lock{ m_mutex };
		m_input.set( text );
		m_history_focus = false;
		++m_state_revision;
	}

	void Chat::submit( ) {
		key( ui_key::enter, false, false );
	}

	// ---- selections -----------------------------------------------------------------

	bool Chat::row_line( std::size_t row, std::uint64_t& line ) const noexcept {
		if( row >= m_row_line_count )
			return false;

		line = m_row_lines[ row ];
		return true;
	}

	void Chat::press_history( std::size_t row, std::size_t offset, bool extend ) {
		std::uint64_t line{ };
		if( !row_line( row, line ) )
			return;

		if( extend )
			m_selection.extend( { line, offset } );
		else
			m_selection.start( { line, offset } );
	}

	// Ctrl+C and Ctrl+X in the line: its selection goes on the clipboard at
	// the next frame, the game thread's; a cut takes it out now.
	void Chat::copy_field( bool cut ) {
		if( !m_input.selected( ) )
			return;

		m_clipboard     = m_input.selection( );
		m_put_clipboard = true;
		if( cut )
			m_input.erase_selection( );
	}

	void Chat::select_history( std::size_t from_row, std::size_t from_offset, std::size_t to_row,
	                           std::size_t to_offset ) {
		const std::lock_guard lock{ m_mutex };
		std::uint64_t         line{ };
		press_history( from_row, from_offset, false );
		if( row_line( to_row, line ) )
			m_selection.extend( { line, to_offset } );
		m_history_focus = true;
		++m_state_revision;
	}

	void Chat::select_input( std::size_t from, std::size_t to ) {
		const std::lock_guard lock{ m_mutex };
		m_history_focus = false;
		m_input.place( from, false );
		m_input.place( to, true );
		++m_state_revision;
	}

	std::string Chat::input( ) const {
		const std::lock_guard lock{ m_mutex };
		return m_input.text( );
	}

	bool Chat::input_selection( std::size_t& start, std::size_t& end ) const {
		const std::lock_guard lock{ m_mutex };
		start = m_input.selection_start( );
		end   = m_input.selection_end( );
		return m_input.selected( );
	}

	// the clipboard is read here, on the game thread, as the OS layer asks;
	// pasted lines join with spaces into one chat line.
	void Chat::paste( ) {
		std::string clipboard;
		if( os::paste_text( clipboard ) )
			insert( console::paste_line( clipboard.c_str( ), " " ).c_str( ) );
	}

	void Chat::copy_history( ) {
		console::OutputSelection selection;
		{
			const std::lock_guard lock{ m_mutex };
			selection = m_selection;
		}
		if( selection.empty( ) )
			return;

		std::size_t       lines{ };
		const std::string text   = selection_text( m_history, selection, lines );
		const bool        copied = os::copy_text( text.c_str( ) );
		if( m_sources.m_ui ) {
			char message[ 64 ];
			std::snprintf( message, sizeof( message ),
			               copied ? "Copied %zu chat lines" : "The clipboard couldn't be reached", lines );
			m_sources.m_ui->toast( message, copied ? toast_t::success : toast_t::error );
		}
	}

	// ---- the frame ------------------------------------------------------------------

	void Chat::on_frame( void* context, const frame_event_t& ) {
		auto& chat = *static_cast< Chat* >( context );
		// nothing to do while the feed is empty and the box closed.
		if( !chat.m_open && chat.m_feed_count == 0 && !chat.m_feed_dirty )
			return;

		chat.frame( );
	}

	void Chat::on_setting( void* context, setting_id_t setting ) {
		auto& chat = *static_cast< Chat* >( context );
		if( setting == chat.m_line_setting && chat.m_feed_count > 0 )
			chat.m_feed_dirty = true;
	}

	// the feed's clock, in seconds; read only when a line comes or
	// something shows.
	double Chat::now( ) const {
		if( m_sources.m_clock )
			return m_sources.m_clock( m_sources.m_context );

		return Qpc::milliseconds( Qpc::now( ) ) / 1000.0;
	}

	double Chat::line_seconds( ) const {
		if( !m_sources.m_config || m_line_setting == invalid_setting )
			return default_line_seconds;

		return static_cast< double >( m_sources.m_config->integer( m_line_setting ) );
	}

	void Chat::frame( ) {
		if( !m_installed )
			return;

		const bool enabled = !m_sources.m_hud || m_sources.m_hud( m_sources.m_context );
		if( m_open ) {
			bool                       close_now{ };
			bool                       copy_now{ };
			bool                       paste_now{ };
			bool                       put_clipboard{ };
			std::vector< std::string > pending;
			std::string                clipboard;
			{
				const std::lock_guard lock{ m_mutex };
				close_now       = m_close || !enabled;
				copy_now        = m_copy;
				paste_now       = m_paste;
				put_clipboard   = m_put_clipboard;
				m_close         = false;
				m_copy          = false;
				m_paste         = false;
				m_put_clipboard = false;
				pending.swap( m_pending );
				clipboard.swap( m_clipboard );
			}
			if( put_clipboard )
				os::copy_text( clipboard.c_str( ) );
			if( copy_now )
				copy_history( );
			if( paste_now )
				paste( );
			for( const std::string& line : pending ) {
				m_sources.m_run( m_sources.m_context, line.c_str( ) );
				if( m_sent.size( ) == sent_kept )
					m_sent.erase( m_sent.begin( ) );
				m_sent.push_back( line );
			}
			if( close_now )
				close( );
		}
		// the HUD off, the feed lets its lines go; the game's own chat has the next.
		if( !enabled ) {
			m_feed_count    = 0;
			m_feed_flushing = false;
			m_feed_last     = m_history.size( ) ? m_history.newest( ).m_sequence : 0;
			m_feed_dirty    = true;
		}

		update_feed( now( ) );
		if( m_open )
			build_box( );
	}

	// the feed's rows: the lines that came since it last started over, each
	// faded once it has stayed its time or feed_shown newer lines came. faded rows keep
	// their place (the feed grows up from its bottom, so they sit above
	// the shown ones) until every row has faded; then the rows go and the
	// feed starts over. the work runs only when a line comes or a row is due
	// to fade, never on the frames between.
	void Chat::update_feed( double time ) {
		if( !m_feed_dirty && time < m_next_change )
			return;

		m_feed_dirty         = false;
		const double seconds = line_seconds( );
		for( ;; ) {
			// new lines join while there is room; a full feed fades every row
			// and starts over (rare: feed_capacity lines in one line's time).
			if( !m_feed_flushing ) {
				for( std::size_t index = 0; index < m_history.size( ); ++index ) {
					const line_t& line = m_history.at( index );
					if( line.m_sequence <= m_feed_last )
						continue;
					if( m_feed_count == feed_capacity ) {
						m_feed_flushing = true;
						m_flush_time    = time;
						break;
					}
					m_feed_last = line.m_sequence;
					make_row( line, console::OutputSelection{ }, m_feed_rows[ m_feed_count++ ] );
				}
			}

			double next{ time + 3600.0 };
			double last_fade{ };
			bool   any_shown{ };
			for( std::size_t index = 0; index < m_feed_count; ++index ) {
				row_t&        row  = m_feed_rows[ index ];
				const line_t* line = m_history.find( row.m_line );
				double        fade = line ? line->m_time + seconds : time;
				if( index + feed_shown < m_feed_count ) {
					const line_t* newer = m_history.find( m_feed_rows[ index + feed_shown ].m_line );
					if( newer && newer->m_time < fade )
						fade = newer->m_time;
				}
				if( m_feed_flushing && m_flush_time < fade )
					fade = m_flush_time;
				row.m_faded = time >= fade;
				if( !row.m_faded && fade < next )
					next = fade;
				any_shown = any_shown || !row.m_faded;
				if( fade > last_fade )
					last_fade = fade;
			}

			// every row faded: they go once the last fade is over.
			if( m_feed_count > 0 && !any_shown ) {
				if( time < last_fade + fade_seconds )
					next = last_fade + fade_seconds;
				else {
					m_feed_count    = 0;
					m_feed_flushing = false;
					// lines that waited for a full feed come in now.
					if( m_history.size( ) && m_history.newest( ).m_sequence > m_feed_last )
						continue;
				}
			}
			m_next_change = next;
			break;
		}

		const bool shown = m_feed_count > 0 && !m_open;
		if( shown != m_feed_shown ) {
			m_feed_shown = shown;
			m_sources.m_ui->set_hud_element_visible( feed_element, shown );
		}
		m_sources.m_ui->dirty( m_model, "feed" );
	}

	// the box's lines: the newest box_rows (scrolled up by m_scroll), oldest
	// first, with what is selected of them, and the line being typed.
	void Chat::build_box( ) {
		const std::lock_guard lock{ m_mutex };
		const std::uint64_t   newest = m_history.size( ) ? m_history.newest( ).m_sequence : 0;
		if( m_built_revision == m_state_revision && m_built_newest == newest )
			return;

		m_built_revision            = m_state_revision;
		m_built_newest              = newest;
		const std::size_t size      = m_history.size( );
		const std::size_t max_lines = size > box_rows ? size - box_rows : 0;
		if( m_scroll > max_lines )
			m_scroll = max_lines;
		const std::size_t end   = size - m_scroll;
		const std::size_t start = end > box_rows ? end - box_rows : 0;
		m_history_count         = end - start;
		m_row_line_count        = m_history_count;
		for( std::size_t index = 0; index < m_history_count; ++index ) {
			const line_t& line = m_history.at( start + index );
			make_row( line, m_selection, m_history_rows[ index ] );
			m_row_lines[ index ] = line.m_sequence;
		}
		console::view_field( m_input, m_input_view );
		m_team_view   = m_team;
		m_focus_input = !m_history_focus;
		m_scrolled    = m_scroll > 0;
		m_sources.m_ui->dirty_all( m_model );
	}
}
