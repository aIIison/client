#include "console.h"

#include "files.h"
#include "screen_input.h"
#include "settings/settings_keys.h"
#include "shell.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace p2sr::console {
	namespace {
		// RmlUi's key identifiers the console reads beyond ui_key's.
		constexpr std::int32_t key_backspace{ 69 };
		constexpr std::int32_t key_l{ ui_key::a + ( 'l' - 'a' ) };
		constexpr std::int32_t key_insert{ 98 };

		// mouse buttons, as RmlUi numbers them.
		constexpr std::int32_t left_button{ 0 };
		constexpr std::int32_t right_button{ 1 };

		// the console's height setting's bounds, in percent of the screen:
		// wide, as the limits it shows within are in dp (console_height_pixels).
		constexpr std::int32_t min_height{ 5 };
		constexpr std::int32_t max_height{ 100 };

		// lines a wheel notch moves.
		constexpr float wheel_lines{ 3.0f };

		// the Console settings that set a game variable, in
		// Console::m_engine_settings' order: the game's notify area at the
		// top left.
		struct engine_setting_t {
			setting_info_t m_info;
			const char*    m_variable;
			// added to a non-zero value: the game shows `contimes` minus two
			// lines, so 4 lines needs `contimes 6`.
			std::int32_t m_offset;
		};
		constexpr engine_setting_t engine_settings[]{
		    { { Console::notify_lines_setting, "client", "Console", "Lines at the top left",
		        "How many recent console lines show at the top left of the screen; 0 shows none.",
		        setting_type_t::integer, Console::default_notify_lines, 0.0, Console::max_notify_lines, nullptr },
		      "contimes",
		      2 },
		    { { Console::notify_time_setting, "client", "Console", "Seconds at the top left",
		        "How long a console line stays at the top left of the screen, in seconds.", setting_type_t::integer,
		        Console::default_notify_time, 1.0, Console::max_notify_time, nullptr },
		      "con_notifytime",
		      0 },
		};

		// the binds that open the stock console.
		bool console_binding( const char* binding ) noexcept {
			return binding &&
			       ( equal_without_case( binding, "toggleconsole" ) || equal_without_case( binding, "showconsole" ) );
		}

		// the part of the help a suggestion shows: its first line.
		void first_line( char* out, std::size_t capacity, const std::string& help ) {
			const std::size_t end = help.find( '\n' );
			copy_text( out, capacity, help.data( ), end == std::string::npos ? help.size( ) : end );
		}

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

	setting_info_t details_setting_info( ) noexcept {
		return { "console_details",
		         "client",
		         "Console",
		         "Show client details",
		         "Shows the client's status lines and traces in the console. Errors, features that turn off and the "
		         "answers to commands always show.",
		         setting_type_t::toggle,
		         0.0,
		         0.0,
		         1.0,
		         nullptr };
	}

	Console::~Console( ) {
		remove( );
	}

	bool Console::install( const console_sources_t& sources ) {
		if( !sources.m_ui || !sources.m_events || !sources.m_run )
			return false;

		remove( );
		m_sources = sources;
		if( m_sources.m_config ) {
			Config& config   = *m_sources.m_config;
			m_height_setting = config.find( height_setting );
			if( m_height_setting == invalid_setting ) {
				setting_info_t height{ };
				height.m_name    = height_setting;
				height.m_owner   = "client";
				height.m_section = "Console";
				height.m_label   = "Console height";
				height.m_description =
				    "How far down the screen the console reaches, in percent; the game stays in view below it. "
				    "Dragging the console's bottom edge sets it too, and a double click there puts it back.";
				height.m_type    = setting_type_t::integer;
				height.m_default = default_height;
				height.m_minimum = min_height;
				height.m_maximum = max_height;
				m_height_setting = config.add( height );
			}

			// the game's defaults: 8 lines for 8 seconds.
			static_assert( std::size( engine_settings ) == engine_setting_count );
			for( std::size_t index = 0; index < engine_setting_count; ++index ) {
				const setting_id_t found   = config.find( engine_settings[ index ].m_info.m_name );
				m_engine_settings[ index ] = found != invalid_setting ? found
				                                                      : config.add( engine_settings[ index ].m_info );
			}
			m_filter_setting = config.find( filter_setting );
			if( m_filter_setting == invalid_setting )
				m_filter_setting =
				    config.add( { filter_setting, "client", "Console", "Filter",
				                  "The console shows only the lines that contain this text, ignoring case; empty shows "
				                  "every line. The console's Filter box changes it too.",
				                  setting_type_t::text, 0.0, 0.0, 0.0, nullptr } );
			if( m_filter_setting != invalid_setting ) {
				const std::lock_guard lock{ m_mutex };
				m_filter.set( config.text( m_filter_setting ) );
			}
			m_listening_config = config.add_listener( &on_setting, this );
			m_engine_pending   = ( 1u << engine_setting_count ) - 1;
		}
		m_start_pending = true;
		m_height_pending.store( true, std::memory_order_release );

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const ui_field_t row_fields[]{
		    { "before", ui_value_t::text, offsetof( row_t, m_before ), sizeof( row_t::m_before ) },
		    { "marked", ui_value_t::text, offsetof( row_t, m_marked ), sizeof( row_t::m_marked ) },
		    { "after", ui_value_t::text, offsetof( row_t, m_after ), sizeof( row_t::m_after ) },
		    { "color", ui_value_t::text, offsetof( row_t, m_color ), sizeof( row_t::m_color ) },
		    { "kind", ui_value_t::integer, offsetof( row_t, m_kind ), 0 },
		};
		const ui_field_t suggestion_fields[]{
		    { "name", ui_value_t::text, offsetof( suggestion_t, m_name ), sizeof( suggestion_t::m_name ) },
		    { "value", ui_value_t::text, offsetof( suggestion_t, m_value ), sizeof( suggestion_t::m_value ) },
		    { "help", ui_value_t::text, offsetof( suggestion_t, m_help ), sizeof( suggestion_t::m_help ) },
		    { "variable", ui_value_t::toggle, offsetof( suggestion_t, m_variable ), 0 },
		    { "selected", ui_value_t::toggle, offsetof( suggestion_t, m_selected ), 0 },
		};
		const auto bind_field = [ & ]( const char* prefix, field_view_t& view ) {
			const std::string name{ prefix };
			return ui.bind_text( m_model, ( name + "_before" ).c_str( ), view.m_before, sizeof( view.m_before ) ) &&
			       ui.bind_text( m_model, ( name + "_marked" ).c_str( ), view.m_marked, sizeof( view.m_marked ) ) &&
			       ui.bind_text( m_model, ( name + "_after" ).c_str( ), view.m_after, sizeof( view.m_after ) ) &&
			       ui.bind_toggle( m_model, ( name + "_caret_first" ).c_str( ), &view.m_caret_first );
		};
		bool bound =
		    bind_field( "input", m_input_view ) && bind_field( "filter", m_filter_view ) &&
		    ui.bind_integer( m_model, "focus", &m_focus ) && ui.bind_toggle( m_model, "filtering", &m_filtering ) &&
		    ui.bind_toggle( m_model, "scrolled", &m_scrolled ) && ui.bind_decimal( m_model, "height", &m_height ) &&
		    ui.bind_toggle( m_model, "resizing", &m_resizing_shown ) &&
		    ui.bind_toggle( m_model, "menu", &m_menu_shown ) && ui.bind_integer( m_model, "menu_left", &m_menu_left ) &&
		    ui.bind_integer( m_model, "menu_top", &m_menu_top ) &&
		    ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) &&
		    ui.bind_list( m_model, "rows", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_rows.get( ),
		                  sizeof( row_t ), &m_row_count ) &&
		    ui.bind_list( m_model, "suggestions", suggestion_fields,
		                  sizeof( suggestion_fields ) / sizeof( suggestion_fields[ 0 ] ), m_suggestions,
		                  sizeof( suggestion_t ), &m_suggestion_count );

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
				static_cast< Console* >( context )->key( key, control != 0, shift != 0 );
		} );
		event( "text", []( void* context, const char* const* arguments, std::size_t count ) {
			if( count > 0 )
				static_cast< Console* >( context )->text( arguments[ 0 ] );
		} );
		event( "scroll", []( void* context, const char* const* arguments, std::size_t count ) {
			if( count > 0 && arguments[ 0 ] )
				static_cast< Console* >( context )->scroll( std::strtof( arguments[ 0 ], nullptr ) * wheel_lines );
		} );
		// a press on the input line or the filter: the left button puts the
		// caret under the mouse (Shift selects to it) and starts a drag; the
		// right one pastes. arguments: field, text offset, button, shift.
		event( "field_press", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t field{ };
			std::int32_t button{ };
			std::int32_t shift{ };
			std::size_t  offset{ LineEditor::capacity };
			if( !argument_number( arguments, count, field ) || !argument_number( arguments, count, button, 2 ) )
				return;
			argument_size( arguments, count, offset, 1 );
			argument_number( arguments, count, shift, 3 );
			auto&                 console = *static_cast< Console* >( context );
			const std::lock_guard lock{ console.m_mutex };
			console.m_field        = field == 1 ? field_t::filter : field_t::input;
			console.m_output_focus = false;
			console.m_menu         = false;
			if( button == right_button )
				console.m_paste = true;
			else if( button == left_button ) {
				console.editor( ).place( offset, shift != 0 );
				console.m_drag = console.m_field == field_t::filter ? drag_t::filter : drag_t::input;
			}
			++console.m_state_revision;
		} );
		// the mouse moving over a field during a drag that started in it.
		event( "field_drag", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t field{ };
			std::size_t  offset{ };
			if( !argument_number( arguments, count, field ) || !argument_size( arguments, count, offset, 1 ) )
				return;
			auto&                 console = *static_cast< Console* >( context );
			const std::lock_guard lock{ console.m_mutex };
			if( console.m_drag != ( field == 1 ? drag_t::filter : drag_t::input ) )
				return;
			console.editor( ).place( offset, true );
			++console.m_state_revision;
		} );
		// a press on a shown line: the left button starts a selection there
		// (Shift extends the one there is); the right one opens the menu at
		// the mouse. arguments: row, text offset, button, shift, x, y.
		event( "output_press", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t  row{ };
			std::size_t  offset{ };
			std::int32_t button{ };
			std::int32_t shift{ };
			if( !argument_size( arguments, count, row, 0 ) || !argument_number( arguments, count, button, 2 ) )
				return;
			argument_size( arguments, count, offset, 1 );
			argument_number( arguments, count, shift, 3 );
			auto&                 console = *static_cast< Console* >( context );
			const std::lock_guard lock{ console.m_mutex };
			console.m_output_focus = true;
			console.m_menu         = button == right_button;
			if( button == right_button ) {
				argument_number( arguments, count, console.m_menu_x, 4 );
				argument_number( arguments, count, console.m_menu_y, 5 );
			} else if( button == left_button ) {
				console.press_output( row, offset, shift != 0 );
				console.m_drag = drag_t::output;
			}
			++console.m_state_revision;
		} );
		event( "output_drag", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t   row{ };
			std::size_t   offset{ };
			std::uint64_t line{ };
			if( !argument_size( arguments, count, row, 0 ) || !argument_size( arguments, count, offset, 1 ) )
				return;
			auto&                 console = *static_cast< Console* >( context );
			const std::lock_guard lock{ console.m_mutex };
			if( console.m_drag != drag_t::output || !console.row_line( row, line ) )
				return;
			console.m_selection.extend( { line, offset } );
			++console.m_state_revision;
		} );
		// the left button let go anywhere: the drag ends.
		event( "release", []( void* context, const char* const*, std::size_t ) {
			auto& console = *static_cast< Console* >( context );
			{
				const std::lock_guard lock{ console.m_mutex };
				console.m_drag = drag_t::none;
			}
			console.resize_release( );
		} );
		// the bottom edge's handle: a left press starts sizing the
		// console; the mouse moving anywhere on the screen sizes it; a double
		// click puts the default height back. arguments: the mouse's y, the
		// screen's height and dp ratio (ui_screen_size), the button.
		event( "resize_press", []( void* context, const char* const* arguments, std::size_t count ) {
			float        y{ }, screen{ }, dp{ };
			std::int32_t button{ };
			if( argument_decimal( arguments, count, y ) && argument_decimal( arguments, count, screen, 1 ) &&
			    argument_decimal( arguments, count, dp, 2 ) && argument_number( arguments, count, button, 3 ) &&
			    button == left_button )
				static_cast< Console* >( context )->resize_press( y, screen, dp );
		} );
		event( "resize_move", []( void* context, const char* const* arguments, std::size_t count ) {
			float y{ };
			if( argument_decimal( arguments, count, y ) )
				static_cast< Console* >( context )->resize_move( y );
		} );
		event( "resize_reset", []( void* context, const char* const*, std::size_t ) {
			static_cast< Console* >( context )->resize_reset( );
		} );
		event( "complete", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			auto&        console = *static_cast< Console* >( context );
			if( !argument_number( arguments, count, index ) || index < 0 ||
			    static_cast< std::size_t >( index ) >= console.m_suggestion_count )
				return;
			const std::string name{ console.m_suggestions[ index ].m_name };
			console.set_input( ( name + ' ' ).c_str( ) );
		} );
		event( "action", []( void* context, const char* const* arguments, std::size_t count ) {
			auto&                 console = *static_cast< Console* >( context );
			const std::lock_guard lock{ console.m_mutex };
			const char*           action = count > 0 ? arguments[ 0 ] : "";
			console.m_menu               = false;
			if( std::strcmp( action, "copy" ) == 0 )
				console.m_copy = true;
			else if( std::strcmp( action, "select_all" ) == 0 ) {
				console.m_selection.select_all( );
				console.m_output_focus = true;
			} else if( std::strcmp( action, "paste" ) == 0 )
				console.m_paste = true;
			else if( std::strcmp( action, "clear" ) == 0 )
				console.m_clear = true;
			else if( std::strcmp( action, "close" ) == 0 )
				console.m_close = true;
			else if( std::strcmp( action, "newest" ) == 0 )
				console.m_scroll = 0;
			++console.m_state_revision;
		} );

		bound = bound && ui.add_screen( screen_id, document ) &&
		        m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		if( !bound ) {
			remove( );
			return false;
		}

		load_history( );
		m_installed = true;
		return true;
	}

	void Console::remove( ) {
		close( );
		store_filter( );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_config && m_listening_config )
			m_sources.m_config->remove_listener( &on_setting, this );
		m_listening_config = false;
		if( m_installed )
			save_history( );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model     = invalid_model;
		m_open      = false;
		m_paused    = false;
		m_installed = false;
		m_key_to_game.store( false, std::memory_order_relaxed );
		m_have_log.store( false, std::memory_order_relaxed );
		m_sources = { };
	}

	bool Console::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) || !m_sources.m_log ||
		    !m_sources.m_log( m_sources.m_context ) )
			return false;
		if( m_open )
			return true;

		Ui& ui = *m_sources.m_ui;
		if( !ui.available( ) || !( ui.open( screen_id ) || ui.showing( screen_id ) ) )
			return false;

		m_open   = true;
		m_paused = m_sources.m_pause && m_sources.m_pause( m_sources.m_context );
		m_key_to_game.store( false, std::memory_order_relaxed );
		refresh_keys( );
		refresh_commands( );
		{
			const std::lock_guard lock{ m_mutex };
			m_field        = field_t::input;
			m_scroll       = 0;
			m_output_focus = false;
			m_drag         = drag_t::none;
			m_resizing     = false;
			m_menu         = false;
			++m_state_revision;
		}
		m_rows_stale = true;
		frame( );
		return true;
	}

	void Console::close( ) {
		if( !m_open )
			return;

		m_open = false;
		if( m_sources.m_ui )
			m_sources.m_ui->close( screen_id );
		if( m_paused && m_sources.m_resume )
			m_sources.m_resume( m_sources.m_context );
		m_paused = false;
		save_history( );
		store_filter( );
		// the next open lists what the game has registered by then.
		m_completions.clear( );
	}

	void Console::close_for_game( ) {
		m_paused = false;
		close( );
	}

	bool Console::console_key( std::int32_t code ) const noexcept {
		if( code <= 0 || code >= 128 )
			return false;
		return ( m_keys[ code / 64 ].load( std::memory_order_relaxed ) >> ( code % 64 ) ) & 1u;
	}

	bool Console::on_shortcut( void* context, std::int32_t ui_key, bool down ) {
		auto& console = *static_cast< Console* >( context );
		if( !console.m_enabled.load( std::memory_order_relaxed ) ||
		    !console.m_have_log.load( std::memory_order_relaxed ) ||
		    !console.console_key( settings::key_from_ui( ui_key ) ) )
			return false;

		// a held key's repeats don't toggle it again. a press the game's
		// bind opens it from goes to the game; its release always does.
		if( down && !console.m_key_held.exchange( true, std::memory_order_relaxed ) ) {
			console.m_swallow_text.store( true, std::memory_order_relaxed );
			if( console.m_key_to_game.load( std::memory_order_relaxed ) )
				return false;
			console.m_toggle.store( true, std::memory_order_release );
		}
		if( !down )
			console.m_key_held.store( false, std::memory_order_relaxed );
		return true;
	}

	// ---- the screen's input ---------------------------------------------------------

	void Console::input_changed( ) {
		m_history.reset( );
		m_cycling  = false;
		m_selected = -1;
		++m_state_revision;
	}

	void Console::key( std::int32_t key, bool control, bool shift ) {
		const std::lock_guard lock{ m_mutex };
		m_swallow_text.store( false, std::memory_order_relaxed );
		LineEditor& field = editor( );
		const bool  menu  = m_menu;
		m_menu            = false;
		if( control ) {
			// Ctrl+A and Ctrl+C act on the output after a press in it, on the
			// field otherwise; Ctrl+C with no selection in the field copies
			// the output, as it did before fields could select.
			if( key == ui_key::a && m_output_focus )
				m_selection.select_all( );
			else if( key == ui_key::a )
				field.select_all( );
			else if( key == ui_key::c && !m_output_focus && field.selected( ) )
				copy_field( false );
			else if( key == ui_key::c )
				m_copy = true;
			else if( key == ui_key::x )
				copy_field( true );
			else if( key == key_l )
				m_clear = true;
			else if( key == ui_key::v )
				m_paste = true;
			else if( key == ui_key::f )
				m_field = field_t::filter;
			// by words, as the chat box does.
			else if( key == ui_key::left )
				field.word_left( shift );
			else if( key == ui_key::right )
				field.word_right( shift );
			++m_state_revision;
			return;
		}

		if( shift && key == key_insert ) {
			m_paste = true;
			++m_state_revision;
			return;
		}

		// Escape closes the menu first.
		if( menu && key == ui_key::escape ) {
			++m_state_revision;
			return;
		}

		// the keys that edit go to the fields again, as typing does.
		if( key != ui_key::page_up && key != ui_key::page_down )
			m_output_focus = false;

		switch( key ) {
		case ui_key::enter:
		case ui_key::numpad_enter:
			if( m_field == field_t::filter ) {
				m_field = field_t::input;
				break;
			}
			// a blank line runs nothing, as in the stock console.
			if( !trim( m_input.text( ) ).empty( ) ) {
				m_pending.emplace_back( m_input.text( ) );
				m_history.add( m_input.text( ) );
				m_history_dirty = true;
			}
			m_input.clear( );
			m_draft.clear( );
			m_scroll = 0;
			input_changed( );
			break;
		case ui_key::escape:
			if( m_field == field_t::filter ) {
				// a first Escape empties the filter, a second goes back to the line.
				if( m_filter.length( ) > 0 )
					m_filter.clear( );
				else
					m_field = field_t::input;
				m_scroll = 0;
			} else if( m_cycling ) {
				m_input.set( m_cycle_prefix.c_str( ) );
				input_changed( );
			} else
				m_close = true;
			break;
		case ui_key::tab:
			if( m_field == field_t::input )
				cycle( shift );
			break;
		// with suggestions shown the arrows walk them, as Tab does (Up the
		// one before); otherwise they browse the history.
		case ui_key::up:
			if( m_field == field_t::input ) {
				if( suggesting( ) )
					cycle( true );
				else
					browse( true );
			}
			break;
		case ui_key::down:
			if( m_field == field_t::input ) {
				if( suggesting( ) )
					cycle( false );
				else
					browse( false );
			}
			break;
		case ui_key::page_up:
			scroll_by( static_cast< std::ptrdiff_t >( page_lines ) );
			break;
		case ui_key::page_down:
			scroll_by( -static_cast< std::ptrdiff_t >( page_lines ) );
			break;
		case ui_key::left:
			field.left( shift );
			break;
		case ui_key::right:
			field.right( shift );
			break;
		case ui_key::home:
			field.home( shift );
			break;
		case ui_key::end:
			field.end( shift );
			break;
		case key_backspace:
			if( field.backspace( ) && m_field == field_t::input )
				input_changed( );
			break;
		case ui_key::del:
			if( field.erase( ) && m_field == field_t::input )
				input_changed( );
			break;
		default:
			return;
		}
		++m_state_revision;
	}

	void Console::text( const char* text ) {
		if( !text || !text[ 0 ] )
			return;

		// the console key's own character, typed as it opened or closed the console.
		if( m_swallow_text.exchange( false, std::memory_order_relaxed ) &&
		    ( std::strcmp( text, "`" ) == 0 || std::strcmp( text, "~" ) == 0 ) )
			return;

		insert( text );
	}

	// typed or pasted text goes in at the field's caret.
	void Console::insert( const char* text ) {
		const std::lock_guard lock{ m_mutex };
		m_output_focus = false;
		if( !editor( ).insert( text ) )
			return;
		if( m_field == field_t::input )
			input_changed( );
		else {
			m_scroll = 0;
			++m_state_revision;
		}
	}

	void Console::scroll( float lines ) {
		const std::lock_guard lock{ m_mutex };
		// the wheel's delta is positive towards the user: down, to newer lines.
		scroll_by( static_cast< std::ptrdiff_t >( -lines ) );
	}

	void Console::scroll_by( std::ptrdiff_t lines ) {
		if( lines < 0 && static_cast< std::size_t >( -lines ) >= m_scroll )
			m_scroll = 0;
		else
			m_scroll += static_cast< std::size_t >( lines );
		++m_state_revision;
	}

	void Console::set_input( const char* text ) {
		const std::lock_guard lock{ m_mutex };
		m_input.set( text );
		m_field = field_t::input;
		input_changed( );
	}

	void Console::set_filter( const char* text ) {
		const std::lock_guard lock{ m_mutex };
		m_filter.set( text );
		m_scroll = 0;
		++m_state_revision;
	}

	void Console::submit( ) {
		key( ui_key::enter, false, false );
	}

	// ---- selections -----------------------------------------------------------------

	bool Console::row_line( std::size_t row, std::uint64_t& line ) const noexcept {
		if( row >= m_row_line_count )
			return false;

		line = m_row_lines[ row ];
		return true;
	}

	void Console::press_output( std::size_t row, std::size_t offset, bool extend ) {
		std::uint64_t line{ };
		if( !row_line( row, line ) )
			return;

		if( extend )
			m_selection.extend( { line, offset } );
		else
			m_selection.start( { line, offset } );
	}

	// Ctrl+C and Ctrl+X in a field: its selection goes on the clipboard at
	// the next frame, the game thread's; a cut takes it out now.
	void Console::copy_field( bool cut ) {
		LineEditor& field = editor( );
		if( !field.selected( ) )
			return;

		m_clipboard     = field.selection( );
		m_put_clipboard = true;
		if( cut && field.erase_selection( ) && m_field == field_t::input )
			input_changed( );
	}

	void Console::select_output( std::size_t from_row, std::size_t from_offset, std::size_t to_row,
	                             std::size_t to_offset ) {
		const std::lock_guard lock{ m_mutex };
		std::uint64_t         line{ };
		press_output( from_row, from_offset, false );
		if( row_line( to_row, line ) )
			m_selection.extend( { line, to_offset } );
		m_output_focus = true;
		++m_state_revision;
	}

	void Console::select_input( std::size_t from, std::size_t to ) {
		const std::lock_guard lock{ m_mutex };
		m_field        = field_t::input;
		m_output_focus = false;
		m_input.place( from, false );
		m_input.place( to, true );
		++m_state_revision;
	}

	std::string Console::input( ) const {
		const std::lock_guard lock{ m_mutex };
		return m_input.text( );
	}

	bool Console::input_selection( std::size_t& start, std::size_t& end ) const {
		const std::lock_guard lock{ m_mutex };
		start = m_input.selection_start( );
		end   = m_input.selection_end( );
		return m_input.selected( );
	}

	// Tab: the next suggestion (Shift+Tab the one before) goes into the line;
	// the list stays the one for what was typed until something else is.
	// every match, not only the ones the list shows: the list scrolls
	// with the choice. after a command's name and a space, Tab goes through
	// the lines the game's own completion offers (map names for map, say)
	// once the frame has them; until then it does nothing, so a value typed
	// after a name is never replaced by the bare name.
	void Console::cycle( bool back ) {
		if( !m_cycling ) {
			m_cycle_prefix = m_input.text( );
			m_cycling      = true;
			m_selected     = -1;
			m_first_shown  = 0;
		}

		const char*       prefix    = m_cycle_prefix.c_str( );
		const bool        arguments = typing_arguments( prefix );
		const std::size_t total     = arguments ? ( argument_list( prefix ) ? m_arguments.size( ) : 0 )
		                                        : m_completions.total( prefix );
		if( total == 0 ) {
			m_cycling = false;
			return;
		}

		m_selected    = cycle_index( m_selected, total, back );
		m_first_shown = shown_first( m_first_shown, m_selected, suggestion_capacity );
		if( arguments ) {
			m_input.set( m_arguments[ static_cast< std::size_t >( m_selected ) ].m_name.c_str( ) );
		} else {
			const command_entry_t* match[ 1 ]{ };
			if( m_completions.match( prefix, match, 1, static_cast< std::size_t >( m_selected ) ) == 0 ) {
				m_cycling = false;
				return;
			}
			m_input.set( ( match[ 0 ]->m_name + ' ' ).c_str( ) );
		}
		m_history.reset( );
		++m_state_revision;
	}

	bool Console::argument_list( const char* typed ) const {
		return m_arguments_known && !m_arguments.empty( ) && m_arguments_for == typed;
	}

	// whether the suggestion list is up: something typed matches a command,
	// and the line isn't one browsed from the history.
	bool Console::suggesting( ) const {
		if( m_history.browsing( ) )
			return false;

		const char* typed = m_cycling ? m_cycle_prefix.c_str( ) : m_input.text( );
		if( argument_list( typed ) )
			return true;

		const command_entry_t* match[ 1 ]{ };
		return m_completions.match( typed, match, 1 ) > 0;
	}

	// Up and Down: the history, the line typed so far kept as a draft.
	void Console::browse( bool older ) {
		if( !m_history.browsing( ) )
			m_draft = m_input.text( );

		const char* line = older ? m_history.older( ) : m_history.newer( );
		if( line )
			m_input.set( line );
		else if( !older )
			m_input.set( m_draft.c_str( ) );
		else
			return;

		m_cycling  = false;
		m_selected = -1;
		++m_state_revision;
	}

	// ---- the frame ------------------------------------------------------------------

	void Console::on_frame( void* context, const frame_event_t& ) {
		static_cast< Console* >( context )->frame( );
	}

	void Console::frame( ) {
		if( !m_installed )
			return;

		ConsoleLog* log = m_sources.m_log ? m_sources.m_log( m_sources.m_context ) : nullptr;
		m_have_log.store( log != nullptr, std::memory_order_relaxed );
		// the binds change rarely; a few seconds late is fine.
		if( m_frames++ % binding_interval_frames == 0 )
			refresh_keys( );

		const bool enabled = m_enabled.load( std::memory_order_relaxed );
		if( ( m_start_pending || m_engine_pending ) && enabled )
			apply_engine_settings( );
		// the height while open; while closed only when the edge's drag or
		// the setting changed it, or it was never read.
		if( m_open || m_height_pending.exchange( false, std::memory_order_acquire ) )
			refresh_height( );
		if( m_toggle.exchange( false, std::memory_order_acquire ) ) {
			if( m_open )
				close( );
			else
				open( );
		}
		if( !m_open ) {
			m_key_to_game.store( enabled && log && m_sources.m_key_to_game &&
			                         m_sources.m_key_to_game( m_sources.m_context ),
			                     std::memory_order_relaxed );
			return;
		}

		bool                       close_now{ };
		bool                       copy_now{ };
		bool                       paste_now{ };
		bool                       clear_now{ };
		std::vector< std::string > pending;
		std::string                clipboard;
		bool                       put_clipboard{ };
		{
			const std::lock_guard lock{ m_mutex };
			close_now     = m_close || !enabled || !log;
			copy_now      = m_copy;
			paste_now     = m_paste;
			clear_now     = m_clear;
			put_clipboard = m_put_clipboard;
			m_close = m_copy = m_paste = m_clear = m_put_clipboard = false;
			pending.swap( m_pending );
			clipboard.swap( m_clipboard );
		}
		if( close_now ) {
			close( );
			return;
		}

		// the engine's clear empties its own panel; the console's view follows it.
		for( const std::string& line : pending ) {
			if( equal_without_case( trim( line ), "clear" ) )
				clear_now = true;
			m_sources.m_run( m_sources.m_context, line.c_str( ) );
		}
		if( clear_now ) {
			log->clear( );
			const std::lock_guard lock{ m_mutex };
			m_selection.clear( );
		}
		if( copy_now )
			copy_output( *log );
		if( put_clipboard )
			os::copy_text( clipboard.c_str( ) );
		if( paste_now )
			paste( );
		refresh_arguments( );

		const std::uint64_t revision = log->revision( );
		std::uint32_t       state{ };
		{
			const std::lock_guard lock{ m_mutex };
			state = m_state_revision;
		}
		if( state == m_built_revision && revision == m_built_log && !m_rows_stale )
			return;

		if( state != m_built_revision ) {
			store_filter( );
			build_fields( );
		}
		build_rows( *log );
		m_built_revision = state;
		m_built_log      = revision;
		m_rows_stale     = false;
		publish( );
	}

	// the height: the bottom edge's drag, saved when it ends, and the
	// setting, read live (the Settings screen may change it while the
	// console is open).
	void Console::refresh_height( ) {
		bool  save{ };
		bool  reset{ };
		bool  resizing{ };
		float live{ };
		{
			const std::lock_guard lock{ m_mutex };
			save          = m_height_save;
			reset         = m_height_reset;
			resizing      = m_resizing;
			live          = m_live_height;
			m_height_save = m_height_reset = false;
		}

		Config* config = m_height_setting != invalid_setting ? m_sources.m_config : nullptr;
		if( config ) {
			if( reset )
				config->set_integer( m_height_setting, default_height );
			else if( save )
				config->set_integer( m_height_setting, static_cast< std::int32_t >( std::lround( live ) ) );
			const std::int32_t stored = config->integer( m_height_setting );
			// the drag's own height stays shown, not the whole percent saved.
			if( save && !reset )
				m_height_stored = stored;
			if( stored != m_height_stored ) {
				m_height_stored = stored;
				if( !resizing ) {
					live = static_cast< float >( stored );
					const std::lock_guard lock{ m_mutex };
					m_live_height = live;
				}
			}
		}

		if( live == m_height && resizing == m_resizing_shown )
			return;

		m_height         = live;
		m_resizing_shown = resizing;
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->dirty( m_model, "height" );
			m_sources.m_ui->dirty( m_model, "resizing" );
		}
	}

	void Console::resize_press( float y, float screen, float dp ) {
		if( !( screen > 0.0f ) || !( dp > 0.0f ) )
			return;

		const std::lock_guard lock{ m_mutex };
		// the edge where it shows, held where the mouse took it.
		const float edge = console_height_pixels( m_live_height, screen, dp );
		m_resizing       = true;
		m_resize_screen  = screen;
		m_resize_dp      = dp;
		m_resize_grab    = y - edge;
		m_live_height    = console_height_percent( edge, screen, dp );
		m_drag           = drag_t::none;
		m_menu           = false;
		++m_state_revision;
	}

	void Console::resize_move( float y ) {
		const std::lock_guard lock{ m_mutex };
		if( !m_resizing )
			return;

		m_live_height = console_height_percent( y - m_resize_grab, m_resize_screen, m_resize_dp );
		m_height_pending.store( true, std::memory_order_release );
	}

	void Console::resize_release( ) {
		const std::lock_guard lock{ m_mutex };
		if( !m_resizing )
			return;

		m_resizing    = false;
		m_height_save = true;
		m_height_pending.store( true, std::memory_order_release );
	}

	void Console::resize_reset( ) {
		const std::lock_guard lock{ m_mutex };
		m_resizing     = false;
		m_live_height  = static_cast< float >( default_height );
		m_height_reset = true;
		m_height_pending.store( true, std::memory_order_release );
	}

	void Console::refresh_keys( ) {
		std::uint64_t keys[ 2 ]{ };
		const auto    add = [ & ]( std::int32_t code ) {
            if( code > 0 && code < 128 )
                keys[ code / 64 ] |= 1ull << ( code % 64 );
		};
		if( m_sources.m_binding ) {
			for( std::int32_t code = 1; code <= settings::key_last; ++code ) {
				if( console_binding( m_sources.m_binding( m_sources.m_context, code ) ) )
					add( code );
			}
		}

		m_keys[ 0 ].store( keys[ 0 ], std::memory_order_relaxed );
		m_keys[ 1 ].store( keys[ 1 ], std::memory_order_relaxed );
	}

	void Console::refresh_commands( ) {
		m_completions.clear( );
		if( m_sources.m_commands ) {
			m_sources.m_commands(
			    m_sources.m_context,
			    []( void* context, const char* name, const char* help, int flags ) {
				    static_cast< Completions* >( context )->add( name, help, flags );
			    },
			    &m_completions );
		}
		m_completions.finish( );
	}

	// the game's completion of what's typed after a command's name, asked
	// only when that text changes: the game's function may look through its
	// files. what Tab cycles from is what's asked while it cycles.
	void Console::refresh_arguments( ) {
		std::string wanted;
		{
			const std::lock_guard lock{ m_mutex };
			const char*           typed = m_cycling ? m_cycle_prefix.c_str( ) : m_input.text( );
			if( !typing_arguments( typed ) ) {
				if( m_arguments_known ) {
					m_arguments.clear( );
					m_arguments_for.clear( );
					m_arguments_known = false;
					++m_state_revision;
				}
				return;
			}
			if( m_arguments_known && m_arguments_for == typed )
				return;
			wanted = typed;
		}

		std::vector< command_entry_t > found;
		if( m_sources.m_arguments ) {
			m_sources.m_arguments(
			    m_sources.m_context, wanted.c_str( ),
			    []( void* context, const char* line ) {
				    static_cast< std::vector< command_entry_t >* >( context )->push_back( { line, std::string{} } );
			    },
			    &found );
		}

		const std::lock_guard lock{ m_mutex };
		m_arguments.swap( found );
		m_arguments_for   = wanted;
		m_arguments_known = true;
		++m_state_revision;
	}

	// the start lines at the first frame, and each game variable as its
	// setting says, at the first frame and whenever the setting changes.
	void Console::apply_engine_settings( ) {
		const auto run = m_sources.m_apply ? m_sources.m_apply : m_sources.m_run;
		if( m_start_pending ) {
			m_start_pending = false;
			for( const char* line : start_lines )
				run( m_sources.m_context, line );
		}

		const std::uint32_t pending = m_engine_pending;
		m_engine_pending            = 0;
		if( !m_sources.m_config )
			return;

		const Config& config = *m_sources.m_config;
		for( std::size_t index = 0; index < engine_setting_count; ++index ) {
			const setting_id_t setting = m_engine_settings[ index ];
			if( !( pending & ( 1u << index ) ) || setting == invalid_setting )
				continue;

			char               line[ 48 ];
			const std::int32_t value = config.integer( setting );
			std::snprintf( line, sizeof( line ), "%s %d", engine_settings[ index ].m_variable,
			               static_cast< int >( value > 0 ? value + engine_settings[ index ].m_offset : value ) );
			run( m_sources.m_context, line );
		}
	}

	// the filter box's text into its setting when they differ; game thread.
	void Console::store_filter( ) {
		if( !m_sources.m_config || m_filter_setting == invalid_setting )
			return;

		char text[ LineEditor::capacity ];
		{
			const std::lock_guard lock{ m_mutex };
			if( std::strcmp( m_filter.text( ), m_sources.m_config->text( m_filter_setting ) ) == 0 )
				return;
			copy_text( text, m_filter.text( ) );
		}
		m_sources.m_config->set_text( m_filter_setting, text );
	}

	std::string Console::filter( ) const {
		const std::lock_guard lock{ m_mutex };
		return m_filter.text( );
	}

	void Console::on_setting( void* context, setting_id_t setting ) {
		auto& console = *static_cast< Console* >( context );
		// the Settings row: the box shows its text.
		if( setting == console.m_filter_setting && console.m_sources.m_config ) {
			const char*           text = console.m_sources.m_config->text( setting );
			const std::lock_guard lock{ console.m_mutex };
			if( std::strcmp( console.m_filter.text( ), text ) != 0 ) {
				console.m_filter.set( text );
				console.m_scroll = 0;
				++console.m_state_revision;
			}
		}
		for( std::size_t index = 0; index < engine_setting_count; ++index ) {
			if( setting == console.m_engine_settings[ index ] )
				console.m_engine_pending |= 1u << index;
		}
		if( setting == console.m_height_setting )
			console.m_height_pending.store( true, std::memory_order_release );
	}

	// what the screen shows besides the output: the suggestions, the fields
	// and the menu.
	void Console::build_fields( ) {
		const std::lock_guard  lock{ m_mutex };
		const char*            typed = m_cycling ? m_cycle_prefix.c_str( ) : m_input.text( );
		const std::size_t      first = m_cycling ? m_first_shown : 0;
		const command_entry_t* matches[ suggestion_capacity ]{ };
		std::size_t            count{ };
		const bool             arguments = argument_list( typed );
		if( arguments ) {
			// the game's lines for the command's arguments: whole lines, no value or help.
			for( std::size_t index = first; index < m_arguments.size( ) && count < suggestion_capacity; ++index )
				matches[ count++ ] = &m_arguments[ index ];
		} else {
			count = m_completions.match( typed, matches, suggestion_capacity, first );
		}
		for( std::size_t index = 0; index < count; ++index ) {
			suggestion_t&          suggestion = m_suggestions[ index ];
			const command_entry_t& entry      = *matches[ index ];
			const char*            value      = !arguments && m_sources.m_value
			                                        ? m_sources.m_value( m_sources.m_context, entry.m_name.c_str( ) )
			                                        : nullptr;
			copy_text( suggestion.m_name, entry.m_name );
			copy_text( suggestion.m_value, value ? value : "" );
			first_line( suggestion.m_help, sizeof( suggestion.m_help ), entry.m_help );
			suggestion.m_variable = value != nullptr;
			suggestion.m_selected = static_cast< std::int32_t >( first + index ) == m_selected;
		}
		m_suggestion_count = count;

		view_field( m_input, m_input_view );
		view_field( m_filter, m_filter_view );
		m_focus      = static_cast< std::int32_t >( m_field );
		m_filtering  = m_filter.length( ) > 0 || m_field == field_t::filter;
		m_menu_shown = m_menu;
		m_menu_left  = m_menu_x;
		m_menu_top   = m_menu_y;
	}

	void Console::build_rows( ConsoleLog& log ) {
		std::string     filter;
		std::size_t     scroll{ };
		OutputSelection selection;
		{
			const std::lock_guard lock{ m_mutex };
			filter    = m_filter.text( );
			scroll    = m_scroll;
			selection = m_selection;
		}

		const view_request_t request{ filter.c_str( ), scroll, m_anchor, m_anchored, page_lines };
		const view_result_t  view = build_view( log, request, m_rows.get( ), row_capacity );
		mark_rows( m_rows.get( ), view.m_rows, selection );
		m_row_count = view.m_rows;
		m_anchor    = view.m_newest;
		m_anchored  = view.m_any;
		m_scrolled  = view.m_scroll > 0;
		{
			const std::lock_guard lock{ m_mutex };
			// the scroll the view kept: on the same lines, or clamped at the top.
			if( m_scroll == scroll )
				m_scroll = view.m_scroll;
			// what a press on a row names, for the UI's events.
			for( std::size_t row = 0; row < view.m_rows; ++row )
				m_row_lines[ row ] = m_rows[ row ].m_line;
			m_row_line_count = view.m_rows;
		}

		if( filter.empty( ) )
			std::snprintf( m_status, sizeof( m_status ), "%zu lines", view.m_matching );
		else
			std::snprintf( m_status, sizeof( m_status ), "%zu of %zu lines match", view.m_matching, log.count( ) );
	}

	// the selection, or every shown line when nothing is selected.
	void Console::copy_output( ConsoleLog& log ) {
		std::string     filter;
		OutputSelection selection;
		{
			const std::lock_guard lock{ m_mutex };
			filter    = m_filter.text( );
			selection = m_selection;
		}
		if( selection.empty( ) )
			selection.select_all( );

		std::size_t       lines{ };
		const std::string text   = selection_text( log, filter.c_str( ), selection, lines );
		const bool        copied = os::copy_text( text.c_str( ) );
		if( m_sources.m_ui ) {
			char message[ 64 ];
			std::snprintf( message, sizeof( message ),
			               copied ? "Copied %zu lines" : "The clipboard couldn't be reached", lines );
			m_sources.m_ui->toast( message, copied ? toast_t::success : toast_t::error );
		}
	}

	// the clipboard is read here, on the game thread, as the OS layer asks.
	void Console::paste( ) {
		std::string clipboard;
		if( !os::paste_text( clipboard ) )
			return;

		insert( paste_line( clipboard.c_str( ) ).c_str( ) );
	}

	void Console::load_history( ) {
		std::string text;
		if( !m_sources.m_history_path.empty( ) && read_file( m_sources.m_history_path, text ) ) {
			const std::lock_guard lock{ m_mutex };
			m_history.load( text );
		}
	}

	void Console::save_history( ) {
		std::string text;
		{
			const std::lock_guard lock{ m_mutex };
			if( !m_history_dirty || m_sources.m_history_path.empty( ) )
				return;
			text            = m_history.save( );
			m_history_dirty = false;
		}
		write_file( m_sources.m_history_path, text );
	}

	void Console::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}
}
