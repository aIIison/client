#include "hud.h"

#include "cm_maps.h"
#include "coop/coop_link.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace p2sr::hud {
	namespace {
		constexpr const char* dash = "\xE2\x80\x94";  // —

		// one of the client's elements, and the top-left corner it had by
		// default before elements were anchored (#261): a config still holding
		// that corner moves to the new default.
		struct built_in_t {
			hud_element_t m_element;
			float         m_old_x;
			float         m_old_y;
		};

		// the client's elements: documents in ui/screens/hud, each anchored to
		// the corner or edge it sits at in the mockup, 2.5% of the width and
		// 40 of 900 pixels (safe_margin_share) in from the screen's edges. A
		// value that grows pushes the element away from its anchor, never off
		// the screen.
		constexpr float  margin_x{ 0.025f };
		constexpr float  margin_y{ 0.044f };
		const built_in_t built_in[]{
		    { { "timer", "screens/hud/timer.rml", "Timer", margin_x, margin_y, true, anchor_t::top_left }, 0.025f, 0.044f },
		    { { "status", "screens/hud/status.rml", "Status chips", -margin_x, margin_y, true, anchor_t::top_right }, 0.805f, 0.044f },
		    { { "inputs", "screens/hud/inputs.rml", "Inputs", margin_x, -margin_y, true, anchor_t::bottom_left }, 0.025f, 0.778f },
		    { { "speed", "screens/hud/speed.rml", "Speed", 0.0f, -margin_y, true, anchor_t::bottom }, 0.4f, 0.823f },
		    { { "attempt", "screens/hud/attempt.rml", "Attempt", -margin_x, -margin_y, true, anchor_t::bottom_right }, 0.825f, 0.7f },
		};

		// a saved layout still at the element's old top-left default.
		bool old_default( const layout_t& layout, const built_in_t& element ) noexcept {
			return layout.m_anchor != element.m_element.m_anchor && std::fabs( layout.m_x - element.m_old_x ) < 1e-4f && std::fabs( layout.m_y - element.m_old_y ) < 1e-4f;
		}

		// the inputs element's keys: their names in the "hud" model and the
		// game's buttons they show.
		constexpr const char*   key_names[]{ "key_forward", "key_left", "key_back", "key_right", "key_jump", "key_duck", "key_primary", "key_secondary" };
		constexpr std::uint32_t key_buttons[]{ button_forward, button_move_left, button_back, button_move_right, button_jump, button_duck, button_attack, button_attack2 };
		static_assert( sizeof( key_names ) / sizeof( key_names[ 0 ] ) == Hud::key_count && sizeof( key_buttons ) / sizeof( key_buttons[ 0 ] ) == Hud::key_count,
		               "one name and one button per key" );
		static_assert( key_buttons[ Hud::key_jump ] == button_jump, "key_jump is the jump key" );

		// the coop partner's delta at the attempt's split index: the shared
		// run's time there against the partner's PB time at it, worked out
		// and formatted as this player's own is, so both subtract the times
		// as shown. hidden without a linked partner or a PB time there.
		void partner_values( const coop::Link* link, const timer::Timer& timer, std::size_t index, char* text, std::size_t size, bool& shown, bool& ahead, bool& behind ) noexcept {
			std::int64_t centiseconds{ };
			shown = link && index < timer.split_count( ) &&
			        timer::delta_centiseconds( timer.splits( )[ index ].m_split.m_ticks, link->partner_pb_split( index ), centiseconds, timer.interval_per_tick( ) );
			ahead = behind = false;
			text[ 0 ]      = '\0';
			if( !shown )
				return;

			timer::format_delta_centiseconds( centiseconds, text, size );
			ahead  = centiseconds < 0;
			behind = centiseconds > 0;
		}
	}

	// ---- registry -----------------------------------------------------------------

	HudRegistry::~HudRegistry( ) {
		remove( );
	}

	void HudRegistry::install( Ui& ui, Config* config ) {
		remove( );
		m_ui        = &ui;
		m_config    = config;
		m_listening = config && config->add_listener( &on_setting, this );
	}

	void HudRegistry::remove( ) {
		if( m_ui ) {
			for( const entry_t& entry : m_elements )
				m_ui->remove_hud_element( entry.m_element.m_id.c_str( ) );
		}
		if( m_listening && m_config )
			m_config->remove_listener( &on_setting, this );
		m_elements.clear( );
		m_listening = false;
		m_ui        = nullptr;
		m_config    = nullptr;
	}

	bool HudRegistry::add( const hud_element_t& element ) {
		if( !m_ui || !valid_identifier( element.m_id, 1, 32 ) || element.m_document.empty( ) )
			return false;
		for( const entry_t& entry : m_elements ) {
			if( entry.m_element.m_id == element.m_id )
				return false;
		}
		if( !m_ui->add_hud_element( element.m_id.c_str( ), element.m_document.c_str( ) ) )
			return false;

		entry_t entry;
		entry.m_element = element;
		entry.m_layout  = default_layout( element );
		entry.m_shown   = element.m_visible;
		if( m_config ) {
			const auto setting = [ & ]( const char* suffix, const char* label, const char* description, setting_type_t type, double value, double minimum, double maximum, const char* text ) {
				const std::string name     = "hud_" + element.m_id + suffix;
				setting_id_t      existing = m_config->find( name.c_str( ) );
				if( existing != invalid_setting )
					return existing;

				setting_info_t info{ keep_text( name ), "client", "HUD", keep_text( element.m_label + label ), keep_text( description ), type, value, minimum, maximum, text };
				if( type == setting_type_t::choice ) {
					info.m_choices      = anchor_choices( );
					info.m_choice_count = anchor_count;
				}
				return m_config->add( info );
			};
			entry.m_visible = setting( "_visible", "", "Shows this element over gameplay.", setting_type_t::toggle, element.m_visible ? 1.0 : 0.0, 0.0, 0.0, nullptr );
			entry.m_anchor  = setting( "_anchor", " anchor", "The corner, edge or centre of the screen its position is measured from, so it stays in place at any resolution.", setting_type_t::choice, 0.0, 0.0,
			                           0.0, anchor_name( element.m_anchor ) );
			entry.m_x       = setting( "_x", " position (across)", "How far its anchor point sits from the screen's, as a share of the screen width.", setting_type_t::decimal, element.m_x, -1.0, 1.0, nullptr );
			entry.m_y       = setting( "_y", " position (down)", "How far its anchor point sits from the screen's, as a share of the screen height.", setting_type_t::decimal, element.m_y, -1.0, 1.0, nullptr );
		}
		m_elements.push_back( entry );
		apply( m_elements.back( ) );
		return true;
	}

	bool HudRegistry::remove_element( const char* id ) {
		for( auto it = m_elements.begin( ); it != m_elements.end( ); ++it ) {
			if( id && it->m_element.m_id == id ) {
				m_ui->remove_hud_element( id );
				m_elements.erase( it );
				return true;
			}
		}
		return false;
	}

	layout_t HudRegistry::layout( const entry_t& entry ) const noexcept {
		if( !m_config || entry.m_x == invalid_setting || entry.m_y == invalid_setting )
			return entry.m_layout;

		layout_t layout{ anchor_t::top_left, m_config->decimal( entry.m_x ), m_config->decimal( entry.m_y ) };
		if( entry.m_anchor != invalid_setting )
			anchor_named( m_config->text( entry.m_anchor ), layout.m_anchor );

		return layout;
	}

	bool HudRegistry::visible( const entry_t& entry ) const noexcept {
		return m_config && entry.m_visible != invalid_setting ? m_config->toggle( entry.m_visible ) : entry.m_shown;
	}

	void HudRegistry::show( std::size_t index, const layout_t& layout, bool visible ) {
		if( index >= m_elements.size( ) )
			return;

		// the UI takes the anchor point's place on the screen, which a
		// layout inside the screen keeps in [0, 1].
		const char* id = m_elements[ index ].m_element.m_id.c_str( );
		const float x  = anchor_x( layout.m_anchor );
		const float y  = anchor_y( layout.m_anchor );
		m_ui->set_hud_element_anchor( id, x, y );
		m_ui->set_hud_element_position( id, std::clamp( x + layout.m_x, 0.0f, 1.0f ), std::clamp( y + layout.m_y, 0.0f, 1.0f ) );
		m_ui->set_hud_element_visible( id, visible );
	}

	void HudRegistry::apply( const entry_t& entry ) {
		const std::size_t index = static_cast< std::size_t >( &entry - m_elements.data( ) );
		show( index, layout( entry ), visible( entry ) );
	}

	void HudRegistry::apply( ) {
		for( const entry_t& entry : m_elements )
			apply( entry );
	}

	const hud_element_t* HudRegistry::element( std::size_t index ) const noexcept {
		return index < m_elements.size( ) ? &m_elements[ index ].m_element : nullptr;
	}

	layout_t HudRegistry::layout( std::size_t index ) const noexcept {
		return index < m_elements.size( ) ? layout( m_elements[ index ] ) : layout_t{ };
	}

	bool HudRegistry::visible( std::size_t index ) const noexcept {
		return index < m_elements.size( ) && visible( m_elements[ index ] );
	}

	bool HudRegistry::set_layout( std::size_t index, const layout_t& layout ) {
		if( index >= m_elements.size( ) || !anchor_name( layout.m_anchor ) )
			return false;

		entry_t& entry = m_elements[ index ];
		if( !m_config || entry.m_x == invalid_setting || entry.m_y == invalid_setting ) {
			entry.m_layout = layout;
			apply( entry );
			return true;
		}

		// each change reapplies through on_setting.
		const bool anchored = entry.m_anchor == invalid_setting || m_config->set_text( entry.m_anchor, anchor_name( layout.m_anchor ) );
		return anchored && m_config->set_decimal( entry.m_x, layout.m_x ) && m_config->set_decimal( entry.m_y, layout.m_y );
	}

	bool HudRegistry::set_visible( std::size_t index, bool visible ) {
		if( index >= m_elements.size( ) )
			return false;

		entry_t& entry = m_elements[ index ];
		if( !m_config || entry.m_visible == invalid_setting ) {
			entry.m_shown = visible;
			apply( entry );
			return true;
		}

		return m_config->set_toggle( entry.m_visible, visible );
	}

	void HudRegistry::reset( std::size_t index ) {
		if( index >= m_elements.size( ) )
			return;

		entry_t& entry = m_elements[ index ];
		entry.m_layout = default_layout( entry.m_element );
		entry.m_shown  = entry.m_element.m_visible;
		if( m_config ) {
			for( const setting_id_t setting : { entry.m_visible, entry.m_anchor, entry.m_x, entry.m_y } ) {
				if( setting != invalid_setting )
					m_config->reset( setting );
			}
		}
		apply( entry );
	}

	void HudRegistry::on_setting( void* context, setting_id_t setting ) {
		auto* registry = static_cast< HudRegistry* >( context );
		for( const entry_t& entry : registry->m_elements ) {
			if( setting == entry.m_visible || setting == entry.m_anchor || setting == entry.m_x || setting == entry.m_y )
				registry->apply( entry );
		}
	}

	// ---- values -------------------------------------------------------------------

	void speed_values( const vector_t& velocity, std::int32_t& total, std::int32_t& horizontal, std::int32_t& vertical, std::int32_t& fill ) noexcept {
		const double flat = std::sqrt( static_cast< double >( velocity.m_x ) * velocity.m_x + static_cast< double >( velocity.m_y ) * velocity.m_y );
		const double all  = std::sqrt( flat * flat + static_cast< double >( velocity.m_z ) * velocity.m_z );
		total             = static_cast< std::int32_t >( std::lround( all ) );
		horizontal        = static_cast< std::int32_t >( std::lround( flat ) );
		vertical          = static_cast< std::int32_t >( std::lround( velocity.m_z ) );
		const double part = all / meter_speed * 100.0;
		fill              = static_cast< std::int32_t >( part > 100.0 ? 100 : std::lround( part ) );
	}

	std::size_t reset_rows( const attempts::attempt_counts_t& counts, const split_t* splits, std::size_t split_count, reset_row_t* rows, std::size_t capacity ) noexcept {
		if( !rows || ( !splits && split_count ) )
			return 0;

		// without splits and without a reset past one, there is one segment.
		std::size_t used = counts.m_resets.size( );
		while( used > 0 && counts.m_resets[ used - 1 ] == 0 )
			--used;
		if( split_count == 0 && used <= 1 )
			return 0;

		std::size_t count{ };
		for( std::size_t segment = 0; segment < used && count < capacity; ++segment ) {
			if( counts.m_resets[ segment ] == 0 )
				continue;

			reset_row_t& row = rows[ count++ ];
			if( segment < split_count )
				copy_text( row.m_name, splits[ segment ].m_name );
			else if( segment == split_count && split_count > 0 )
				copy_text( row.m_name, "End" );
			else
				std::snprintf( row.m_name, sizeof( row.m_name ), "Segment %u", static_cast< unsigned >( segment + 1 ) );
			row.m_count = static_cast< std::int32_t >( counts.m_resets[ segment ] );
		}

		return count;
	}

	std::size_t format_finished( const attempts::attempt_counts_t& counts, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return 0;
		if( counts.m_attempts == 0 ) {
			copy_text( buffer, size, "-" );
			return std::strlen( buffer );
		}

		// "·" is U+00B7.
		const int written = std::snprintf( buffer, size, "%u/%u \xC2\xB7 %u%%", static_cast< unsigned >( counts.m_finished ), static_cast< unsigned >( counts.m_attempts ),
		                                   static_cast< unsigned >( attempts::finish_rate( counts ) ) );
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		return static_cast< std::size_t >( written );
	}

	bool hold_key( key_hold_t& key, bool seen, double now, double hold ) noexcept {
		if( seen && !key.m_seen )
			key.m_until = now + hold;
		key.m_seen = seen;

		return seen || now < key.m_until;
	}

	// ---- the HUD ------------------------------------------------------------------

	Hud::~Hud( ) {
		remove( );
	}

	void Hud::push( const char* name ) {
		++m_pushes;
		m_sources.m_ui->dirty( m_model, name );
	}

	bool Hud::install( const hud_sources_t& sources ) {
		if( !sources.m_ui )
			return false;
		remove( );
		m_sources = sources;
		Ui& ui    = *sources.m_ui;

		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const ui_field_t split_fields[]{
		    { "name", ui_value_t::text, offsetof( split_row_t, m_name ), sizeof( split_row_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( split_row_t, m_time ), sizeof( split_row_t::m_time ) },
		    { "delta", ui_value_t::text, offsetof( split_row_t, m_delta ), sizeof( split_row_t::m_delta ) },
		    { "current", ui_value_t::toggle, offsetof( split_row_t, m_current ), 0 },
		    { "ahead", ui_value_t::toggle, offsetof( split_row_t, m_ahead ), 0 },
		    { "behind", ui_value_t::toggle, offsetof( split_row_t, m_behind ), 0 },
		    { "gold", ui_value_t::toggle, offsetof( split_row_t, m_gold ), 0 },
		    { "partner_delta", ui_value_t::text, offsetof( split_row_t, m_partner_delta ), sizeof( split_row_t::m_partner_delta ) },
		    { "partner", ui_value_t::toggle, offsetof( split_row_t, m_partner ), 0 },
		    { "partner_ahead", ui_value_t::toggle, offsetof( split_row_t, m_partner_ahead ), 0 },
		    { "partner_behind", ui_value_t::toggle, offsetof( split_row_t, m_partner_behind ), 0 },
		};
		const ui_field_t reset_fields[]{
		    { "name", ui_value_t::text, offsetof( reset_row_t, m_name ), sizeof( reset_row_t::m_name ) },
		    { "count", ui_value_t::integer, offsetof( reset_row_t, m_count ), 0 },
		};
		bool bound = ui.bind_text( m_model, "chamber", m_chamber, sizeof( m_chamber ) ) && ui.bind_toggle( m_model, "challenge_mode", &m_challenge_mode ) &&
		             ui.bind_text( m_model, "time", m_time, sizeof( m_time ) ) && ui.bind_text( m_model, "delta", m_delta, sizeof( m_delta ) ) &&
		             ui.bind_toggle( m_model, "delta_ahead", &m_delta_ahead ) && ui.bind_toggle( m_model, "delta_behind", &m_delta_behind ) &&
		             ui.bind_text( m_model, "partner_delta", m_partner_delta, sizeof( m_partner_delta ) ) && ui.bind_toggle( m_model, "partner", &m_partner ) &&
		             ui.bind_toggle( m_model, "partner_ahead", &m_partner_ahead ) && ui.bind_toggle( m_model, "partner_behind", &m_partner_behind ) &&
		             ui.bind_text( m_model, "comparison", m_comparison, sizeof( m_comparison ) ) &&
		             ui.bind_list( m_model, "splits", split_fields, sizeof( split_fields ) / sizeof( split_fields[ 0 ] ), m_splits.data( ), sizeof( split_row_t ), &m_split_count ) &&
		             ui.bind_integer( m_model, "speed", &m_speed ) && ui.bind_integer( m_model, "horizontal", &m_horizontal ) && ui.bind_integer( m_model, "vertical", &m_vertical ) &&
		             ui.bind_integer( m_model, "fill", &m_fill ) && ui.bind_integer( m_model, "attempt", &m_attempt ) &&
		             ui.bind_text( m_model, "session_best", m_session_best, sizeof( m_session_best ) ) && ui.bind_text( m_model, "finished", m_finished, sizeof( m_finished ) ) &&
		             ui.bind_integer( m_model, "resets", &m_resets ) &&
		             ui.bind_list( m_model, "reset_rows", reset_fields, sizeof( reset_fields ) / sizeof( reset_fields[ 0 ] ), m_reset_rows.data( ), sizeof( reset_row_t ), &m_reset_row_count ) &&
		             ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) &&
		             ui.bind_toggle( m_model, "status_ok", &m_status_ok ) && ui.bind_toggle( m_model, "recording", &m_recording );
		for( std::size_t index = 0; index < m_keys.size( ); ++index ) {
			bool* key = &m_keys[ index ];
			bound     = bound && ui.bind_toggle( m_model, key_names[ index ], key );
		}

		m_registry.install( ui, sources.m_config );
		for( const built_in_t& element : built_in ) {
			if( !m_registry.add( element.m_element ) ) {
				bound = false;
				continue;
			}

			const std::size_t index = m_registry.count( ) - 1;
			if( old_default( m_registry.layout( index ), element ) )
				m_registry.reset( index );
		}

		// the inputs element's shortest press; the config may have it from an earlier install.
		m_clock = 0.0;
		m_holds = { };
		if( Config* config = sources.m_config ) {
			m_hold = config->find( "hud_inputs_hold" );
			if( m_hold == invalid_setting )
				m_hold = config->add( { "hud_inputs_hold", "client", "HUD", "Inputs: shortest press shown",
				                        "Keeps every press lit on the inputs element for at least this many milliseconds, so a one-tick press such as a scroll-wheel jump is easy to see. 0 shows the game's ticks exactly.",
				                        setting_type_t::integer, static_cast< double >( default_input_hold_ms ), 0.0, 1000.0, nullptr } );
		}

		if( Events* events = sources.m_events ) {
			events->add_listener< frame_event_t >( &on_frame, this );
			events->add_listener< level_start_event_t >( &on_level_start, this );
			events->add_listener< mode_changed_event_t >( &on_mode, this );
		}

		// hidden until a map runs.
		m_visible = false;
		ui.set_hud_visible( false );
		m_first = true;
		return bound;
	}

	void Hud::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		m_registry.remove( );
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );
		m_model   = invalid_model;
		m_sources = { };
		m_hold    = invalid_setting;
		m_preview = false;
	}

	void Hud::refresh_attempts( ) {
		const attempts::SessionStats* session = m_sources.m_attempts;
		if( session )
			m_attempts_revision = session->revision( );
		if( !m_sources.m_timer || !m_sources.m_timer->map( )[ 0 ] )
			return;

		// the attempt number counts every attempt in this chamber, and the
		// PB's splits name the segments.
		const char*                             map = m_sources.m_timer->map( );
		std::array< split_t, max_store_splits > splits{ };
		std::size_t                             split_count{ };
		if( Store* store = m_sources.m_store ) {
			chamber_stats_t stats{ };
			store->chamber( map, timer::cm_category, stats );
			m_attempt   = static_cast< std::int32_t >( stats.m_attempts ) + 1;
			split_count = store->pb_splits( map, timer::cm_category, splits.data( ), splits.size( ) );
		}

		// this session in the current mode; practice never mixes into run.
		const attempts::chamber_session_t  none{ };
		const attempts::chamber_session_t* found   = session ? session->chamber( map, m_practice_mode ) : nullptr;
		const attempts::chamber_session_t& chamber = found ? *found : none;
		timer::format_time( chamber.m_best_ticks, m_session_best, sizeof( m_session_best ), m_sources.m_timer->interval_per_tick( ) );
		format_finished( chamber.m_counts, m_finished, sizeof( m_finished ) );
		m_resets          = static_cast< std::int32_t >( chamber.m_counts.m_attempts - chamber.m_counts.m_finished );
		m_reset_row_count = hud::reset_rows( chamber.m_counts, splits.data( ), split_count, m_reset_rows.data( ), m_reset_rows.size( ) );
		if( m_model != invalid_model ) {
			push( "attempt" );
			push( "session_best" );
			push( "finished" );
			push( "resets" );
			push( "reset_rows" );
		}
	}

	void Hud::set_badge( const char* text, bool legal ) {
		if( !text || ( legal == m_status_ok && std::strcmp( text, m_status ) == 0 ) )
			return;

		copy_text( m_status, text );
		m_status_ok = legal;
		if( m_model != invalid_model ) {
			push( "status" );
			push( "status_ok" );
		}
	}

	void Hud::update_splits( ) {
		const timer::Timer& timer         = *m_sources.m_timer;
		const split_t*      compare       = timer.compare_splits( );
		const std::size_t   compare_count = timer.compare_split_count( );
		const float         interval      = timer.interval_per_tick( );
		const bool          running       = timer.state( ) == timer::timer_state_t::running;
		// after a restart, the last attempt's splits are no hits of this one.
		const std::size_t live_count = m_hits_stale ? 0 : timer.split_count( );

		// one row: a split this attempt reached (live) or one ahead, against
		// the comparison's split of the same name (reference).
		std::size_t count   = 0;
		bool        current = false;
		const auto  row     = [ & ]( const char* name, const timer::live_split_t* live, std::size_t live_index, const split_t* reference ) {
            if( count == max_splits )
                return;
            split_row_t& out = m_splits[ count++ ];
            out              = { };
            copy_text( out.m_name, name );
            if( !live ) {
                out.m_current = running && !current;
                current       = current || out.m_current;
                copy_text( out.m_time, dash );
                timer::format_time( reference ? reference->m_ticks : no_time, out.m_delta, sizeof( out.m_delta ), interval );
                return;
            }

            // "-" where the comparison has no time (the WR has no splits).
            timer::format_time( live->m_split.m_ticks, out.m_time, sizeof( out.m_time ), interval );
            out.m_gold = live->m_new_gold;
            std::int64_t centiseconds{ };
            if( reference && timer::delta_centiseconds( live->m_split.m_ticks, reference->m_ticks, centiseconds, interval ) ) {
                timer::format_delta_centiseconds( centiseconds, out.m_delta, sizeof( out.m_delta ) );
                out.m_ahead  = centiseconds < 0;
                out.m_behind = centiseconds > 0;
            } else
                timer::format_time( no_time, out.m_delta, sizeof( out.m_delta ), interval );
            partner_values( m_sources.m_link, timer, live_index, out.m_partner_delta, sizeof( out.m_partner_delta ), out.m_partner, out.m_partner_ahead, out.m_partner_behind );
		};
		const auto live_index = [ & ]( const char* name ) {
			std::size_t index = 0;
			while( index < live_count && std::strcmp( timer.splits( )[ index ].m_split.m_name, name ) != 0 )
				++index;
			return index;
		};

		// the map's split triggers from its load, hit or not; a split that
		// isn't in the set (a mod's) follows them.
		const char*       route[ max_splits ];
		const std::size_t route_count = m_sources.m_triggers ? m_sources.m_triggers->split_names( route, max_splits ) : 0;
		for( std::size_t index = 0; index < route_count; ++index ) {
			const std::size_t live = live_index( route[ index ] );
			row( route[ index ], live < live_count ? &timer.splits( )[ live ] : nullptr, live, timer::find_split( compare, compare_count, route[ index ] ) );
		}
		for( std::size_t index = 0; index < live_count; ++index ) {
			const timer::live_split_t& live  = timer.splits( )[ index ];
			bool                       named = false;
			for( std::size_t step = 0; step < route_count && !named; ++step )
				named = std::strcmp( route[ step ], live.m_split.m_name ) == 0;
			if( !named )
				row( live.m_split.m_name, &live, index, timer::find_split( compare, compare_count, live.m_split.m_name ) );
		}

		// without a set: the comparison's splits past this attempt's.
		for( std::size_t index = live_count; route_count == 0 && index < compare_count; ++index )
			row( compare[ index ].m_name, nullptr, 0, &compare[ index ] );

		m_split_count = count;
		push( "splits" );
	}

	void Hud::format_splits( char* line, std::size_t size ) const noexcept {
		if( !line || size == 0 )
			return;

		line[ 0 ]        = '\0';
		std::size_t used = 0;
		for( std::size_t index = 0; index < m_split_count && used < size; ++index ) {
			const split_row_t& row     = m_splits[ index ];
			const bool         reached = std::strcmp( row.m_time, dash ) != 0;
			const int          written = std::snprintf( line + used, size - used, "%s%s %s%s", index ? ", " : "", row.m_name, reached ? "x" : "-", row.m_current ? "*" : "" );
			if( written < 0 )
				break;
			used += static_cast< std::size_t >( written );
		}
	}

	void Hud::update_timer( const game_state_t& state ) {
		const timer::Timer& timer = *m_sources.m_timer;

		// splits, a state change or a new comparison (or a map change) work
		// the splits out again; the ticks alone never do. the partner's PB
		// comes with the run's start and splits, but the host may learn it
		// from the guest's setting only later.
		const auto          timer_state    = static_cast< std::int32_t >( timer.state( ) );
		const std::int32_t  partner_pb     = m_sources.m_link ? m_sources.m_link->partner_pb_ticks( ) : no_time;
		const std::uint32_t route_revision = m_sources.m_triggers ? m_sources.m_triggers->revision( ) : 0;
		if( timer.state( ) == timer::timer_state_t::running )
			m_hits_stale = false;
		if( timer.split_count( ) != m_last_split_count || timer_state != m_last_timer_state || partner_pb != m_last_partner_pb || timer.revision( ) != m_last_timer_revision ||
		    route_revision != m_last_route_revision ) {
			m_last_route_revision = route_revision;
			m_last_split_count    = timer.split_count( );
			m_last_timer_state    = timer_state;
			m_last_partner_pb     = partner_pb;
			m_last_timer_revision = timer.revision( );
			update_splits( );

			// the pace: a finished attempt's time against the comparison's
			// final time, else the last split's delta against the comparison.
			const bool                 finished = timer.state( ) == timer::timer_state_t::finished;
			const timer::live_split_t* last     = timer.split_count( ) && !m_hits_stale ? &timer.splits( )[ timer.split_count( ) - 1 ] : nullptr;
			const split_t*             compare  = last ? timer::find_split( timer.compare_splits( ), timer.compare_split_count( ), last->m_split.m_name ) : nullptr;
			std::int64_t               centiseconds{ };
			m_delta[ 0 ]  = '\0';
			m_delta_ahead = m_delta_behind = false;
			const bool known               = finished ? timer::delta_centiseconds( timer.ticks( ), timer.compare_ticks( ), centiseconds, timer.interval_per_tick( ) )
			                                          : last && compare && timer::delta_centiseconds( last->m_split.m_ticks, compare->m_ticks, centiseconds, timer.interval_per_tick( ) );
			if( known ) {
				timer::format_delta_centiseconds( centiseconds, m_delta, sizeof( m_delta ) );
				m_delta_ahead  = centiseconds < 0;
				m_delta_behind = centiseconds > 0;
			}
			push( "delta" );
			push( "delta_ahead" );
			push( "delta_behind" );

			// what is compared and its final time: "vs AngerySnek (WR) 16.31".
			char target[ 16 ];
			timer::format_time( timer.compare_ticks( ), target, sizeof( target ), timer.interval_per_tick( ) );
			if( timer.compare_ticks( ) == no_time )
				std::snprintf( m_comparison, sizeof( m_comparison ), "vs %s", timer.compare_label( ) );
			else
				std::snprintf( m_comparison, sizeof( m_comparison ), "vs %s %s", timer.compare_label( ), target );
			push( "comparison" );
			m_last_pace = no_time;

			// the partner's pace under it, at the same split; pushed only while
			// shown or just hidden, so without a partner it costs nothing.
			const bool shown = m_partner;
			partner_values( last ? m_sources.m_link : nullptr, timer, timer.split_count( ) - 1, m_partner_delta, sizeof( m_partner_delta ), m_partner, m_partner_ahead, m_partner_behind );
			if( m_partner || shown ) {
				push( "partner_delta" );
				push( "partner" );
				push( "partner_ahead" );
				push( "partner_behind" );
			}
		}

		// against a board run without splits, the pace stands in for the
		// split delta while running (#356): formatted only when it moves.
		const std::int32_t pace = timer.state( ) == timer::timer_state_t::running ? timer.pace( ) : no_time;
		if( pace != no_time && pace != m_last_pace ) {
			m_last_pace = pace;
			timer::format_delta( pace, m_delta, sizeof( m_delta ), timer.interval_per_tick( ) );
			m_delta_ahead  = pace < 0;
			m_delta_behind = pace > 0;
			push( "delta" );
			push( "delta_ahead" );
			push( "delta_behind" );
		}

		// the time changes every tick while running; formatted only then.
		const std::int32_t ticks = timer.state( ) == timer::timer_state_t::idle ? 0 : timer.ticks( );
		if( ticks != m_last_ticks ) {
			m_last_ticks = ticks;
			timer::format_time( ticks, m_time, sizeof( m_time ), timer.interval_per_tick( ) );
			push( "time" );
		}

		if( m_challenge_mode != state.m_challenge_mode ) {
			m_challenge_mode = state.m_challenge_mode;
			push( "challenge_mode" );
		}
	}

	void Hud::set_preview( bool preview ) {
		if( preview == m_preview || m_model == invalid_model )
			return;

		m_preview = preview;
		if( preview ) {
			// what an attempt in progress shows, only where the HUD has nothing.
			m_preview_chamber = m_chamber[ 0 ] == '\0';
			if( m_preview_chamber )
				copy_text( m_chamber, "Chamber" );
			if( m_split_count == 0 ) {
				const split_row_t samples[]{ { "Entry", "1.96", "-0.04", false, true, false, true, "", false, false, false },
				                             { "Button", "5.12", "+0.11", false, false, true, false, "", false, false, false },
				                             { "Exit", "", "9.41", true, false, false, false, "", false, false, false } };
				for( const split_row_t& sample : samples )
					m_splits[ m_split_count++ ] = sample;
				copy_text( m_splits[ 2 ].m_time, dash );
			}
			if( m_comparison[ 0 ] == '\0' )
				copy_text( m_comparison, "vs PB" );
			if( m_reset_row_count == 0 ) {
				m_reset_rows[ 0 ] = { "Entry", 2 };
				m_reset_rows[ 1 ] = { "Button", 1 };
				m_reset_row_count = 2;
			}
			m_sources.m_ui->set_hud_visible( true );
			m_sources.m_ui->dirty_all( m_model );
			return;
		}

		// back to the real values: everything is worked out again at the next frame.
		if( m_preview_chamber )
			m_chamber[ 0 ] = '\0';
		m_preview_chamber  = false;
		m_comparison[ 0 ]  = '\0';
		m_split_count      = 0;
		m_reset_row_count  = 0;
		m_last_split_count = static_cast< std::size_t >( -1 );
		m_last_timer_state = -1;
		m_last_partner_pb  = no_time;
		m_first            = true;
		refresh_attempts( );
		m_sources.m_ui->set_hud_visible( m_visible );
		m_sources.m_ui->dirty_all( m_model );
	}

	void Hud::update( const game_state_t& state, float frame_time ) {
		if( m_model == invalid_model || m_preview )
			return;

		m_clock += frame_time > 0.0f ? frame_time : 0.0f;

		// hidden in menus, while loading and while switched off.
		const bool visible = m_enabled.load( std::memory_order_relaxed ) && state.m_map[ 0 ] != '\0' && !state.m_loading;
		if( visible != m_visible || m_first ) {
			m_visible = visible;
			m_sources.m_ui->set_hud_visible( visible );
		}
		if( !visible ) {
			m_first = false;
			return;
		}

		if( m_sources.m_timer )
			update_timer( state );

		// the session's numbers change only when an attempt is counted.
		if( m_sources.m_attempts && m_sources.m_attempts->revision( ) != m_attempts_revision )
			refresh_attempts( );

		// speed
		std::int32_t total{ }, horizontal{ }, vertical{ }, fill{ };
		speed_values( state.m_player.m_velocity, total, horizontal, vertical, fill );
		if( total != m_speed || m_first ) {
			m_speed = total;
			push( "speed" );
		}
		if( horizontal != m_horizontal || m_first ) {
			m_horizontal = horizontal;
			push( "horizontal" );
		}
		if( vertical != m_vertical || m_first ) {
			m_vertical = vertical;
			push( "vertical" );
		}
		if( fill != m_fill || m_first ) {
			m_fill = fill;
			push( "fill" );
		}

		// inputs: every command's buttons since the last frame, each press
		// lit for the setting's time at least. m_buttons too, for a state
		// that doesn't fill m_buttons_seen.
		const std::uint32_t buttons = state.m_player.m_buttons | state.m_player.m_buttons_seen;
		const double        hold    = ( m_hold != invalid_setting ? m_sources.m_config->integer( m_hold ) : default_input_hold_ms ) / 1000.0;
		for( std::size_t index = 0; index < key_count; ++index ) {
			const bool lit = hold_key( m_holds[ index ], ( buttons & key_buttons[ index ] ) != 0, m_clock, hold );
			if( lit != m_keys[ index ] || m_first ) {
				m_keys[ index ] = lit;
				push( key_names[ index ] );
			}
		}

		// status chips: the badge comes through set_badge( ).
		if( state.m_demo_recording != m_recording || m_first ) {
			m_recording = state.m_demo_recording;
			push( "recording" );
		}

		m_first = false;
	}

	void Hud::on_frame( void* context, const frame_event_t& event ) {
		static_cast< Hud* >( context )->update( *event.m_state, event.m_frame_time );
	}

	void Hud::on_level_start( void* context, const level_start_event_t& event ) {
		auto*           hud     = static_cast< Hud* >( context );
		const cm_map_t* chamber = event.m_map ? find_cm_map( event.m_map ) : nullptr;
		copy_text( hud->m_chamber, chamber ? chamber->m_name : event.m_map );
		// a restart or a new map: none of this level's splits is reached
		// until an attempt runs, and the splits are worked out again.
		if( hud->m_sources.m_timer && hud->m_sources.m_timer->state( ) != timer::timer_state_t::running ) {
			hud->m_hits_stale       = true;
			hud->m_last_split_count = static_cast< std::size_t >( -1 );
		}
		if( hud->m_model != invalid_model )
			hud->push( "chamber" );
		hud->refresh_attempts( );
	}

	void Hud::on_mode( void* context, const mode_changed_event_t& event ) {
		auto* hud            = static_cast< Hud* >( context );
		hud->m_practice_mode = event.m_mode == run_mode_t::practice;
		hud->refresh_attempts( );
	}

}
