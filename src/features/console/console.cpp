#include "console.h"

#include "files.h"
#include "find_or_add.h"
#include "screen_input.h"
#include "settings/keyboard.h"
#include "settings/settings_keys.h"
#include "shell.h"
#include "text.h"
#include "ui_backend.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

// the client's console: opening and closing it, and the frame that runs what was typed.
namespace p2sr::console {
	namespace {
		// the console height setting's bounds, in percent of the screen; what shows is kept within limits
		// in dp too (console_height_pixels).
		constexpr std::int32_t min_height{ 5 };
		constexpr std::int32_t max_height{ 100 };

		// the game's own variable a Console setting sets, in Console::m_engine_settings' order.
		struct engine_variable_t {
			const char*  m_name;
			std::int32_t m_offset;  // added to a non-zero value
		};

		// the game shows `contimes` minus two lines, so 4 lines needs `contimes 6`.
		constexpr engine_variable_t engine_variables[]{ { "contimes", 2 }, { "con_notifytime", 0 } };

		setting_info_t client_setting( const char* name, const char* label, const char* description,
		                               setting_type_t type ) noexcept {
			setting_info_t info{ };
			info.m_name        = name;
			info.m_owner       = "client";
			info.m_section     = "Console";
			info.m_label       = label;
			info.m_description = description;
			info.m_type        = type;
			return info;
		}

		// a whole number and its bounds.
		setting_info_t number_setting( const char* name, const char* label, const char* description,
		                               std::int32_t preset, std::int32_t minimum, std::int32_t maximum ) noexcept {
			setting_info_t info = client_setting( name, label, description, setting_type_t::integer );
			info.m_default      = preset;
			info.m_minimum      = minimum;
			info.m_maximum      = maximum;
			return info;
		}

		// what the game's visits hand over: its commands, and its completions of a command's arguments.
		void add_command( void* completions, const char* name, const char* help, int flags ) {
			static_cast< Completions* >( completions )->add( name, help, flags );
		}

		void add_argument( void* found, const char* line ) {
			static_cast< std::vector< command_entry_t >* >( found )->push_back( { line, std::string{} } );
		}

		// the binds that open the stock console.
		bool console_binding( const char* binding ) noexcept {
			if( !binding )
				return false;

			return equal_without_case( binding, "toggleconsole" ) || equal_without_case( binding, "showconsole" );
		}

		const ui_field_t row_fields[]{
		    { "before", ui_value_t::text, offsetof( row_t, m_before ), sizeof( row_t::m_before ) },
		    { "marked", ui_value_t::text, offsetof( row_t, m_marked ), sizeof( row_t::m_marked ) },
		    { "after", ui_value_t::text, offsetof( row_t, m_after ), sizeof( row_t::m_after ) },
		    { "times", ui_value_t::text, offsetof( row_t, m_times ), sizeof( row_t::m_times ) },
		    { "fold", ui_value_t::text, offsetof( row_t, m_button ), sizeof( row_t::m_button ) },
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

		// a field's text around its selection, and its caret, as name_before and so on.
		void bind_field( model_binder_t& bind, const char* prefix, field_view_t& view ) {
			const std::string name{ prefix };
			bind.value( ( name + "_before" ).c_str( ), view.m_before );
			bind.value( ( name + "_marked" ).c_str( ), view.m_marked );
			bind.value( ( name + "_after" ).c_str( ), view.m_after );
			bind.value( ( name + "_caret_first" ).c_str( ), view.m_caret_first );
		}
	}

	setting_info_t details_setting_info( ) noexcept {
		setting_info_t info = client_setting( "console_details", "Client details",
		                                      "Shows the client's own status lines too.", setting_type_t::toggle );
		info.m_maximum      = 1.0;

		return info;
	}

	Console::Console( )
	    : Feature{ "console", "show the client's own console instead of the game's: its output with a filter, a command "
	                          "history and completion" } {
		goes_in( stage_t::menus );
		frontend( );
	}

	Console::~Console( ) {
		remove( );
	}

	bool Console::install( const console_sources_t& sources ) {
		if( !sources.m_ui || !sources.m_events || !sources.m_run )
			return false;

		remove( );
		m_sources = sources;
		if( m_sources.m_config )
			add_settings( *m_sources.m_config );

		// the first frame sends the game its start lines and reads the height.
		m_start_pending = true;
		m_height_pending.store( true, std::memory_order_release );

		// the screen.
		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const bool shown = bind_model( ) && ui.add_screen( screen_id, document );
		if( !shown ||
		    !m_sources.m_events->add_listener< frame_event_t >( member_callback< &Console::on_frame >, this ) ) {
			remove( );
			return false;
		}

		load_history( );
		m_installed = true;

		return true;
	}

	void Console::add_settings( Config& config ) {
		const setting_info_t height = number_setting( height_setting, "Console height",
		                                              "How far down the screen it reaches.", default_height, min_height,
		                                              max_height );
		m_height_setting            = find_or_add( config, height );

		// the game's notify area at the top left, by its defaults 8 lines for 8 seconds.
		static_assert( std::size( engine_variables ) == engine_setting_count );
		const setting_info_t notify_lines = number_setting( notify_lines_setting, "Lines at the top left",
		                                                    "How many recent lines show while you play.",
		                                                    default_notify_lines, 0, max_notify_lines );
		const setting_info_t notify_time  = number_setting( notify_time_setting, "Seconds they stay", "",
		                                                    default_notify_time, 1, max_notify_time );
		m_engine_settings[ 0 ]            = find_or_add( config, notify_lines );
		m_engine_settings[ 1 ]            = find_or_add( config, notify_time );

		// the filter, which the box starts with.
		const setting_info_t filter = client_setting( filter_setting, "Filter", "Shows only the lines with this text.",
		                                              setting_type_t::text );
		m_filter_setting            = find_or_add( config, filter );
		if( m_filter_setting != invalid_setting ) {
			const std::lock_guard lock{ m_mutex };
			m_filter.set( config.text( m_filter_setting ) );
		}

		// every game variable is sent once.
		m_listening_config = config.add_listener( member_callback< &Console::on_setting >, this );
		m_engine_pending   = ( 1u << engine_setting_count ) - 1;
	}

	bool Console::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model, this };

		// the input line and the filter.
		bind_field( bind, "input", m_input_view );
		bind_field( bind, "filter", m_filter_view );
		bind.value( "focus", m_focus );
		bind.value( "filtering", m_filtering );
		bind.value( "scrolled", m_scrolled );

		// the bar, and the right click's menu.
		bind.value( "height", m_height );
		bind.value( "resizing", m_resizing_shown );
		bind.value( "over_loading", m_over_loading );
		bind.value( "menu", m_menu_shown );
		bind.value( "menu_left", m_menu_left );
		bind.value( "menu_top", m_menu_top );

		// the output.
		bind.value( "status", m_status );
		bind.list( "rows", row_fields, m_rows.get( ), m_row_count );
		bind.list( "suggestions", suggestion_fields, m_suggestions, m_suggestion_count );
		bind_events( bind );

		return bind.m_bound;
	}

	void Console::bind_events( model_binder_t& bind ) {
		// the keys.
		bind.event< &Console::key >( "key" );
		bind.event< &Console::text >( "text" );
		bind.event< &Console::wheel >( "scroll" );

		// the mouse on the fields and the output.
		bind.event< &Console::press_field >( "field_press" );
		bind.event< &Console::drag_field >( "field_drag" );
		bind.event< &Console::press_row >( "output_press" );
		bind.event< &Console::drag_row >( "output_drag" );
		bind.event< &Console::fold >( "fold" );
		bind.event< &Console::release >( "release" );

		// the bottom edge's handle: a press on it, the mouse moving anywhere, a double click. arguments:
		// the mouse's y, the screen's height and dp ratio (ui_screen_size), the button.
		bind.event< &Console::edge_press >( "resize_press" );
		bind.event< &Console::resize_move >( "resize_move" );
		bind.event< &Console::resize_reset >( "resize_reset" );

		// a suggestion clicked, and the buttons.
		bind.event< &Console::complete >( "complete" );
		bind.event< &Console::action >( "action" );
	}

	void Console::remove( ) {
		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_shortcut_listener( nullptr, nullptr );

		close( );
		store_filter( );

		// its listeners.
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_config && m_listening_config )
			m_sources.m_config->remove_listener( member_callback< &Console::on_setting >, this );

		m_listening_config = false;
		if( m_installed )
			save_history( );

		// its screen and model.
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		// as before install, for the next one.
		m_model     = invalid_model;
		m_open      = false;
		m_paused    = false;
		m_installed = false;
		m_key_to_game.store( false, std::memory_order_relaxed );
		m_have_log.store( false, std::memory_order_relaxed );
		m_sources = { };
	}

	bool Console::open( ) {
		if( !m_installed || !on( ) )
			return false;

		if( !m_sources.m_log || !m_sources.m_log( m_sources.m_context ) )
			return false;

		if( m_open )
			return true;

		// show it.
		Ui& ui = *m_sources.m_ui;
		if( !ui.available( ) )
			return false;

		if( !ui.open( screen_id ) && !ui.showing( screen_id ) )
			return false;

		m_over_loading = loading( );

		// the game stops under it.
		m_open   = true;
		m_paused = m_sources.m_pause && m_sources.m_pause( m_sources.m_context );
		m_key_to_game.store( false, std::memory_order_relaxed );

		// what the game and the player's filters have now.
		if( m_sources.m_read_filters )
			m_sources.m_read_filters( m_sources.m_context );

		refresh_keys( );
		refresh_commands( );

		// it starts at the newest line, ready to type.
		{
			const std::lock_guard lock{ m_mutex };
			m_field          = field_t::input;
			m_shown.m_scroll = 0;
			m_output_focus   = false;
			m_drag           = drag_t::none;
			m_resizing       = false;
			m_menu           = false;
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

		// keep what was typed.
		save_history( );
		store_filter( );

		// the next open lists what the game has registered by then.
		m_completions.clear( );
	}

	// the console key.
	void Console::toggle( ) {
		const bool seen = m_open && ( m_over_loading || !loading( ) );
		close( );

		// one that a load covers comes in front of it.
		if( !seen )
			open( );
	}

	bool Console::loading( ) const {
		return m_sources.m_loading && m_sources.m_loading( m_sources.m_context );
	}

	void Console::close_for_game( ) {
		m_paused = false;
		close( );
	}

	// whether an engine key code is bound to the console.
	bool Console::console_key( std::int32_t code ) const noexcept {
		if( code <= 0 || code >= 128 )
			return false;

		return ( m_keys[ code / 64 ].load( std::memory_order_relaxed ) >> ( code % 64 ) ) & 1u;
	}

	bool Console::on_shortcut( std::int32_t ui_key, bool down ) {
		// a layout without a ` key as the game counts them opens it with the one the UI calls so, or with what the
		// game takes that for.
		const std::int32_t named     = settings::key_from_ui( ui_key );
		const bool         backquote = named == sdk::KEY_BACKQUOTE && console_key( named );

		return shortcut( backquote ? named : settings::typed_key( named ), down );
	}

	// the window thread. true keeps the key from the game.
	bool Console::shortcut( std::int32_t code, bool down ) {
		if( !on( ) || !m_have_log.load( std::memory_order_relaxed ) )
			return false;

		if( !console_key( code ) )
			return false;

		// the release always goes to the console.
		if( !down ) {
			m_key_held.store( false, std::memory_order_relaxed );
			return true;
		}

		// a held key's repeats don't toggle it again.
		if( m_key_held.exchange( true, std::memory_order_relaxed ) )
			return true;

		// a press the game's own bind opens it from goes to the game.
		m_swallow_text.store( true, std::memory_order_relaxed );
		if( m_key_to_game.load( std::memory_order_relaxed ) )
			return false;

		m_toggle.store( true, std::memory_order_release );
		return true;
	}

	// -- the frame --

	void Console::on_frame( const frame_event_t& ) {
		frame( );
	}

	// once per frame.
	void Console::frame( ) {
		if( !m_installed )
			return;

		// is there output to show?
		ConsoleLog* log = m_sources.m_log ? m_sources.m_log( m_sources.m_context ) : nullptr;
		m_have_log.store( log != nullptr, std::memory_order_relaxed );

		// the binds change rarely; a few seconds late is fine.
		if( m_frames++ % binding_interval_frames == 0 )
			refresh_keys( );

		// what the game takes from the settings.
		const bool enabled = on( );
		if( ( m_start_pending || m_engine_pending ) && enabled )
			apply_engine_settings( );

		// the height while open; while closed only when the edge's drag or the setting changed it.
		if( m_open || m_height_pending.exchange( false, std::memory_order_acquire ) )
			refresh_height( );

		// the console key.
		if( m_toggle.exchange( false, std::memory_order_acquire ) )
			toggle( );

		if( !m_open ) {
			const bool to_game = m_sources.m_key_to_game && enabled && log;
			m_key_to_game.store( to_game && m_sources.m_key_to_game( m_sources.m_context ), std::memory_order_relaxed );
			return;
		}

		// what was typed and pressed since the last frame.
		requests_t now;
		take_requests( now );
		if( now.m_close || !enabled || !log ) {
			close( );
			return;
		}

		run_requests( now, *log );
		refresh_arguments( );

		show_changes( *log );
	}

	// builds again only what changed since the last frame.
	void Console::show_changes( ConsoleLog& log ) {
		const std::uint64_t revision = log.revision( );
		std::uint32_t       state{ };
		{
			const std::lock_guard lock{ m_mutex };
			state = m_state_revision;
		}

		const bool typed = state != m_built_revision;
		if( !typed && revision == m_built_log && !m_rows_stale )
			return;

		if( typed ) {
			store_filter( );
			build_fields( );
		}

		build_rows( log );

		m_built_revision = state;
		m_built_log      = revision;
		m_rows_stale     = false;
		publish( );
	}

	void Console::take_requests( requests_t& now ) {
		const std::lock_guard lock{ m_mutex };
		now.m_close         = m_close;
		now.m_copy          = m_copy;
		now.m_paste         = m_paste;
		now.m_clear         = m_clear;
		now.m_put_clipboard = m_put_clipboard;

		// they are taken once.
		m_close         = false;
		m_copy          = false;
		m_paste         = false;
		m_clear         = false;
		m_put_clipboard = false;
		now.m_pending.swap( m_pending );
		now.m_clipboard.swap( m_clipboard );
	}

	void Console::run_requests( requests_t& now, ConsoleLog& log ) {
		// the engine's clear empties its own panel; the console's view follows it.
		for( const std::string& line : now.m_pending ) {
			if( equal_without_case( trim( line ), "clear" ) )
				now.m_clear = true;

			m_sources.m_run( m_sources.m_context, line.c_str( ) );
		}

		if( now.m_clear ) {
			log.clear( );
			const std::lock_guard lock{ m_mutex };
			m_shown.m_selection.clear( );
			m_toggled.clear( );
		}

		// the clipboard.
		if( now.m_copy )
			copy_output( log );
		if( now.m_put_clipboard )
			os::copy_text( now.m_clipboard.c_str( ) );
		if( now.m_paste )
			paste( );
	}

	// which keys toggle the console.
	void Console::refresh_keys( ) {
		std::uint64_t keys[ 2 ]{ };
		if( m_sources.m_binding ) {
			for( std::int32_t code = 1; code <= settings::key_last; ++code ) {
				if( console_binding( m_sources.m_binding( m_sources.m_context, code ) ) && code < 128 )
					keys[ code / 64 ] |= 1ull << ( code % 64 );
			}
		}

		// the shortcut reads them on the window thread.
		m_keys[ 0 ].store( keys[ 0 ], std::memory_order_relaxed );
		m_keys[ 1 ].store( keys[ 1 ], std::memory_order_relaxed );
	}

	// the names Tab completes.
	void Console::refresh_commands( ) {
		m_completions.clear( );
		if( m_sources.m_commands )
			m_sources.m_commands( m_sources.m_context, &add_command, &m_completions );

		m_completions.finish( );
	}

	// the completions of what's typed after a command's name, asked only when that text changes: the game's function
	// may look through its files.
	void Console::refresh_arguments( ) {
		// what is typed now?
		std::string wanted;
		{
			const std::lock_guard lock{ m_mutex };
			const char*           typed = typed_line( );

			// known already.
			if( m_arguments_known && m_arguments_for == typed )
				return;

			// no arguments: forget the ones there were.
			if( completing( typed ).m_kind == completes_t::command ) {
				forget_arguments( );
				return;
			}

			wanted = typed;
		}

		// ask the game, without the lock.
		std::vector< command_entry_t > found;
		find_arguments( wanted.c_str( ), found );

		const std::lock_guard lock{ m_mutex };
		m_arguments.swap( found );
		m_arguments_for   = wanted;
		m_arguments_known = true;
		++m_state_revision;
	}

	void Console::find_arguments( const char* typed, std::vector< command_entry_t >& found ) const {
		const completing_t part = completing( typed );
		const char*        text = typed + part.m_start;
		if( part.m_kind != completes_t::arguments ) {
			find_keys( text, part.m_kind == completes_t::bound_key, found );
			return;
		}

		// the command's own list wins over the console's.
		const auto own = m_sources.m_arguments;
		if( !own || !own( m_sources.m_context, text, &add_argument, &found ) ) {
			const variables_t variables{ &m_completions, m_sources.m_value, m_sources.m_default, m_sources.m_context };
			list_arguments( text, part.m_bind, variables, found );

			return;
		}

		if( !m_sources.m_argument_note )
			return;

		for( command_entry_t& line : found ) {
			const char* note = m_sources.m_argument_note( m_sources.m_context, line.m_name.c_str( ) );
			line.m_help      = note ? note : "";
		}
	}

	// the keys that match what is typed, each with what it does now.
	void Console::find_keys( const char* typed, bool bound_only, std::vector< command_entry_t >& found ) const {
		Completions keys;

		for( std::int32_t code = 1; code <= settings::key_last; ++code ) {
			const char* name  = settings::engine_key_name( code );
			const char* bound = m_sources.m_binding ? m_sources.m_binding( m_sources.m_context, code ) : nullptr;
			const bool  works = bound && bound[ 0 ];

			if( works || !bound_only )
				keys.add( name, works ? bound : "nothing", 0 );
		}

		keys.finish( );

		// a key may be typed in quotes.
		const char*            wanted = typed[ 0 ] == '"' ? typed + 1 : typed;
		const command_entry_t* matches[ settings::key_last ]{ };
		const std::size_t      count = keys.match( wanted, matches, std::size( matches ) );

		for( std::size_t index = 0; index < count; ++index )
			found.push_back( *matches[ index ] );
	}

	void Console::forget_arguments( ) {
		if( !m_arguments_known )
			return;

		m_arguments.clear( );
		m_arguments_for.clear( );
		m_arguments_known = false;
		++m_state_revision;
	}

	// the start lines at the first frame, and each game variable as its setting says, then whenever the
	// setting changes.
	void Console::apply_engine_settings( ) {
		const auto run = m_sources.m_apply ? m_sources.m_apply : m_sources.m_run;
		if( m_start_pending ) {
			m_start_pending = false;
			for( const char* line : start_lines )
				run( m_sources.m_context, line );
		}

		// which variables are due?
		const std::uint32_t pending = m_engine_pending;
		m_engine_pending            = 0;
		if( !m_sources.m_config )
			return;

		const Config& config = *m_sources.m_config;
		for( std::size_t index = 0; index < engine_setting_count; ++index ) {
			const setting_id_t setting = m_engine_settings[ index ];
			if( !( pending & ( 1u << index ) ) || setting == invalid_setting )
				continue;

			const engine_variable_t& variable = engine_variables[ index ];
			const std::int32_t       value    = config.integer( setting );
			const std::int32_t       sent     = value > 0 ? value + variable.m_offset : value;

			char line[ 48 ];
			std::snprintf( line, sizeof( line ), "%s %d", variable.m_name, static_cast< int >( sent ) );
			run( m_sources.m_context, line );
		}
	}

	// the filter box's text into its setting when they differ; game thread.
	void Console::store_filter( ) {
		if( !m_sources.m_config || m_filter_setting == invalid_setting )
			return;

		// did it change?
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

	void Console::on_setting( setting_id_t setting ) {
		// the Settings row: the box shows its text.
		if( setting == m_filter_setting && m_sources.m_config )
			show_filter( m_sources.m_config->text( setting ) );

		for( std::size_t index = 0; index < engine_setting_count; ++index ) {
			if( setting == m_engine_settings[ index ] )
				m_engine_pending |= 1u << index;
		}

		if( setting == m_height_setting )
			m_height_pending.store( true, std::memory_order_release );
	}

	void Console::show_filter( const char* text ) {
		const std::lock_guard lock{ m_mutex };
		if( std::strcmp( m_filter.text( ), text ) == 0 )
			return;

		m_filter.set( text );
		m_shown.m_scroll = 0;
		++m_state_revision;
	}

	// the selection, or every shown line when nothing is selected.
	void Console::copy_output( ConsoleLog& log ) {
		// what is selected now.
		std::string     filter;
		OutputSelection selection;
		{
			const std::lock_guard lock{ m_mutex };
			filter    = m_filter.text( );
			selection = m_shown.m_selection;
		}

		if( selection.empty( ) )
			selection.select_all( );

		// put it on the clipboard, and say so.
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

	// the clipboard is read on the game thread, as the OS layer asks.
	void Console::paste( ) {
		std::string clipboard;
		if( !os::paste_text( clipboard ) )
			return;

		const std::string line = paste_line( clipboard.c_str( ) );
		insert( line.c_str( ) );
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
