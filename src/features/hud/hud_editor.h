#pragma once

#include "config.h"
#include "events.h"
#include "hud.h"
#include "hud_layout.h"
#include "screen_fade.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the HUD layout editor (#189): every HUD element, the client's and mods',
// dragged into place over the game or the menu. Elements snap to the
// screen's edges, centre lines and safe margin and to each other, with
// guides for what they line up with (Alt drags freely); arrow keys nudge
// the selected one (Shift for ten pixels). The info bar keeps out of the
// way (#315): it fades out and lets clicks through while an element is
// dragged, moves to the bottom edge when the element it is about reaches
// into its strip at the top, and H hides and shows it. The document
// animates all of it with RCSS transitions (#331), so nothing here runs
// per frame for it. It opens on the layout the mode uses, and the picker
// on its bar edits any other (#336), marking the one in use. Each drop
// saves the element's anchor and offset (hud_layout.h) in the edited
// layout. The options panel (#500) beside the selected element sets its
// size, opacity and background and its own options, saved in the edited
// layout as they change. Done saves the config, Cancel puts back every
// layout as it was when the editor opened. While it is closed nothing of it runs: it
// listens to frames only while open. Everything on the game thread.
namespace p2sr::hud {
	// one element as the editor's document binds it ({{ item.label }}).
	struct editor_item_t {
		std::int32_t m_index;
		char         m_label[ 48 ];
		float        m_left;  // its box in screen pixels
		float        m_top;
		float        m_width;
		float        m_height;
		bool         m_visible;   // its setting; hidden ones show dimmed
		bool         m_shown;     // drawn in the editor: visible, or hidden ones are shown
		bool         m_selected;  // the arrows move it
		bool         m_measured;  // the UI has laid it out, so it has a size
	};

	// the strip the editor's info bar takes at the top or bottom edge, as a
	// share of the screen height: 64 pixels at the UI's 900-pixel design
	// height (ui_dp_ratio), the bar's height and its gap from the edge.
	inline constexpr float editor_bar_share{ 64.0f / 900.0f };

	// where the info bar goes: the bottom edge when the element (the
	// selected or dragged one; an empty box for none) reaches into the
	// bar's strip at the top, else the top.
	bool editor_bar_bottom( const box_t& element, float screen_height ) noexcept;

	// one row of the options panel: an option of the selected element.
	struct editor_option_t {
		std::int32_t m_index;          // in the element's values (hud_options.h)
		char         m_heading[ 16 ];  // "Look" over the common options, "Content" over the element's; else ""
		char         m_label[ 32 ];
		std::int32_t m_type;         // option_type_t
		bool         m_on;           // a toggle's value
		char         m_value[ 24 ];  // a number as shown: "120%"
		bool         m_lowest;       // a number at its minimum, or maximum
		bool         m_highest;
		std::int32_t m_choice;  // a choice's pick, and its choices' labels
		std::int32_t m_choice_count;
		char         m_choice_0[ 16 ];
		char         m_choice_1[ 16 ];
		char         m_choice_2[ 16 ];
		char         m_choice_3[ 16 ];
	};

	// the options panel's side: the left edge when the element's middle is
	// in the right half of the screen, so the panel never covers it.
	bool editor_options_left( const box_t& element, float screen_width ) noexcept;

	// one guide line while dragging: vertical at x = position, else horizontal at y.
	struct editor_guide_t {
		bool  m_vertical;
		float m_position;
	};

	class HudEditor {
	public:
		static constexpr const char* screen_id  = "hud_editor";
		static constexpr const char* model_name = "hud_editor";
		static constexpr const char* document   = "screens/hud_editor/hud_editor.rml";

		static constexpr std::size_t max_items{ 32 };

		// pixels an arrow key moves the selected element; ten with Shift.
		static constexpr float nudge_step{ 1.0f };
		static constexpr float nudge_step_large{ 10.0f };

		// an element's content size and the screen's in pixels; false while
		// it has none. Ui::hud_element_size unless a test sets its own.
		using measure_fn_t = bool ( * )( void* context, const char* id, float& width, float& height, float& screen_width, float& screen_height );

		// called once the editor closed; saved is false after Cancel.
		using closed_fn_t = void ( * )( void* context, bool saved );

		struct sources_t {
			Ui*     m_ui;
			Config* m_config;  // may be null: Done saves nothing
			Events* m_events;  // may be null: call refresh( ) every frame yourself
			Hud*    m_hud;
		};

		HudEditor( ) = default;
		~HudEditor( );
		HudEditor( const HudEditor& )            = delete;
		HudEditor& operator=( const HudEditor& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// opens over the HUD. closed( context, saved ) runs when it closes, to
		// bring back the screen that opened it. false when not installed or
		// the UI refused the screen.
		bool open( closed_fn_t closed = nullptr, void* context = nullptr );

		// keep the layout and save the config; or put back the one from when it opened.
		void done( );
		void cancel( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// the measure the editor uses instead of the UI's; null goes back to the UI.
		void set_measure( measure_fn_t measure, void* context ) noexcept {
			m_measure         = measure;
			m_measure_context = context;
		}

		// input, as the document hands it over: positions in screen pixels.
		// press picks the topmost element under the point (or none), and
		// starts dragging it; free is Alt, which turns snapping off.
		void press( float x, float y );
		void move( float x, float y, bool free );
		void release( float x, float y, bool free );
		void key( std::int32_t key, bool shift );
		void select( std::int32_t index );
		void set_show_hidden( bool show );
		void toggle_visible( );
		void reset_selected( );

		// every element of the edited layout back to its defaults.
		void reset_all( );

		// the options panel: an option of the selected element (its index in
		// the element's values) stepped by direction (-1 or +1), a choice
		// picked, or a toggle switched. nothing for an element without options.
		void step_option( std::size_t option, std::int32_t direction );
		void pick_option( std::size_t option, std::int32_t choice );

		std::size_t option_count( ) const noexcept {
			return m_option_count;
		}

		const editor_option_t* options( ) const noexcept {
			return m_options.data( );
		}

		// the panel shows: an element with options is selected, nothing is
		// dragged and the bar isn't hidden.
		bool options_shown( ) const noexcept {
			return m_options_shown;
		}

		// edit another layout: the HUD shows it, fading between the two.
		void pick_layout( layout_id_t layout );

		// the layout being edited.
		layout_id_t layout( ) const noexcept {
			return static_cast< layout_id_t >( m_layout );
		}

		// H: hides the info bar, or brings it back. a hint in a corner says how.
		void toggle_bar( );

		// the elements' sizes again from the UI, and the screen's; the frame
		// listener calls it while the editor is open.
		void refresh( );

		std::size_t item_count( ) const noexcept {
			return m_item_count;
		}

		const editor_item_t* items( ) const noexcept {
			return m_items.data( );
		}

		std::size_t guide_count( ) const noexcept {
			return m_guide_count;
		}

		const editor_guide_t* guides( ) const noexcept {
			return m_guides.data( );
		}

		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

		bool dragging( ) const noexcept {
			return m_dragging;
		}

		bool bar_hidden( ) const noexcept {
			return m_bar_hidden;
		}

		bool bar_bottom( ) const noexcept {
			return m_bar_bottom;
		}

		// faded out and letting clicks through: while dragging or hidden.
		bool bar_passive( ) const noexcept {
			return m_bar_passive;
		}

		// the screen in pixels as last measured; 0 before the first measure.
		float screen_width( ) const noexcept {
			return m_screen_width;
		}

		float screen_height( ) const noexcept {
			return m_screen_height;
		}

	private:
		// an element in every layout when the editor opened, for Cancel.
		struct saved_t {
			std::string     m_id;
			placement_t     m_places[ layout_count ]{ };
			option_values_t m_values[ layout_count ]{ };
		};

		HudRegistry& registry( ) const noexcept {
			return m_sources.m_hud->registry( );
		}

		void  close( bool saved );
		void  publish( );
		void  describe( );
		void  describe_options( );
		void  show_element( std::size_t index );
		void  commit( std::size_t index, const box_t& box );
		void  resize( std::size_t index, float scale_before );
		box_t item_box( std::size_t index ) const noexcept;
		box_t target_box( std::size_t index ) const noexcept;

		static void on_frame( void* context, const frame_event_t& event );

		sources_t    m_sources{ };
		ui_model_t   m_model{ invalid_model };
		bool         m_installed{ };
		bool         m_open{ };
		measure_fn_t m_measure{ };
		void*        m_measure_context{ };
		closed_fn_t  m_closed{ };
		void*        m_closed_context{ };

		std::vector< saved_t > m_saved;

		// the screen in pixels, from the last measure.
		float m_screen_width{ };
		float m_screen_height{ };

		// a drag: the grabbed element, where in it the pointer holds it, and
		// its layout while it moves (saved on release).
		bool         m_dragging{ };
		std::int32_t m_selected{ -1 };
		float        m_grab_x{ };
		float        m_grab_y{ };
		layout_t     m_live{ };

		// each frame's size as shown: a new one tweens from the shown size
		// in the time and easing the element's scale does (screen_fade.h),
		// so the frame stays on the element. width and height as the fade's
		// values, and the size the UI measured last.
		struct frame_size_t {
			screen_fade_t m_width;
			screen_fade_t m_height;
			float         m_measured_width;
			float         m_measured_height;
		};

		std::array< frame_size_t, max_items > m_sizes{ };

		// bound values.
		std::array< editor_item_t, max_items >     m_items{ };
		std::size_t                                m_item_count{ };
		std::array< editor_guide_t, max_guides >   m_guides{ };
		std::size_t                                m_guide_count{ };
		std::array< editor_option_t, max_options > m_options{ };
		std::size_t                                m_option_count{ };
		bool                                       m_options_shown{ };
		bool                                       m_options_left{ };
		bool                                       m_show_hidden{ true };
		bool                                       m_has_selection{ };
		bool                                       m_selected_visible{ };
		bool                                       m_bar_bottom{ };
		bool                                       m_bar_hidden{ };
		bool                                       m_bar_passive{ };
		std::int32_t                               m_layout{ };         // layout_id_t: the one edited
		std::int32_t                               m_active_layout{ };  // layout_id_t: the one the mode uses
		char                                       m_selected_label[ 48 ]{ };
		char                                       m_selected_detail[ 64 ]{ };
	};
}
