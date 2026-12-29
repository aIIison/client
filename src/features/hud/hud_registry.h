#pragma once

#include "config.h"
#include "hud_layout.h"
#include "hud_layouts_file.h"
#include "hud_options.h"
#include "screen_fade.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the HUD's elements, the client's own and the mods': where each one is in every layout, whether it
// shows and its options, read from and written to hud_layouts.json. What an element says is its
// owner's; the client's own are in hud.h.
namespace p2sr::hud {
	// how far the client's elements sit in from the screen's edges: 2.5% of the width and 40 of 900 pixels
	// (safe_margin_share), each anchored to the corner or edge it sits at. A feature's own element in a corner uses
	// them too, so it lines up with the built-in ones.
	inline constexpr float margin_x{ 0.025f };
	inline constexpr float margin_y{ 0.044f };

	// shows an element's own options: its values in the layout shown (the
	// common ones first, hud_options.h, which the registry applies through
	// the UI). the id is the element's.
	using options_fn_t = void ( * )( void* context, const char* id, const option_values_t& values );

	// one element: an RML document drawn over gameplay. Its values come from
	// whatever data models it binds (the client's "hud" model, or a mod's own).
	struct hud_element_t {
		std::string m_id;        // snake_case; its key in each layout of hud_layouts.json (HudRegistry)
		std::string m_document;  // RML path, relative to the UI folder or absolute
		std::string m_label;     // shown in the HUD editor
		float       m_x{ };      // default offset from the anchor, fractions of the screen
		float       m_y{ };
		bool        m_visible{ true };

		// the default anchor: the screen point the element stays attached to as it grows or shrinks. an element at the
		// right edge grows to the left only when it is anchored there. top left (m_x and m_y its top-left corner) for
		// a mod's element, as the mod API places them.
		anchor_t m_anchor{ anchor_t::top_left };

		// the layouts it is wrong for (layout_bit): hidden there by default,
		// and when a single layout is moved into the layouts. none for a mod's.
		std::uint32_t m_hidden_in{ };

		// its own options (valid_options), listed under the common ones in
		// the editor's options panel; none for a mod's.
		const option_t* m_options{ };
		std::size_t     m_option_count{ };

		// called whenever its values in the layout shown changed, and once when it is added; null for an element
		// without options of its own (a mod's). the common ones (size, opacity, background) need no help from it: the
		// registry applies them to every element through Ui::set_hud_element_style.
		options_fn_t m_apply{ };
		void*        m_apply_context{ };

		// who adds it, the group the editor's picker lists it under:
		// empty for the client's own, else the mod's name.
		std::string m_source{ };

		// shown only in the practice layout, so never in Run mode: the
		// other layouts read it as hidden and refuse to show it, and the
		// editor's picker lists it only while the practice layout is edited.
		bool m_practice_only{ };

		// for an element that is hidden while it has nothing to show: it shows an example while the HUD editor is
		// open, and goes back to itself after. null for one that always has something.
		void ( *m_show_sample )( void* context, bool on ){ };
		void* m_sample_context{ };
	};

	// an element's default place: its default anchor and offset.
	inline layout_t default_layout( const hud_element_t& element ) noexcept {
		return { element.m_anchor, element.m_x, element.m_y };
	}

	// an element's default in one layout.
	inline placement_t default_placement( const hud_element_t& element, layout_id_t layout ) noexcept {
		return { default_layout( element ), element.m_visible && ( element.m_hidden_in & layout_bit( layout ) ) == 0 };
	}

	// the elements with their placement in each layout, kept in <user data>/hud_layouts.json (hud_layouts_file.h) with
	// each layout's name. the file is read at install and written by save_file( ), which the editor's Done and Cancel
	// call. nothing here runs per frame but tick( ), and that only during a switch or while the lift moves.
	class HudRegistry {
	public:
		HudRegistry( ) = default;
		~HudRegistry( );
		HudRegistry( const HudRegistry& )            = delete;
		HudRegistry& operator=( const HudRegistry& ) = delete;

		// reads the layouts from folder's hud_layouts.json; without a folder they are never written. without the file
		// the config's older values move in once (migrating( )): hud.<layout>.<id> and hud_name.<layout>, and from
		// before those the single layout's hud_<id>_visible, _anchor, _x and _y. without a config nothing moves.
		void install( Ui& ui, Config* config, const char* folder = nullptr );

		// writes what changed first.
		void remove( );

		// false for a bad id, an id already taken, or a document the UI refused. while migrating( ) the element's
		// values from the config move in, and the file is written unless writes are held. a single layout's place
		// equal to its default or to old_default (an older default) isn't the player's and doesn't move.
		bool add( const hud_element_t& element, const layout_t* old_default = nullptr );
		bool remove_element( const char* id );

		// the selected layout's placements, for one element or all.
		void apply( );

		std::size_t count( ) const noexcept {
			return m_elements.size( );
		}

		// where this element is, count( ) for nowhere.
		std::size_t find( const char* id ) const noexcept;

		// the layout shown, which the index functions below read and edit.
		layout_id_t selected( ) const noexcept {
			return m_layout;
		}

		// shows another layout. with fade, the elements that go or move fade out, and screen_fade_seconds later (tick(
		// )) every element takes its new place, the ones that come or moved fading in; without, all at once (a hidden
		// HUD).
		void select( layout_id_t layout, double now, bool fade );

		// a switch is waiting for its second half.
		bool switching( ) const noexcept {
			return m_switching;
		}

		// the lift (set_lifted) or the drop (set_lowered) is on its way.
		bool sliding( ) const noexcept {
			return m_lift.m_moving || m_drop.m_moving;
		}

		// while switching( ): ends the switch once its time came. while
		// sliding( ): the elements that slide move one step on.
		void tick( double now );

		// the HUD layout editor's view of the selected layout, by index in
		// the order elements were added (mods' elements included). an index
		// past count( ) reads the defaults and changes nothing.
		const hud_element_t* element( std::size_t index ) const noexcept;
		layout_t             layout( std::size_t index ) const noexcept;
		bool                 visible( std::size_t index ) const noexcept;
		bool                 layout_shows( const char* id ) const noexcept;

		// drawn now: visible, and neither held hidden (hold) nor away.
		bool drawn( std::size_t index ) const noexcept;

		// saved in the element's setting for the selected layout (kept here
		// without a config) and shown. false for a bad index or an offset
		// the settings refuse.
		bool set_layout( std::size_t index, const layout_t& layout );
		bool set_visible( std::size_t index, bool visible );

		// any layout's placement, for the editor's Cancel.
		placement_t placement( std::size_t index, layout_id_t layout ) const noexcept;
		bool        set_placement( std::size_t index, layout_id_t layout, const placement_t& placement );

		// the element's options: its table, and its values in the
		// selected layout or any. an index past count( ) has no options.
		option_table_t  options( std::size_t index ) const noexcept;
		option_values_t values( std::size_t index ) const noexcept;
		option_values_t values( std::size_t index, layout_id_t layout ) const noexcept;

		// what the UI's style and the element's m_apply were last handed: the
		// values shown, the defaults for a bad index.
		option_values_t applied( std::size_t index ) const noexcept;

		// one option in the selected layout, saved like a placement and
		// shown; or every value in any layout, for the editor's Cancel.
		// false for a bad index or a value the option doesn't take.
		bool set_value( std::size_t index, std::size_t option, std::int32_t value );
		bool set_values( std::size_t index, layout_id_t layout, const option_values_t& values );

		// every element's scale, on top of its own size option: 1 as they are.
		void set_scale( float scale );

		float scale( ) const noexcept {
			return m_scale;
		}

		// the element's place, visibility and options in the selected layout,
		// or in any, back to that layout's defaults.
		void reset( std::size_t index );
		void reset( std::size_t index, layout_id_t layout );

		// shown without saving, while the editor drags an element; apply( )
		// puts the saved state back.
		void show( std::size_t index, const layout_t& layout, bool visible );

		// every element faded out, whatever the layout says, and back in (a
		// demo's hidden UI).
		void set_away( bool away );

		// the same while the pause menu stands over the level.
		void set_covered( bool covered );

		// are they out now? never while the HUD editor is open.
		bool away( ) const noexcept {
			return m_away && !m_samples;
		}

		// the elements at the bottom edge move up, clear of the demo playback bar while it shows, or back in their
		// places once it is hidden. the move starts at the next tick( ) and tweens over screen_fade_seconds, eased
		// out, from wherever they are.
		void set_lifted( bool lifted );

		bool lifted( ) const noexcept {
			return m_lift.m_out;
		}

		// how far up they are now: 0 in their places, 1 clear of the bar.
		float lift( ) const noexcept {
			return m_lift.m_share;
		}

		// the same for the elements in the top right corner: they move down, clear of the game's own connection
		// warning (docs/re/coop.md, "Connection warning") while it shows.
		void set_lowered( bool lowered );

		bool lowered( ) const noexcept {
			return m_drop.m_out;
		}

		float drop( ) const noexcept {
			return m_drop.m_share;
		}

		// an element kept hidden whatever the layout says, while its owner
		// has nothing to show (the fullgame timer while it is off).
		void hold( const char* id, bool held );

		// the HUD editor opens or closes: every element with nothing of its own shows an example meanwhile, and only the
		// layout hides one, neither hold nor set_away. what is on screen follows with the next select( ) or apply( ).
		void show_samples( bool on );

		// a layout's name, the one it is shared under; "" for none.
		const std::string& name( layout_id_t layout ) const noexcept;
		void               set_name( layout_id_t layout, const std::string& name );

		// writes hud_layouts.json when something changed since the last write
		// or the file is missing; false when the write failed. the config's
		// old values that moved in go back to their defaults once written.
		bool save_file( );

		// the config's older values move in during this run (install).
		bool migrating( ) const noexcept {
			return m_migrating;
		}

		// while held, add( ) leaves the write to save_file( ) (the HUD's
		// install, which adds its elements at once); release writes.
		void hold_writes( bool held );

		// told when a mod's element may show elsewhere, or not any more: added, saved, another layout, or hidden with
		// the rest. a drag tells once, when it is dropped, and nothing tells per frame. null: nobody.
		void set_mods_listener( void ( *listener )( void* context ), void* context ) noexcept {
			m_mods_listener = listener;
			m_mods_context  = context;
		}

		// an old setting whose value moved in, reset once the file is written.
		void moved( setting_id_t setting );

	private:
		struct entry_t {
			hud_element_t m_element;

			// each layout's placement and options.
			placement_t     m_places[ layout_count ]{ };
			option_values_t m_values[ layout_count ]{ };
			bool            m_held{ };

			// what the UI's style and m_apply were last handed, so only a
			// change reaches them.
			option_values_t m_applied{ };
			bool            m_styled{ };
		};

		// elements on their way out of something's way, or back into their places.
		struct slide_t {
			bool          m_out{ };      // where they go: out of the way, or back
			bool          m_moving{ };   // not there yet
			bool          m_started{ };  // the tween runs, from the first step on
			screen_fade_t m_tween{ };
			float         m_share{ };  // how far they are now: 0 in their places, 1 out of the way

			void head( bool out ) noexcept;
			void step( double now ) noexcept;
		};

		option_table_t table( const entry_t& entry ) const noexcept {
			return { entry.m_element.m_options, entry.m_element.m_option_count };
		}

		void        apply( entry_t& entry );
		void        step_slides( double now );
		void        style( entry_t& entry );
		void        style_in_ui( const entry_t& entry ) const;
		bool        shown( const entry_t& entry, layout_id_t layout ) const noexcept;
		static bool allowed( const entry_t& entry, layout_id_t layout ) noexcept;
		bool        migrate( entry_t& entry, const layout_t* old_default );
		bool        migrate_single( entry_t& entry, const layout_t* old_default );
		void        migrate_names( );
		void        save( entry_t& entry, layout_id_t layout, const placement_t& placement, const option_values_t& values );
		void        store( const entry_t& entry );
		void        tell_mods( ) const;

		// what the file holds for an element in one layout: what differs from its defaults.
		json::value_t changed_fields( const entry_t& entry, std::size_t layout ) const;

		// one layout as the file holds it.
		void collect( std::size_t index, stored_layout_t& layout ) const;

		Ui*     m_ui{ };
		Config* m_config{ };

		// the file's folder ("" for none), what it holds for elements not
		// added (a mod's not loaded), each layout's name, and the config's
		// old values to reset once written.
		std::string                 m_folder;
		stored_layouts_t            m_stored{ };
		std::string                 m_names[ layout_count ];
		std::vector< setting_id_t > m_moved;
		bool                        m_dirty{ };
		bool                        m_file{ };
		bool                        m_locked{ };  // the file is there but couldn't be read: never written
		bool                        m_migrating{ };
		bool                        m_holding{ };

		layout_id_t            m_layout{ layout_id_t::challenge_mode };
		float                  m_scale{ 1.0f };
		bool                   m_switching{ };
		bool                   m_away{ };
		bool                   m_covered{ };
		bool                   m_samples{ };  // the HUD editor is open (show_samples)
		slide_t                m_lift{ };
		slide_t                m_drop{ };
		double                 m_switch_at{ };
		std::vector< entry_t > m_elements;

		void ( *m_mods_listener )( void* context ){ };
		void* m_mods_context{ };
	};
}
