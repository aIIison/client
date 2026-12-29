#include "hud_registry.h"

#include "files.h"
#include "find_or_add.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace p2sr::hud {
	namespace {
		// how far the playback bar (playback.rml) reaches past that margin.
		constexpr float playback_lift{ 0.165f };

		// how far the top right corner moves down from the game's connection warning, whose lines end 88 pixels below
		// the screen's top at any resolution: past them from 540 pixels of height on, and still above the readouts.
		constexpr float warning_drop{ 0.12f };

		bool slides_up( const layout_t& place ) noexcept {
			return anchor_y( place.m_anchor ) == 1.0f;
		}

		bool slides_down( const layout_t& place ) noexcept {
			return place.m_anchor == anchor_t::top_right;
		}

		// a layout's older text in the config, by its name there.
		setting_id_t old_text( Config& config, const std::string& name, const char* description ) {
			setting_info_t info{ };
			info.m_name         = keep_text( name );
			info.m_owner        = "client";
			info.m_section      = "HUD";
			info.m_label        = keep_text( name );
			info.m_description  = description;
			info.m_type         = setting_type_t::text;
			info.m_default_text = "";

			return find_or_add_old( config, info );
		}

		// one of the single layout's settings for an element: hud_<id><suffix>.
		setting_info_t single_setting( const hud_element_t& element, const char* suffix, setting_type_t type ) {
			setting_info_t info{ };
			info.m_name        = keep_text( "hud_" + element.m_id + suffix );
			info.m_owner       = "client";
			info.m_section     = "HUD";
			info.m_label       = keep_text( element.m_label + suffix );
			info.m_description = "Where this element was before the HUD had a layout per mode.";
			info.m_type        = type;

			return info;
		}

		// an offset of the single layout, in fractions of the screen.
		setting_info_t single_offset( const hud_element_t& element, const char* suffix, float offset ) {
			setting_info_t info = single_setting( element, suffix, setting_type_t::decimal );
			info.m_default      = offset;
			info.m_minimum      = -1.0;
			info.m_maximum      = 1.0;

			return info;
		}
	}

	HudRegistry::~HudRegistry( ) {
		remove( );
	}

	void HudRegistry::install( Ui& ui, Config* config, const char* folder ) {
		remove( );
		m_ui     = &ui;
		m_config = config;
		m_folder = folder ? folder : "";

		// without the file, the config's older values move in, once: the
		// first write makes the file.
		std::string      text;
		const own_file_t found = m_folder.empty( ) ? own_file_t::missing
		                                           : read_own_file( m_folder + "/" + layouts_file_name, text );

		m_file      = found == own_file_t::read;
		m_locked    = found == own_file_t::locked;
		m_migrating = config && found == own_file_t::missing;

		if( m_file && read_layouts( text, m_stored ) ) {
			for( std::size_t index = 0; index < layout_count; ++index )
				m_names[ index ] = m_stored[ index ].m_name;
		}

		if( m_migrating )
			migrate_names( );
	}

	void HudRegistry::remove( ) {
		if( m_dirty )
			save_file( );

		// the documents leave the UI.
		if( m_ui ) {
			for( const entry_t& entry : m_elements )
				m_ui->remove_hud_element( entry.m_element.m_id.c_str( ) );
		}

		// nothing stays for the next install.
		m_elements.clear( );
		m_switching = false;
		m_ui        = nullptr;
		m_config    = nullptr;
		m_folder.clear( );
		m_stored = { };

		for( std::string& name : m_names )
			name.clear( );

		m_moved.clear( );
		m_dirty     = false;
		m_file      = false;
		m_locked    = false;
		m_migrating = false;
	}

	std::size_t HudRegistry::find( const char* id ) const noexcept {
		const auto found = std::find_if( m_elements.begin( ), m_elements.end( ),
		                                 [ id ]( const entry_t& entry ) { return entry.m_element.m_id == id; } );

		return static_cast< std::size_t >( found - m_elements.begin( ) );
	}

	bool HudRegistry::add( const hud_element_t& element, const layout_t* old_default ) {
		// can it be added at all?
		if( !m_ui || !valid_identifier( element.m_id, 1, 32 ) || element.m_document.empty( ) )
			return false;

		if( !valid_options( element.m_options, element.m_option_count ) )
			return false;

		for( const entry_t& entry : m_elements ) {
			if( entry.m_element.m_id == element.m_id )
				return false;
		}

		if( !m_ui->add_hud_element( element.m_id.c_str( ), element.m_document.c_str( ) ) )
			return false;

		// its defaults in each layout, then what the file says.
		entry_t entry;
		entry.m_element = element;

		for( std::size_t index = 0; index < layout_count; ++index ) {
			entry.m_places[ index ] = default_placement( element, static_cast< layout_id_t >( index ) );
			entry.m_values[ index ] = default_values( table( entry ) );

			const stored_layout_t& stored = m_stored[ index ];
			for( std::size_t at = 0; at < stored.m_ids.size( ); ++at ) {
				if( stored.m_ids[ at ] == element.m_id )
					read_fields( stored.m_fields[ at ], table( entry ), entry.m_places[ index ],
					             entry.m_values[ index ] );
			}
		}

		// then the config's older values, and show it.
		const bool moved = m_migrating && migrate( entry, old_default );
		m_elements.push_back( entry );
		apply( m_elements.back( ) );

		if( moved )
			save_file( );

		if( !element.m_source.empty( ) )
			tell_mods( );

		return true;
	}

	void HudRegistry::tell_mods( ) const {
		if( m_mods_listener )
			m_mods_listener( m_mods_context );
	}

	// each layout's hud.<layout>.<id>, the per-mode values before
	// hud_layouts.json; an element without them may still have the
	// single layout's.
	bool HudRegistry::migrate( entry_t& entry, const layout_t* old_default ) {
		const hud_element_t& element = entry.m_element;
		bool                 moved{ };

		for( std::size_t index = 0; index < layout_count; ++index ) {
			// did the player have one for this layout?
			const std::string name = std::string{ "hud." } + layout_name( static_cast< layout_id_t >( index ) ) + "." +
			                         element.m_id;

			const setting_id_t setting = old_text( *m_config, name,
			                                       "An element's place in one layout, before hud_layouts.json." );
			if( setting == invalid_setting || !m_config->text( setting )[ 0 ] )
				continue;

			// move it in; the setting goes once the file is written.
			placement_t     place  = entry.m_places[ index ];
			option_values_t values = entry.m_values[ index ];
			if( parse_setting( m_config->text( setting ), table( entry ), place, values ) ) {
				save( entry, static_cast< layout_id_t >( index ), place, values );
				moved = true;
			}

			m_moved.push_back( setting );
		}

		return migrate_single( entry, old_default ) || moved;
	}

	// the single layout's settings, from before the layouts.
	bool HudRegistry::migrate_single( entry_t& entry, const layout_t* old_default ) {
		const hud_element_t& element = entry.m_element;

		setting_info_t visible = single_setting( element, "_visible", setting_type_t::toggle );
		visible.m_default      = element.m_visible ? 1.0 : 0.0;

		setting_info_t anchor = single_setting( element, "_anchor", setting_type_t::choice );
		anchor.m_default_text = anchor_name( element.m_anchor );
		anchor.m_choices      = anchor_choices( );
		anchor.m_choice_count = anchor_count;

		// registered only to read what the config has for them.
		const setting_id_t visible_id = find_or_add_old( *m_config, visible );
		const setting_id_t anchor_id  = find_or_add_old( *m_config, anchor );
		const setting_id_t x_id       = find_or_add_old( *m_config, single_offset( element, "_x", element.m_x ) );
		const setting_id_t y_id       = find_or_add_old( *m_config, single_offset( element, "_y", element.m_y ) );

		for( const setting_id_t id : { visible_id, anchor_id, x_id, y_id } ) {
			if( id == invalid_setting )
				return false;
		}

		layout_t place{ anchor_t::top_left, m_config->decimal( x_id ), m_config->decimal( y_id ) };
		anchor_named( m_config->text( anchor_id ), place.m_anchor );
		const bool shown = m_config->toggle( visible_id );

		// an older default place (before anchors) is no placement of the player's.
		const layout_t now_default    = default_layout( element );
		const bool     at_default     = same_placement( { place, true }, { now_default, true } );
		const bool     at_old_default = old_default && place.m_anchor != element.m_anchor &&
		                            same_placement( { place, true }, { *old_default, true } );
		const bool moved = !at_default && !at_old_default;

		if( !moved && shown == element.m_visible )
			return false;

		// into every layout, but hidden where the element is wrong for it.
		for( std::size_t index = 0; index < layout_count; ++index ) {
			const auto layout  = static_cast< layout_id_t >( index );
			const bool allowed = ( element.m_hidden_in & layout_bit( layout ) ) == 0;
			save( entry, layout, { moved ? place : now_default, shown && allowed }, entry.m_values[ index ] );
		}

		for( const setting_id_t id : { visible_id, anchor_id, x_id, y_id } )
			m_moved.push_back( id );

		return true;
	}

	// each layout's hud_name.<layout>, its name before hud_layouts.json.
	void HudRegistry::migrate_names( ) {
		for( std::size_t index = 0; index < layout_count; ++index ) {
			const std::string name = std::string{ "hud_name." } + layout_name( static_cast< layout_id_t >( index ) );

			const setting_id_t setting = old_text( *m_config, name, "A HUD layout's name, before hud_layouts.json." );
			if( setting == invalid_setting || !m_config->text( setting )[ 0 ] )
				continue;

			set_name( static_cast< layout_id_t >( index ), m_config->text( setting ) );
			m_moved.push_back( setting );
		}
	}

	const std::string& HudRegistry::name( layout_id_t layout ) const noexcept {
		static const std::string none;

		const auto index = static_cast< std::size_t >( layout );
		return index < layout_count ? m_names[ index ] : none;
	}

	void HudRegistry::set_name( layout_id_t layout, const std::string& name ) {
		const auto index = static_cast< std::size_t >( layout );
		if( index >= layout_count || m_names[ index ] == name )
			return;

		m_names[ index ] = name;
		m_dirty          = true;
	}

	void HudRegistry::moved( setting_id_t setting ) {
		if( setting != invalid_setting )
			m_moved.push_back( setting );
	}

	json::value_t HudRegistry::changed_fields( const entry_t& entry, std::size_t layout ) const {
		const placement_t fallback = default_placement( entry.m_element, static_cast< layout_id_t >( layout ) );
		return element_fields( entry.m_places[ layout ], fallback, table( entry ), entry.m_values[ layout ] );
	}

	// an element's fields into what the file keeps for it, so a write after
	// it goes (a mod unloaded) still has them.
	void HudRegistry::store( const entry_t& entry ) {
		for( std::size_t index = 0; index < layout_count; ++index ) {
			stored_layout_t&    stored = m_stored[ index ];
			const json::value_t fields = changed_fields( entry, index );

			// where the file has it already.
			std::size_t at = 0;
			while( at < stored.m_ids.size( ) && stored.m_ids[ at ] != entry.m_element.m_id )
				++at;

			// a new one only when there is something to keep.
			if( at == stored.m_ids.size( ) ) {
				if( fields.m_items.empty( ) )
					continue;

				stored.m_ids.push_back( entry.m_element.m_id );
				stored.m_fields.emplace_back( );
			}

			stored.m_fields[ at ] = fields;
		}
	}

	void HudRegistry::collect( std::size_t index, stored_layout_t& layout ) const {
		layout.m_name = m_names[ index ];

		// the elements here in the order added; one at its defaults is left out.
		for( const entry_t& entry : m_elements ) {
			json::value_t fields = changed_fields( entry, index );
			if( fields.m_items.empty( ) )
				continue;

			layout.m_ids.push_back( entry.m_element.m_id );
			layout.m_fields.push_back( std::move( fields ) );
		}

		// then the ones kept for elements that aren't here now.
		const stored_layout_t& stored = m_stored[ index ];
		for( std::size_t at = 0; at < stored.m_ids.size( ); ++at ) {
			const bool added = std::any_of( m_elements.begin( ), m_elements.end( ), [ & ]( const entry_t& entry ) {
				return entry.m_element.m_id == stored.m_ids[ at ];
			} );

			if( added || stored.m_fields[ at ].m_items.empty( ) )
				continue;

			layout.m_ids.push_back( stored.m_ids[ at ] );
			layout.m_fields.push_back( stored.m_fields[ at ] );
		}
	}

	bool HudRegistry::save_file( ) {
		// one that is there but couldn't be read isn't written over.
		if( m_locked )
			return false;

		if( !m_folder.empty( ) ) {
			// is there anything to write?
			if( m_file && !m_dirty && m_moved.empty( ) )
				return true;

			stored_layouts_t layouts{ };

			for( std::size_t index = 0; index < layout_count; ++index )
				collect( index, layouts[ index ] );

			if( !write_file_durable( m_folder + "/" + layouts_file_name, write_layouts( layouts ) ) )
				return false;

			m_file = true;
		}

		m_dirty = false;

		// what moved in is in the file now.
		for( const setting_id_t setting : m_moved )
			m_config->reset( setting );

		m_moved.clear( );
		return true;
	}

	bool HudRegistry::remove_element( const char* id ) {
		for( auto it = m_elements.begin( ); it != m_elements.end( ); ++it ) {
			if( !id || it->m_element.m_id != id )
				continue;

			// what the player set for it stays in the file.
			const bool from_mod = !it->m_element.m_source.empty( );
			store( *it );
			m_ui->remove_hud_element( id );
			m_elements.erase( it );

			if( from_mod )
				tell_mods( );

			return true;
		}

		return false;
	}

	bool HudRegistry::allowed( const entry_t& entry, layout_id_t layout ) noexcept {
		return !entry.m_element.m_practice_only || layout == layout_id_t::practice;
	}

	bool HudRegistry::shown( const entry_t& entry, layout_id_t layout ) const noexcept {
		const bool held    = entry.m_held && !m_editing;
		const bool covered = m_covered && !m_editing;
		if( away( ) || covered || held || !allowed( entry, layout ) )
			return false;

		return entry.m_places[ static_cast< std::size_t >( layout ) ].m_visible;
	}

	void HudRegistry::show( std::size_t index, const layout_t& layout, bool visible ) {
		if( index >= m_elements.size( ) )
			return;

		// the UI takes the anchor point's place on the screen, which a
		// layout inside the screen keeps in [0, 1].
		const char* id = m_elements[ index ].m_element.m_id.c_str( );
		const float x  = anchor_x( layout.m_anchor );
		const float y  = anchor_y( layout.m_anchor );

		// one at the bottom edge moves up while the playback bar shows, one in the top right corner down while the
		// game's connection warning does.
		const float up   = slides_up( layout ) ? playback_lift * m_lift.m_share : 0.0f;
		const float down = slides_down( layout ) ? warning_drop * m_drop.m_share : 0.0f;
		m_ui->set_hud_element_anchor( id, x, y );

		m_ui->set_hud_element_position( id, screen_x( layout ), std::clamp( y + layout.m_y - up + down, 0.0f, 1.0f ) );
		m_ui->set_hud_element_visible( id, visible );
		style( m_elements[ index ] );
	}

	void HudRegistry::style_in_ui( const entry_t& entry ) const {
		const option_values_t& values = entry.m_applied;
		m_ui->set_hud_element_style( entry.m_element.m_id.c_str( ), m_scale * scale_of( values ), opacity_of( values ),
		                             panel_of( values ) );
	}

	void HudRegistry::set_scale( float scale ) {
		if( scale == m_scale )
			return;

		m_scale = scale;

		for( const entry_t& entry : m_elements ) {
			if( entry.m_styled )
				style_in_ui( entry );
		}
	}

	// the element's options in the layout shown, handed over only when they
	// changed: the common ones to the UI, which styles any element's document,
	// and all of them to the element's own m_apply.
	void HudRegistry::style( entry_t& entry ) {
		const option_values_t& values = entry.m_values[ static_cast< std::size_t >( m_layout ) ];
		if( entry.m_styled && entry.m_applied == values )
			return;

		// did one of the common ones change?
		const bool common = !entry.m_styled || !std::equal( values.begin( ), values.begin( ) + common_option_count,
		                                                    entry.m_applied.begin( ) );
		entry.m_styled    = true;
		entry.m_applied   = values;
		const char* id    = entry.m_element.m_id.c_str( );

		// hand them over.
		if( common )
			style_in_ui( entry );

		if( entry.m_element.m_apply )
			entry.m_element.m_apply( entry.m_element.m_apply_context, id, values );
	}

	void HudRegistry::apply( entry_t& entry ) {
		const std::size_t index = static_cast< std::size_t >( &entry - m_elements.data( ) );
		show( index, entry.m_places[ static_cast< std::size_t >( m_layout ) ].m_layout, shown( entry, m_layout ) );
	}

	void HudRegistry::apply( ) {
		m_switching = false;

		for( entry_t& entry : m_elements )
			apply( entry );
	}

	void HudRegistry::select( layout_id_t layout, double now, bool fade ) {
		if( static_cast< std::size_t >( layout ) >= layout_count )
			return;

		const layout_id_t from = m_layout;
		m_layout               = layout;

		if( from != layout )
			tell_mods( );

		if( !fade || away( ) ) {
			apply( );
			return;
		}

		// the first half: what goes, moves or looks different fades out where
		// it is; the rest waits for tick( ), so nothing jumps.
		bool waiting = m_switching;

		for( const entry_t& entry : m_elements ) {
			const placement_t& before_place = entry.m_places[ static_cast< std::size_t >( from ) ];
			const placement_t& after_place  = entry.m_places[ static_cast< std::size_t >( layout ) ];
			const bool         before       = shown( entry, from );
			const bool         after        = shown( entry, layout );

			// does it look the same in both?
			const bool moved = !same_placement( { before_place.m_layout, true }, { after_place.m_layout, true } ) ||
			                   entry.m_values[ static_cast< std::size_t >( from ) ] !=
			                       entry.m_values[ static_cast< std::size_t >( layout ) ];
			if( before && ( !after || moved ) )
				m_ui->set_hud_element_visible( entry.m_element.m_id.c_str( ), false );

			waiting = waiting || ( after && ( !before || moved ) );
		}

		// the second half, once those are gone.
		m_switching = waiting;
		m_switch_at = now + screen_fade_seconds;
	}

	void HudRegistry::tick( double now ) {
		if( m_switching && now >= m_switch_at )
			apply( );

		if( sliding( ) )
			step_slides( now );
	}

	void HudRegistry::slide_t::head( bool out ) noexcept {
		if( out == m_out )
			return;

		m_out     = out;
		m_moving  = true;
		m_started = false;
	}

	void HudRegistry::slide_t::step( double now ) noexcept {
		if( !m_started ) {
			m_started = true;
			m_tween.tween( m_out ? 1.0f : 0.0f, now );
		}

		m_share  = m_tween.opacity( now );
		m_moving = !m_tween.done( now );
	}

	// the slides' next step: only the elements of the ones on their way
	// move, and nothing once they arrived.
	void HudRegistry::step_slides( double now ) {
		const bool lifting  = m_lift.m_moving;
		const bool lowering = m_drop.m_moving;

		if( lifting )
			m_lift.step( now );

		if( lowering )
			m_drop.step( now );

		// a layout switch places every element itself when it ends.
		if( !m_ui || m_switching )
			return;

		for( entry_t& entry : m_elements ) {
			const layout_t& place = entry.m_places[ static_cast< std::size_t >( m_layout ) ].m_layout;
			if( ( lifting && slides_up( place ) ) || ( lowering && slides_down( place ) ) )
				apply( entry );
		}
	}

	const hud_element_t* HudRegistry::element( std::size_t index ) const noexcept {
		return index < m_elements.size( ) ? &m_elements[ index ].m_element : nullptr;
	}

	placement_t HudRegistry::placement( std::size_t index, layout_id_t layout ) const noexcept {
		if( index >= m_elements.size( ) || static_cast< std::size_t >( layout ) >= layout_count )
			return { };

		// a practice-only element is hidden in another layout, whatever its setting says.
		const entry_t& entry = m_elements[ index ];
		placement_t    place = entry.m_places[ static_cast< std::size_t >( layout ) ];
		place.m_visible      = place.m_visible && allowed( entry, layout );

		return place;
	}

	layout_t HudRegistry::layout( std::size_t index ) const noexcept {
		return placement( index, m_layout ).m_layout;
	}

	bool HudRegistry::visible( std::size_t index ) const noexcept {
		if( index >= m_elements.size( ) )
			return false;

		const entry_t& entry = m_elements[ index ];
		return entry.m_places[ static_cast< std::size_t >( m_layout ) ].m_visible && allowed( entry, m_layout );
	}

	bool HudRegistry::layout_shows( const char* id ) const noexcept {
		std::size_t index = 0;
		while( index < m_elements.size( ) && m_elements[ index ].m_element.m_id != id )
			++index;

		return visible( index );
	}

	bool HudRegistry::drawn( std::size_t index ) const noexcept {
		return index < m_elements.size( ) && shown( m_elements[ index ], m_layout );
	}

	bool HudRegistry::shows_mods( ) const noexcept {
		return std::any_of( m_elements.begin( ), m_elements.end( ), [ this ]( const entry_t& entry ) {
			return !entry.m_element.m_source.empty( ) && shown( entry, m_layout );
		} );
	}

	// kept here for save_file( ), and shown when it is the layout shown.
	void HudRegistry::save( entry_t& entry, layout_id_t layout, const placement_t& placement,
	                        const option_values_t& values ) {
		const auto index = static_cast< std::size_t >( layout );
		const bool same  = same_placement( entry.m_places[ index ], placement ) && entry.m_values[ index ] == values;

		m_dirty                 = m_dirty || !same;
		entry.m_places[ index ] = placement;
		entry.m_values[ index ] = values;

		// one still being added isn't in the list yet, and add( ) shows it.
		const bool listed = !m_elements.empty( ) && &entry >= m_elements.data( ) &&
		                    &entry < m_elements.data( ) + m_elements.size( );

		if( !listed || layout != m_layout )
			return;

		if( !m_switching )
			apply( entry );

		if( !same && !entry.m_element.m_source.empty( ) )
			tell_mods( );
	}

	bool HudRegistry::set_placement( std::size_t index, layout_id_t layout, const placement_t& placement ) {
		if( index >= m_elements.size( ) || static_cast< std::size_t >( layout ) >= layout_count )
			return false;

		// a known anchor, and no farther from it than the screen is large.
		const layout_t& place = placement.m_layout;
		if( !anchor_name( place.m_anchor ) || std::fabs( place.m_x ) > 1.0f || std::fabs( place.m_y ) > 1.0f )
			return false;

		entry_t& entry = m_elements[ index ];
		if( placement.m_visible && !allowed( entry, layout ) )
			return false;

		save( entry, layout, placement, entry.m_values[ static_cast< std::size_t >( layout ) ] );
		return true;
	}

	option_table_t HudRegistry::options( std::size_t index ) const noexcept {
		return index < m_elements.size( ) ? table( m_elements[ index ] ) : option_table_t{ };
	}

	option_values_t HudRegistry::applied( std::size_t index ) const noexcept {
		return index < m_elements.size( ) ? m_elements[ index ].m_applied : default_values( { } );
	}

	option_values_t HudRegistry::values( std::size_t index ) const noexcept {
		return values( index, m_layout );
	}

	option_values_t HudRegistry::values( std::size_t index, layout_id_t layout ) const noexcept {
		if( index >= m_elements.size( ) || static_cast< std::size_t >( layout ) >= layout_count )
			return default_values( { } );

		return m_elements[ index ].m_values[ static_cast< std::size_t >( layout ) ];
	}

	bool HudRegistry::set_values( std::size_t index, layout_id_t layout, const option_values_t& values ) {
		if( index >= m_elements.size( ) || static_cast< std::size_t >( layout ) >= layout_count )
			return false;

		// every value has to be one its option takes.
		entry_t&             entry = m_elements[ index ];
		const option_table_t own   = table( entry );
		for( std::size_t option = 0; option < own.count( ); ++option ) {
			if( !valid_value( *own.at( option ), values[ option ] ) )
				return false;
		}

		save( entry, layout, entry.m_places[ static_cast< std::size_t >( layout ) ], values );
		return true;
	}

	bool HudRegistry::set_value( std::size_t index, std::size_t option, std::int32_t value ) {
		if( index >= m_elements.size( ) || option >= table( m_elements[ index ] ).count( ) )
			return false;

		option_values_t changed = values( index );
		changed[ option ]       = value;

		return set_values( index, m_layout, changed );
	}

	bool HudRegistry::set_layout( std::size_t index, const layout_t& layout ) {
		return set_placement( index, m_layout, { layout, visible( index ) } );
	}

	bool HudRegistry::set_visible( std::size_t index, bool visible ) {
		return set_placement( index, m_layout, { layout( index ), visible } );
	}

	void HudRegistry::reset( std::size_t index ) {
		reset( index, m_layout );
	}

	void HudRegistry::reset( std::size_t index, layout_id_t layout ) {
		if( index >= m_elements.size( ) || static_cast< std::size_t >( layout ) >= layout_count )
			return;

		entry_t& entry = m_elements[ index ];
		save( entry, layout, default_placement( entry.m_element, layout ), default_values( table( entry ) ) );
	}

	void HudRegistry::set_away( bool away ) {
		if( away == m_away )
			return;

		m_away = away;

		if( m_ui )
			apply( );

		tell_mods( );
	}

	void HudRegistry::set_covered( bool covered ) {
		if( covered == m_covered )
			return;

		m_covered = covered;

		if( m_ui )
			apply( );

		tell_mods( );
	}

	void HudRegistry::set_lifted( bool lifted ) {
		m_lift.head( lifted );
	}

	void HudRegistry::set_lowered( bool lowered ) {
		m_drop.head( lowered );
	}

	void HudRegistry::hold( const char* id, bool held ) {
		for( entry_t& entry : m_elements ) {
			if( !id || entry.m_element.m_id != id || entry.m_held == held )
				continue;

			entry.m_held = held;

			if( !m_switching )
				apply( entry );
		}
	}

	void HudRegistry::set_editing( bool editing ) {
		m_editing = editing;

		// the hidden ones come back for the editor.
		if( m_away || m_covered )
			tell_mods( );
	}
}
