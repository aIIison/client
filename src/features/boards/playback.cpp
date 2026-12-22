#include "playback.h"

#include "demos/demo_start.h"
#include "demos/demos.h"
#include "hud/hud.h"
#include "screen_input.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace p2sr::boards {
	namespace {
		const ui_field_t segment_fields[]{
		    { "index", ui_value_t::integer, offsetof( PlaybackControls::segment_t, m_index ), 0 },
		    { "played", ui_value_t::toggle, offsetof( PlaybackControls::segment_t, m_played ), 0 },
		};

		const ui_field_t row_fields[]{
		    { "demo", ui_value_t::integer, offsetof( list_row_t, m_demo ), 0 },
		    { "map", ui_value_t::toggle, offsetof( list_row_t, m_map ), 0 },
		    { "current", ui_value_t::toggle, offsetof( list_row_t, m_current ), 0 },
		    { "name", ui_value_t::text, offsetof( list_row_t, m_name ), sizeof( list_row_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( list_row_t, m_time ), sizeof( list_row_t::m_time ) },
		};

		// hides the notices while the demo UI is hidden.
		constexpr const char* clean_style_id = "playback_clean";
		constexpr const char* clean_style    = "screens/playback/clean.rcss";

		// a seek has arrived this close to its tick.
		constexpr std::int32_t seek_near_ticks{ 30 };

		// a demo switched to plays this far before it seeks: a seek on its first
		// ticks lands a few off (docs/re/demo_playback.md, "Switching sides").
		constexpr std::int32_t switch_settle_ticks{ 10 };
	}

	void format_seek_command( std::int32_t ticks, bool relative, bool pause, char* buffer, std::size_t size ) noexcept {
		std::snprintf( buffer, size, "demo_gototick %d %d %d", static_cast< int >( ticks ), relative ? 1 : 0,
		               pause ? 1 : 0 );
	}

	void format_speed_command( std::int32_t speed, char* buffer, std::size_t size ) noexcept {
		const std::int32_t index = speed < 0 ? 0 : speed >= speed_count ? speed_count - 1 : speed;
		std::snprintf( buffer, size, "demo_timescale %g", static_cast< double >( playback_speeds[ index ] ) );
	}

	void format_speed( std::int32_t speed, char* buffer, std::size_t size ) noexcept {
		const std::int32_t index = speed < 0 ? 0 : speed >= speed_count ? speed_count - 1 : speed;
		std::snprintf( buffer, size, "%g\xC3\x97", static_cast< double >( playback_speeds[ index ] ) );
	}

	std::int32_t playback_position( std::int32_t tick, std::int32_t base, std::int32_t total ) noexcept {
		const std::int32_t position = tick - base;
		if( position < 0 )
			return 0;

		return total > 0 && position > total ? total : position;
	}

	std::size_t list_rows( const list_demo_t* demos, std::size_t count, std::size_t current, list_row_t* rows,
	                       std::size_t capacity ) noexcept {
		std::size_t written = 0;
		for( std::size_t first = 0; first < count && written < capacity; ) {
			std::size_t  last  = first;
			std::int32_t split = demos[ first ].m_split;
			while( last + 1 < count && std::strcmp( demos[ last + 1 ].m_map, demos[ first ].m_map ) == 0 ) {
				++last;
				if( demos[ last ].m_split != no_time )
					split = demos[ last ].m_split;
			}
			const bool  several = last > first;
			list_row_t& map     = rows[ written++ ];
			map                 = { static_cast< std::int32_t >( first ), true, !several && first == current, { }, {} };
			copy_text( map.m_name, demos[ first ].m_map );
			if( split != no_time )
				timer::format_time( split, map.m_time, sizeof( map.m_time ) );
			for( std::size_t demo = first; several && demo <= last && written < capacity; ++demo ) {
				list_row_t& row = rows[ written++ ];
				row             = { static_cast< std::int32_t >( demo ), false, demo == current, { }, {} };
				std::snprintf( row.m_name, sizeof( row.m_name ), "Demo %zu", demo - first + 1 );
				timer::format_time( demos[ demo ].m_ticks, row.m_time, sizeof( row.m_time ) );
			}
			first = last + 1;
		}
		return written;
	}

	PlaybackControls::~PlaybackControls( ) {
		remove( );
	}

	bool PlaybackControls::install( const sources_t& sources ) {
		if( !sources.m_ui || !sources.m_events )
			return false;

		remove( );
		m_sources = sources;
		for( std::size_t index = 0; index < m_segments.size( ); ++index )
			m_segments[ index ] = { static_cast< std::int32_t >( index ), false };

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		bool bound =
		    text( "title", m_title, sizeof( m_title ) ) && text( "elapsed", m_elapsed, sizeof( m_elapsed ) ) &&
		    text( "length", m_length, sizeof( m_length ) ) && text( "speed", m_speed_text, sizeof( m_speed_text ) ) &&
		    text( "side", m_side, sizeof( m_side ) ) && text( "side_note", m_side_note, sizeof( m_side_note ) ) &&
		    ui.bind_toggle( m_model, "paused", &m_paused ) && ui.bind_toggle( m_model, "clean", &m_clean ) &&
		    ui.bind_toggle( m_model, "bar_hidden", &m_bar_hidden ) && ui.bind_toggle( m_model, "asking", &m_asking ) &&
		    ui.bind_toggle( m_model, "has_length", &m_has_length ) &&
		    ui.bind_list( m_model, "segments", segment_fields, sizeof( segment_fields ) / sizeof( segment_fields[ 0 ] ),
		                  m_segments.data( ), sizeof( segment_t ), &m_segment_count ) &&
		    ui.bind_toggle( m_model, "has_list", &m_has_list ) &&
		    ui.bind_toggle( m_model, "has_previous", &m_has_previous ) &&
		    ui.bind_toggle( m_model, "has_next", &m_has_next ) &&
		    ui.bind_toggle( m_model, "maps_shown", &m_maps_shown ) &&
		    ui.bind_list( m_model, "rows", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_rows.data( ),
		                  sizeof( list_row_t ), &m_row_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "pause", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->toggle_pause( );
		} );
		event( "seek", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t step{ };
			if( argument_number( arguments, count, step ) )
				static_cast< PlaybackControls* >( context )->seek( step * seek_step_ticks );
		} );
		event( "seek_to", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t segment{ };
			if( argument_number( arguments, count, segment ) )
				static_cast< PlaybackControls* >( context )->seek_segment( segment );
		} );
		event( "step", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->step( );
		} );
		event( "restart", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->restart( );
		} );
		event( "speed", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        controls = static_cast< PlaybackControls* >( context );
			std::int32_t step{ };
			if( argument_number( arguments, count, step ) )
				controls->set_speed( controls->m_speed + ( step < 0 ? -1 : 1 ) );
		} );
		event( "side", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->switch_side( );
		} );
		event( "previous", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->previous_demo( );
		} );
		event( "next", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->next_demo( );
		} );
		event( "play_demo", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t demo{ };
			if( argument_number( arguments, count, demo ) )
				static_cast< PlaybackControls* >( context )->play_demo( demo );
		} );
		event( "maps", []( void* context, const char* const*, std::size_t ) {
			auto* controls = static_cast< PlaybackControls* >( context );
			controls->show_maps( !controls->m_maps_shown );
		} );
		event( "hide", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->set_clean( true );
		} );
		event( "hide_bar", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->set_bar_hidden( true );
		} );
		event( "stop", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->stop( );
		} );
		event( "ask_leave", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->ask_leave( );
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			static_cast< PlaybackControls* >( context )->cancel_leave( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< PlaybackControls* >( context )->key( key );
		} );

		// the controls follow the game's own playback state, whoever started
		// the demo: one comparison per frame while none plays.
		bound = bound && ui.add_screen( screen_id, document ) &&
		        m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		m_installed = bound;

		return bound;
	}

	void PlaybackControls::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_showing )
			hide( );
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );
		m_model     = invalid_model;
		m_installed = false;
		m_sources   = { };
	}

	void PlaybackControls::set_demo( const char* path, const char* title ) {
		m_next_total = path ? demos::playback_ticks( path ) : 0;
		copy_text( m_next_title, title && title[ 0 ] ? title : "" );
		m_next_path = path ? path : "";
	}

	void PlaybackControls::switch_demo( const char* path, const char* title, std::int32_t tick ) {
		set_demo( path, title );
		take_demo( );
		m_switch_tick    = playback_position( tick, 0, m_total );
		m_switch_loading = false;
		seeking( m_switch_tick );
	}

	bool PlaybackControls::switch_side( ) {
		return !m_asking && m_side[ 0 ] && m_switch_tick < 0 && m_sources.m_switch_side &&
		       m_sources.m_switch_side( m_sources.m_context, m_path.c_str( ) );
	}

	bool PlaybackControls::set_clean( bool clean ) {
		if( !m_showing || m_asking || clean == m_clean )
			return false;

		m_clean = clean;
		if( m_sources.m_hud )
			m_sources.m_hud->set_away( clean );
		if( clean )
			m_sources.m_ui->add_stylesheet( clean_style_id, clean_style );
		else
			m_sources.m_ui->remove_stylesheet( clean_style_id );
		bar_changed( );
		return true;
	}

	bool PlaybackControls::set_bar_hidden( bool hidden ) {
		if( !m_showing || m_asking || hidden == m_bar_hidden )
			return false;

		m_bar_hidden = hidden;
		bar_changed( );
		return true;
	}

	// the bar went or came back: nothing is left in its place, and
	// the HUD's bottom elements are lifted clear of it only while it shows.
	void PlaybackControls::bar_changed( ) {
		if( m_sources.m_hud )
			m_sources.m_hud->set_lifted( m_showing && !bar_out_of_sight( ) );
		publish( );
	}

	void PlaybackControls::read_side( ) {
		if( !m_sources.m_other_side )
			return;

		m_boards_revision = m_sources.m_boards_revision ? m_sources.m_boards_revision( m_sources.m_context ) : 0;
		m_sources.m_other_side( m_sources.m_context, m_path.c_str( ), m_side, sizeof( m_side ), m_side_note,
		                        sizeof( m_side_note ) );
		publish( );
	}

	bool PlaybackControls::run( const char* command ) {
		return m_sources.m_command && m_sources.m_command( m_sources.m_context, command );
	}

	bool PlaybackControls::toggle_pause( ) {
		return !m_asking && flip_pause( );
	}

	bool PlaybackControls::flip_pause( ) {
		if( !run( "demo_togglepause" ) )
			return false;

		m_paused = !m_paused;
		publish( );
		return true;
	}

	std::int32_t PlaybackControls::seek_parity( ) const {
		return m_sources.m_seek_parity ? m_sources.m_seek_parity( m_sources.m_context ) : -1;
	}

	bool PlaybackControls::seek( std::int32_t ticks ) {
		if( m_asking )
			return false;

		// a demo that plays its ticks in pairs lands only on its aligned
		// ticks: the step goes to one, as an absolute seek.
		if( seek_parity( ) >= 0 )
			return jump( m_position + ticks, ticks, m_paused );

		char command[ 64 ];
		format_seek_command( ticks, true, m_paused, command, sizeof( command ) );
		if( !run( command ) )
			return false;

		// the game's tick is the demo's own, so the position follows it.
		seeking( playback_position( m_position + ticks, 0, m_total ) );
		return true;
	}

	bool PlaybackControls::seek_to( std::int32_t tick ) {
		return !m_asking && jump( tick, tick - m_position, m_paused );
	}

	bool PlaybackControls::jump( std::int32_t target, std::int32_t direction, bool pause ) {
		char               command[ 64 ];
		const std::int32_t tick = demos::aligned_tick( target, direction, seek_parity( ), m_total );
		format_seek_command( tick, false, pause, command, sizeof( command ) );
		if( m_sources.m_jumping )
			m_sources.m_jumping( m_sources.m_context, tick );
		if( !run( command ) )
			return false;

		// the position re-bases once the game's tick moved to it.
		m_seek_target = tick;
		seeking( tick );
		return true;
	}

	// a seek back makes the game play the demo again from its start and
	// skip to the tick: playback stops and the map loads again. the
	// controls stay up through that, the same demo with its length, at the
	// position the seek goes to.
	void PlaybackControls::seeking( std::int32_t target ) {
		m_seek_frames = seek_reload_frames;
		show_position( target );
	}

	bool PlaybackControls::seek_segment( std::int32_t segment ) {
		if( m_total <= 0 || segment < 0 || segment >= static_cast< std::int32_t >( seek_segments ) )
			return false;

		return seek_to( static_cast< std::int32_t >( static_cast< std::int64_t >( m_total ) * segment /
		                                             static_cast< std::int32_t >( seek_segments ) ) );
	}

	bool PlaybackControls::step( ) {
		// one tick on, paused: the engine's own frame step; in a demo that
		// plays its ticks in pairs, on to the next aligned tick.
		if( m_asking )
			return false;

		char command[ 64 ];
		format_seek_command( 1, true, true, command, sizeof( command ) );
		if( seek_parity( ) >= 0 ? !jump( m_position + 1, 1, true ) : !run( command ) )
			return false;

		m_paused = true;
		publish( );
		return true;
	}

	bool PlaybackControls::restart( ) {
		return seek_to( 0 );
	}

	bool PlaybackControls::set_speed( std::int32_t speed ) {
		if( m_asking || speed < 0 || speed >= speed_count )
			return false;

		char command[ 64 ];
		format_speed_command( speed, command, sizeof( command ) );
		if( !run( command ) )
			return false;

		m_speed = speed;
		format_speed( m_speed, m_speed_text, sizeof( m_speed_text ) );
		publish( );
		return true;
	}

	bool PlaybackControls::stop( ) {
		m_seek_frames = 0;
		// the question's pause ends with it: the next demo doesn't start paused.
		m_asking  = false;
		m_leaving = true;
		if( std::exchange( m_resume, false ) )
			flip_pause( );
		publish( );
		return run( "stopdemo" );
	}

	bool PlaybackControls::previous_demo( ) {
		return m_has_previous && play_demo( static_cast< std::int32_t >( m_list_current ) - 1 );
	}

	bool PlaybackControls::next_demo( ) {
		return m_has_next && play_demo( static_cast< std::int32_t >( m_list_current ) + 1 );
	}

	// the list plays demo in place of this one (DemoWatch::jump): the demo
	// picked loads, and no seek or side switch carries over to it.
	bool PlaybackControls::play_demo( std::int32_t demo ) {
		if( m_asking || !m_has_list || demo < 0 || static_cast< std::size_t >( demo ) >= m_list_count ||
		    !m_sources.m_list_play ||
		    !m_sources.m_list_play( m_sources.m_context, static_cast< std::size_t >( demo ) ) )
			return false;

		m_seek_frames = 0;
		m_seek_target = -1;
		m_switch_tick = -1;
		m_maps_shown  = false;
		publish( );
		return true;
	}

	bool PlaybackControls::show_maps( bool shown ) {
		if( !m_showing || m_asking || ( shown && !m_has_list ) || shown == m_maps_shown )
			return false;

		m_maps_shown = shown;
		publish( );
		return true;
	}

	bool PlaybackControls::ask_leave( ) {
		// a demo already told to stop asks nothing more: Enter on a focused
		// Stop clicks it too, after the key left.
		if( !m_showing || m_asking || m_leaving )
			return false;

		// the demo holds still under the question, so Keep watching goes on
		// from the same tick.
		m_resume = !m_paused && flip_pause( );
		m_asking = true;
		publish( );
		return true;
	}

	bool PlaybackControls::cancel_leave( ) {
		if( !m_asking )
			return false;

		m_asking = false;
		if( std::exchange( m_resume, false ) )
			flip_pause( );
		publish( );
		return true;
	}

	void PlaybackControls::key( std::int32_t key ) {
		if( m_asking ) {
			if( key == ui_key::escape )
				cancel_leave( );
			else if( key == ui_key::enter || key == ui_key::numpad_enter )
				stop( );
			return;
		}

		switch( key ) {
		case ui_key::space:
			toggle_pause( );
			break;
		case ui_key::left:
			seek( -seek_step_ticks );
			break;
		case ui_key::right:
			seek( seek_step_ticks );
			break;
		case ui_key::up:
			set_speed( m_speed + 1 );
			break;
		case ui_key::down:
			set_speed( m_speed - 1 );
			break;
		case ui_key::f:
			step( );
			break;
		case ui_key::r:
			restart( );
			break;
		case ui_key::h:
			set_clean( !m_clean );
			break;
		case ui_key::c:
			set_bar_hidden( !m_bar_hidden );
			break;
		case ui_key::b:
			switch_side( );
			break;
		case ui_key::p:
			previous_demo( );
			break;
		case ui_key::n:
			next_demo( );
			break;
		case ui_key::m:
			show_maps( !m_maps_shown );
			break;
		case ui_key::escape:
			if( !show_maps( false ) )
				ask_leave( );
			break;
		default:
			break;
		}
	}

	bool PlaybackControls::command( const char* control, const char* value ) {
		if( !control )
			return false;

		// the value is the number of seek, seek_to and speed; text that isn't one is refused.
		std::int32_t number{ };
		const bool   numeric = !value || !value[ 0 ] || parse_whole( value, number );
		if( std::strcmp( control, "pause" ) == 0 )
			return toggle_pause( );
		if( std::strcmp( control, "seek" ) == 0 )
			return numeric && seek( number );
		if( std::strcmp( control, "seek_to" ) == 0 )
			return numeric && seek_to( number );
		if( std::strcmp( control, "step" ) == 0 )
			return step( );
		if( std::strcmp( control, "restart" ) == 0 )
			return restart( );
		if( std::strcmp( control, "speed" ) == 0 )
			return numeric && set_speed( number );
		if( std::strcmp( control, "stop" ) == 0 )
			return stop( );
		if( std::strcmp( control, "hide" ) == 0 )
			return set_clean( !m_clean );
		if( std::strcmp( control, "bar" ) == 0 )
			return set_bar_hidden( !m_bar_hidden );
		if( std::strcmp( control, "side" ) == 0 )
			return switch_side( );
		if( std::strcmp( control, "previous" ) == 0 )
			return previous_demo( );
		if( std::strcmp( control, "next" ) == 0 )
			return next_demo( );
		if( std::strcmp( control, "demo" ) == 0 )
			return numeric && play_demo( number );
		if( std::strcmp( control, "maps" ) == 0 )
			return show_maps( !m_maps_shown );
		// the keys of "Leave the demo?": true when one acted.
		const bool escape = std::strcmp( control, "esc" ) == 0;
		if( escape || std::strcmp( control, "enter" ) == 0 ) {
			const bool asking = m_asking;
			key( escape ? ui_key::escape : ui_key::enter );
			return asking || m_asking;
		}

		return false;
	}

	// the demo set_demo named plays now; without one, some demo.
	void PlaybackControls::take_demo( ) {
		m_total      = m_next_total;
		m_has_length = m_total > 0;
		m_path       = m_next_path;
		copy_text( m_title, m_next_title[ 0 ] ? m_next_title : "Demo" );
		m_next_total      = 0;
		m_next_title[ 0 ] = '\0';
		m_next_path.clear( );
		if( m_has_length )
			timer::format_time( m_total, m_length, sizeof( m_length ) );
		else
			m_length[ 0 ] = '\0';
		read_side( );
		read_list( );
	}

	// the list the demo plays in, read as the demo shows: a demo picked or
	// the next one in turn shows a new current.
	void PlaybackControls::read_list( ) {
		m_list_current = 0;
		m_list_count   = m_sources.m_list ? std::min( m_sources.m_list( m_sources.m_context, m_list.data( ),
		                                                                m_list.size( ), m_list_current ),
		                                              m_list.size( ) )
		                                  : 0;
		m_has_list     = m_list_count > 1 && m_list_current < m_list_count;
		m_has_previous = m_has_list && m_list_current > 0;
		m_has_next     = m_has_list && m_list_current + 1 < m_list_count;
		m_row_count =
		    m_has_list ? list_rows( m_list.data( ), m_list_count, m_list_current, m_rows.data( ), m_rows.size( ) ) : 0;
		m_maps_shown = m_maps_shown && m_has_list;
		publish( );
	}

	// a demo started playing: the controls open at normal speed.
	void PlaybackControls::show( const game_state_t& state ) {
		m_showing   = true;
		m_paused    = false;
		m_speed     = normal_speed;
		m_base_tick = state.m_tick -
		              ( m_sources.m_demo_tick ? std::max( m_sources.m_demo_tick( m_sources.m_context ), 0 ) : 0 );
		m_last_tick   = state.m_tick;
		m_seek_target = -1;
		m_seek_frames = 0;
		m_asking      = false;
		m_resume      = false;
		m_leaving     = false;
		m_ends        = demo_ends( );
		take_demo( );
		format_speed( m_speed, m_speed_text, sizeof( m_speed_text ) );
		// a speed left from another demo would carry over otherwise.
		char command[ 64 ];
		format_speed_command( m_speed, command, sizeof( command ) );
		run( command );

		update( state.m_tick );
		m_sources.m_ui->open( screen_id );
		bar_changed( );
	}

	void PlaybackControls::hide( ) {
		m_asking  = false;
		m_resume  = false;
		m_leaving = false;
		if( m_sources.m_ui ) {
			set_clean( false );
			set_bar_hidden( false );
			m_sources.m_ui->close( screen_id );
		}
		m_showing     = false;
		m_seek_frames = 0;
		m_switch_tick = -1;
		if( m_sources.m_hud )
			m_sources.m_hud->set_lifted( false );
	}

	void PlaybackControls::update( std::int32_t tick ) {
		// the demo's own tick says where it is; a seek still on its way there
		// keeps showing where it goes.
		if( m_sources.m_demo_tick ) {
			const std::int32_t demo_tick = std::max( m_sources.m_demo_tick( m_sources.m_context ), 0 );
			if( m_seek_target >= 0 && m_seek_frames > 0 && std::abs( demo_tick - m_seek_target ) > seek_near_ticks )
				return;
			m_base_tick   = tick - demo_tick;
			m_seek_target = -1;
		} else if( m_seek_target >= 0 && tick != m_last_tick ) {
			m_base_tick   = tick - m_seek_target;
			m_seek_target = -1;
		}
		m_last_tick = tick;
		show_position( playback_position( tick, m_base_tick, m_total ) );
	}

	void PlaybackControls::show_position( std::int32_t position ) {
		m_position = position;
		timer::format_time( m_position, m_elapsed, sizeof( m_elapsed ) );

		const std::size_t played =
		    m_total > 0 ? static_cast< std::size_t >( static_cast< std::int64_t >( m_position ) *
		                                              static_cast< std::int64_t >( seek_segments ) / m_total )
		                : 0;
		for( std::size_t index = 0; index < m_segments.size( ); ++index )
			m_segments[ index ].m_played = index < played;
		publish( );
	}

	void PlaybackControls::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void PlaybackControls::on_frame( void* context, const frame_event_t& event ) {
		auto*               controls = static_cast< PlaybackControls* >( context );
		const game_state_t& state    = *event.m_state;
		const bool          enabled  = controls->m_enabled.load( std::memory_order_relaxed );
		const bool          starting = controls->m_sources.m_starting &&
		                      controls->m_sources.m_starting( controls->m_sources.m_context );
		const bool playing = state.m_demo_playback && !state.m_loading && enabled && !starting;
		if( !playing && controls->m_switch_tick >= 0 )
			controls->m_switch_loading = true;
		// shortly after a seek, playback stopping and the map loading are
		// the demo going back (seeking( )): the controls stay as they are.
		if( controls->m_seek_frames > 0 ) {
			if( !state.m_loading )
				--controls->m_seek_frames;
			if( !playing && controls->m_showing && enabled && ( state.m_loading || controls->m_seek_frames > 0 ) )
				return;
		}
		// the demo switched to started: on to the moment the other one was at.
		if( playing && controls->m_switch_tick >= 0 ) {
			if( controls->m_asking )
				return;
			const bool settled = !controls->m_sources.m_demo_tick ||
			                     controls->m_sources.m_demo_tick( controls->m_sources.m_context ) >=
			                         switch_settle_ticks;
			if( ( controls->m_switch_loading && settled ) || controls->m_seek_frames == 0 )
				controls->seek_to( std::exchange( controls->m_switch_tick, -1 ) );
			return;
		}
		if( playing != controls->m_showing ) {
			if( playing ) {
				controls->show( state );
				return;
			}
			// the last tick the demo plays is never seen playing: one that ran
			// to its stop frame shows its whole length as the bar goes.
			if( controls->m_total > 0 && controls->demo_ends( ) != controls->m_ends )
				controls->show_position( controls->m_total );
			controls->hide( );
			return;
		}

		// the shown time changes only when the tick does.
		if( playing && state.m_tick != controls->m_last_tick )
			controls->update( state.m_tick );
		if( playing && controls->m_sources.m_boards_revision &&
		    controls->m_sources.m_boards_revision( controls->m_sources.m_context ) != controls->m_boards_revision )
			controls->read_side( );
	}
}
