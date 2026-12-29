#pragma once

#include "component.h"
#include "config.h"
#include "events.h"
#include "hud.h"
#include "hud_layout.h"
#include "hud_picker.h"
#include "screen_fade.h"
#include "hud/share_panel.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the HUD layout editor: the edited layout's elements, dragged into place over the game or the menu, with the selected
// one's options, the Add element picker (hud_picker.h) and the Share panel (share_panel.h). frames are listened to only
// while it is open, so it costs nothing otherwise. game thread only.
namespace p2sr::hud {
	// one element's frame as the editor's document binds it ({{ item.label }}). an element gets a frame when it first
	// shows while the editor is open and keeps it until the editor closes, so the frame fades out when the element is
	// hidden and in again when it comes back.
	struct editor_item_t {
		std::int32_t m_index;  // the element's index in the registry
		char         m_label[ 48 ];
		float        m_left;  // its box in screen pixels
		float        m_top;
		float        m_width;
		float        m_height;
		bool         m_shown;     // the edited layout shows the element
		bool         m_selected;  // the arrows move it
		bool         m_measured;  // the UI has laid it out, so it has a size
	};

	// the strip the editor's info bar takes at the top or bottom edge, in the screens' dp (ui_dp_ratio, the Interface
	// scale): the bar's height and its gap from the edge. On a screen up to editor_bar_wrap_dp wide (4:3, 5:4, a large
	// Interface scale) the bar takes two rows (the document's @media rule).
	inline constexpr float editor_bar_dp{ 103.0f };
	inline constexpr float editor_bar_wrapped_dp{ 159.0f };
	inline constexpr float editor_bar_wrap_dp{ 1580.0f };

	// the bar's strip in pixels on a screen of this size.
	float editor_bar_strip( float screen_width, float screen_height ) noexcept;

	// where the info bar goes: the top edge when the element (the
	// selected or dragged one; an empty box for none) reaches into the
	// bar's strip at the bottom and not into the top one, else the bottom.
	bool editor_bar_bottom( const box_t& element, float screen_width, float screen_height ) noexcept;

	// with nothing selected: the edge whose strip the boxes (the
	// elements shown) cover less of, the bottom when they cover both alike.
	bool editor_bar_bottom( const box_t* boxes, std::size_t count, float screen_width, float screen_height ) noexcept;

	// the resize handle at a box's bottom-right corner: size pixels
	// across (editor_handle_dp at the HUD's scale, ui_hud_dp_ratio, as the
	// frames are), centred on the corner; whether a press at x, y takes it.
	inline constexpr float editor_handle_dp{ 18.0f };
	bool                   editor_handle_hit( const box_t& box, float x, float y, float size ) noexcept;

	// one row of the options panel: an option of the selected element.
	struct editor_option_t {
		std::int32_t m_index;  // in the element's values (hud_options.h)

		// over the first row of a group (row_heading); else ""
		char         m_heading[ 16 ];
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
		bool         m_focused;  // the option last pressed or typed in: the panel scrolls it into view whole
	};

	// the options panel's side: the left edge when the element's middle is
	// in the right half of the screen, so the panel never covers it.
	bool editor_options_left( const box_t& element, float screen_width ) noexcept;

	// one guide line while dragging: vertical at x = position, else horizontal at y.
	struct editor_guide_t {
		bool  m_vertical;
		float m_position;
	};

	class HudEditor : public SelfAdding< HudEditor, Component > {
	public:
		static constexpr const char* screen_id  = "hud_editor";
		static constexpr const char* model_name = "hud_editor";
		static constexpr const char* document   = "screens/hud_editor/hud_editor.rml";

		// frames at once: elements shown past these show in the HUD without one.
		static constexpr std::size_t max_items{ 128 };

		// pixels an arrow key moves the selected element; ten with Shift.
		static constexpr float nudge_step{ 1.0f };
		static constexpr float nudge_step_large{ 10.0f };

		// an element's content size and the screen's in pixels; false while
		// it has none. Ui::hud_element_size unless a test sets its own.
		using measure_fn_t = bool ( * )( void* context, const char* id, float& width, float& height,
		                                 float& screen_width, float& screen_height );

		// called once the editor closed; saved is false after Cancel.
		using closed_fn_t = void ( * )( void* context, bool saved );

		struct sources_t {
			Ui*         m_ui;
			Events*     m_events;  // may be null: call refresh( ) every frame yourself
			Hud*        m_hud;
			const char* m_user_data;  // where shared files go; null: none
		};

		HudEditor( );
		~HudEditor( ) override;

		void install( ) override;

		bool install( const sources_t& sources );
		void remove( ) override;

		// opens over the HUD. closed( context, saved ) runs when it closes, to
		// bring back the screen that opened it. false when not installed or
		// the UI refused the screen.
		bool open( closed_fn_t closed = nullptr, void* context = nullptr );

		// from Settings, the pause menu or p2sr_hud_edit: the screens that would cover the HUD close while it is open, and
		// come back when it closes (hud_editor_client.cpp).
		bool edit_layout( );

		// keep the layouts and write them; or put back the ones from when it opened.
		void done( );
		void cancel( );

		// Escape and the bar's Cancel: closes at once when every layout is as it was when the editor opened, else asks
		// first (asking). done( ), cancel( ) and keep_editing( ) are the answers. nothing while dragging.
		void request_cancel( );
		void keep_editing( );

		bool asking( ) const noexcept {
			return m_asking;
		}

		bool showing( ) const noexcept {
			return m_open;
		}

		// the measure the editor uses instead of the UI's; null goes back to the UI.
		void set_measure( measure_fn_t measure, void* context ) noexcept {
			m_measure         = measure;
			m_measure_context = context;
		}

		// input, as the document hands it over: positions in screen pixels. press picks the topmost element under the
		// point (or none) and starts dragging it, or resizing it by the selected element's handle; a drag whose release
		// never came ends first. free is Alt, which turns snapping off.
		void press( float x, float y );
		void move( float x, float y, bool free );
		void release( float x, float y, bool free );

		// the arrows nudge the selected element, by ten pixels with Shift; Ctrl+Z is Undo, Enter Done and Escape Cancel.
		void key( std::int32_t key, bool shift, bool control = false );

		// an element by its index in the registry; one not shown selects none.
		void select( std::int32_t index );
		void reset_selected( );

		// shows or hides an element (its index in the registry) in the
		// edited layout, saved like a move. one shown is selected; false for
		// a bad index, while dragging, or when it already was so.
		bool set_shown( std::size_t index, bool shown );

		// Remove: hides the selected element.
		void remove_selected( );

		// puts back every layout and its name as they were before the last change, with the element then selected, up to
		// max_undo changes back. arrow presses in a row are one change, and so are one option's; an import is one once it
		// is kept. false with nothing to undo, while dragging and while the Share panel shows.
		static constexpr std::size_t max_undo{ 32 };
		bool                         undo( );

		bool can_undo( ) const noexcept {
			return m_can_undo;
		}

		// copies the selected element's place, visibility and options into
		// every other layout, so one setup serves all modes. false with no
		// selection or while dragging.
		bool apply_all( );

		// shows or hides an element in every layout, copying the edited layout's place and options when it is shown. A
		// practice-only element stays hidden in the layouts it isn't allowed in. false for a bad index or while
		// dragging.
		bool set_shown_all( std::size_t index, bool shown );

		// Edit all layouts: while on, every edit lands in every layout. a move or an option changes only that in the
		// others; their visibility and other options stay. a practice-only element stays hidden where it isn't
		// allowed. off again when the editor opens.
		void set_all_layouts( bool all );

		bool all_layouts( ) const noexcept {
			return m_all_layouts;
		}

		// Copy to all: every element's place, visibility and options in the
		// edited layout replace those in the other layouts. Cancel puts them
		// back. false while dragging.
		bool copy_to_all( );

		// the Add element picker beside the bar: open lists every element afresh with an empty search. Escape closes
		// it before anything else. while its search has the focus (searching) the keys are the field's; otherwise they
		// edit the elements as with it closed.
		void open_picker( );
		void close_picker( );
		void set_searching( bool focused ) noexcept {
			m_searching = focused;
		}

		void search( const char* query );
		void scroll_picker( std::int32_t rows );

		bool picker_open( ) const noexcept {
			return m_picker_open;
		}

		const ElementPicker& picker( ) const noexcept {
			return m_picker;
		}

		// every element of the edited layout (with all layouts, of every
		// layout) back to its defaults.
		void reset_all( );

		// the options panel: an option of the selected element (its index in the element's values) moved by steps
		// (number_steps.h), a number typed, a choice picked, or a toggle switched. nothing for an element without
		// options.
		void step_option( std::size_t option, double steps );
		void type_option( std::size_t option, const char* text );
		void set_option( std::size_t option, std::int32_t value );
		void pick_option( std::size_t option, std::int32_t choice );

		std::size_t option_count( ) const noexcept {
			return m_option_count;
		}

		const editor_option_t* options( ) const noexcept {
			return m_options.data( );
		}

		// an option pressed or its field focused: marked focused, so
		// the panel, which scrolls when it is taller than the screen allows,
		// scrolls it into view whole.
		void focus_option( std::size_t option );

		// counts selections: when it changes the panel scrolls back to its top.
		std::int32_t options_serial( ) const noexcept {
			return m_options_serial;
		}

		// the panel shows: an element is selected, nothing is dragged and the
		// bar isn't hidden, with the picker open or not.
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

		// the Share panel on the bar: export and import the edited layout.
		share::SharePanel& share_panel( ) noexcept {
			return m_share;
		}

		// a layout's name, as the registry keeps it; the layout's label
		// and " layout" when it has none.
		std::string layout_name_text( layout_id_t layout ) const;

		// the elements' sizes again from the UI, and the screen's; the frame
		// listener calls it while the editor is open.
		void refresh( );

		// the frames, in the order the elements first showed.
		std::size_t item_count( ) const noexcept {
			return m_item_count;
		}

		const editor_item_t* items( ) const noexcept {
			return m_items.data( );
		}

		// an element's frame by its index in the registry; null for none.
		const editor_item_t* item( std::size_t index ) const noexcept;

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

		// the drag is the resize handle's.
		bool resizing( ) const noexcept {
			return m_resizing;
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
		void press_edit( std::int32_t );  // its row's button
		void close_covering_screens( );
		void open_covered_screens( bool );

		// which screens it closed.
		bool m_reopen_menu{ };
		bool m_reopen_pause{ };
		bool m_reopen_settings{ };

		// hud_editor_edits.cpp: undo, showing and hiding, resetting, and copying between layouts.

		// an element in every layout.
		struct saved_t {
			std::string     m_id;
			placement_t     m_places[ layout_count ]{ };
			option_values_t m_values[ layout_count ]{ };
		};

		// every element in every layout, and the layouts' names: what Cancel and Undo put back.
		struct layouts_t {
			std::vector< saved_t > m_elements;
			std::string            m_names[ layout_count ];
		};

		// what the last change was, to fold a run of them into one undo step.
		enum class merge_t : std::uint8_t {
			none,
			nudge,
			option,
		};

		HudRegistry& registry( ) const noexcept {
			return m_sources.m_hud->registry( );
		}

		// the layouts as they are, and putting them back. elements go by their id, since a mod may have come or gone
		// since: find is null for one that wasn't there, and same_layouts leaves it out.
		void                  capture( layouts_t& layouts ) const;
		void                  restore( const layouts_t& layouts );
		static const saved_t* find( const layouts_t& layouts, const std::string& id ) noexcept;
		static bool           same_layouts( const layouts_t& a, const layouts_t& b ) noexcept;

		bool bind_model( );
		void bind_events( model_binder_t& bind );
		bool bind_share( );

		// the bar's events: the switch, and another layout picked.
		void toggle_all_layouts( );
		void on_pick_layout( std::int32_t layout );

		// hud_editor_input.cpp: the document's mouse and key events, their arguments read.
		void on_press( const char* const* arguments, std::size_t count );
		void on_move( const char* const* arguments, std::size_t count );
		void on_release( const char* const* arguments, std::size_t count );
		void on_key( const char* const* arguments, std::size_t count );
		void grab_handle( const box_t& box, float x, float y );

		// ends a drag, if there is one, as letting go of the mouse where it is now does.
		void let_go( );
		void resize_move( float x, float y, bool free );
		void select_next( );
		void nudge( float x, float y );

		// the shown boxes of every frame but this one, to snap to; how many there are.
		using boxes_t = std::array< box_t, max_items >;
		std::size_t other_boxes( std::size_t frame, boxes_t& others ) const noexcept;
		void        show_guides( const snap_t& snap ) noexcept;

		// the place that puts an element's box where it is, from the anchor nearest to it. back where it was, now, before
		// the last change or when the editor opened, it keeps the anchor it had there: that is no change.
		layout_t place_of( std::size_t index, const box_t& box ) const noexcept;

		// hud_editor_panels.cpp. list_elements: the picker's list for the layout
		// edited: every element but the practice-only ones outside the practice
		// layout.
		void bind_picker_events( model_binder_t& bind );
		void on_picker( const char* const* arguments, std::size_t count );
		void on_picker_searching( const char* const* arguments, std::size_t count );
		void on_picker_search( const char* const* arguments, std::size_t count );
		void on_picker_toggle( std::int32_t element );
		void on_picker_scroll( const char* const* arguments, std::size_t count );
		void bind_option_events( model_binder_t& bind );
		void on_option_focus( std::int32_t option );
		void on_option_step( const char* const* arguments, std::size_t count );
		void on_option_set( const char* const* arguments, std::size_t count );
		void on_option_pick( const char* const* arguments, std::size_t count );
		void describe_options( );
		void describe_picker( );
		void sync_picker( );
		void list_elements( );

		// after a change: the layouts before it become a step for Undo, unless nothing changed or the change goes on the
		// last one (the same option, or another nudge).
		void keep_undo( merge_t merge = merge_t::none, std::size_t option = 0 );

		// the next change is a step of its own.
		void seal( ) noexcept {
			m_merge = merge_t::none;
		}

		// after an element was shown or hidden: its frame, its switch in the picker and the selection follow.
		void shown_changed( std::size_t index, bool shown );

		void close( bool saved );
		void publish( );
		void describe( );
		void show_element( std::size_t index );

		// after a change: the element, or every one, shown again from the registry, its frame, the bar and the panels too.
		void show_again( std::size_t index );
		void show_all( );

		// with all layouts on: the element's place (not its visibility), or
		// one option's value, from the edited layout into the others; or the
		// element back to each layout's defaults.
		void spread_place( std::size_t index );
		void spread_option( std::size_t index, std::size_t option );
		void reset_element( std::size_t index );

		// the element's place, visibility and options from the edited layout
		// into the others; hidden where a practice-only element isn't allowed.
		void copy_element( std::size_t index );
		void commit( std::size_t index, const box_t& box, merge_t merge );
		void resize( std::size_t index, float scale_before );

		// frames for the elements shown that have none yet; true when any came. a registry that grew or shrank (a mod
		// came or went) starts every frame afresh. when every frame is taken, those of hidden elements go first
		// (compact).
		bool gather( );
		void compact( );

		// the frame at a slot as the UI measures its element now; item is what it becomes.
		void measure_item( std::size_t slot, editor_item_t& item, double now );

		// an element's frame, by its index in the registry; -1 for none.
		std::int32_t slot( std::size_t index ) const noexcept;

		// the selected element's, likewise.
		std::int32_t selected_slot( ) const noexcept;

		// a frame's box as shown, and where it goes; by the frame's slot.
		box_t item_box( std::size_t slot ) const noexcept;
		box_t target_box( std::size_t slot ) const noexcept;

		void on_frame( const frame_event_t& event );

		// the Share panel's actions (share::panel_actions_t).
		void share_name( std::string& name ) const;
		bool share_export( const std::string& name, std::string& payload, std::string& error ) const;
		bool share_preview( const std::string& payload, std::string& name, std::string& summary, std::string& error );
		bool share_keep( const std::string& name, std::string& error );
		void share_drop( );

		sources_t    m_sources{ };
		ui_model_t   m_model{ invalid_model };
		bool         m_installed{ };
		bool         m_open{ };
		measure_fn_t m_measure{ };
		void*        m_measure_context{ };
		closed_fn_t  m_closed{ };
		void*        m_closed_context{ };

		// the layouts when the editor opened, and as the last change left them.
		layouts_t m_saved;
		layouts_t m_now;

		// Undo's steps, oldest first, each with the element then selected.
		struct undo_t {
			layouts_t    m_layouts;
			std::int32_t m_selected{ -1 };
		};

		std::vector< undo_t > m_undo;
		merge_t               m_merge{ merge_t::none };
		std::size_t           m_merge_option{ };

		// the Share panel. while it previews an import, the elements aren't as in m_now.
		share::SharePanel m_share;
		bool              m_previewing{ };

		// the screen in pixels, from the last measure.
		float m_screen_width{ };
		float m_screen_height{ };

		// a drag: the grabbed element, where it was pressed, where the pointer is now and whether Alt is held, where in it
		// the pointer holds it, and its layout while it moves (saved on release).
		bool         m_dragging{ };
		std::int32_t m_selected{ -1 };
		float        m_press_x{ };
		float        m_press_y{ };
		float        m_pointer_x{ };
		float        m_pointer_y{ };
		bool         m_free{ };
		float        m_grab_x{ };
		float        m_grab_y{ };
		layout_t     m_live{ };

		// a resize: the element's box and size option when it started.
		bool         m_resizing{ };
		box_t        m_resize_from{ };
		std::int32_t m_resize_size{ };

		// each frame's slot by the element's index in the registry, -1 for
		// none; sized when the editor opens or the registry's count changes.
		std::vector< std::int32_t > m_slot_of;

		// each frame's size as shown: a new one tweens from the shown size in the time and easing the element's scale
		// does (screen_fade.h), so the frame stays on the element. width and height as the fade's values, and the size
		// the UI measured last.
		struct frame_size_t {
			screen_fade_t m_width;
			screen_fade_t m_height;
			float         m_measured_width;
			float         m_measured_height;
			float         m_scale;     // the element's own, last time
			bool          m_rescaled;  // it changed, and the UI hasn't measured it since
		};

		// m_sizes and m_items hold max_items from install( ) on, so the list
		// the document binds never moves and nothing grows while it is open.
		std::vector< frame_size_t > m_sizes;

		// bound values.
		std::vector< editor_item_t >               m_items;
		std::size_t                                m_item_count{ };
		std::array< editor_guide_t, max_guides >   m_guides{ };
		std::size_t                                m_guide_count{ };
		std::array< editor_option_t, max_options > m_options{ };
		std::size_t                                m_option_count{ };
		bool                                       m_options_shown{ };
		bool                                       m_options_left{ };
		std::int32_t                               m_options_serial{ };

		std::int32_t m_focused_option{ -1 };  // in the selected element's values; -1 for none
		bool         m_has_selection{ };
		bool         m_bar_bottom{ };
		bool         m_bar_hidden{ };
		bool         m_bar_passive{ };
		std::int32_t m_layout{ };         // layout_id_t: the one edited
		std::int32_t m_active_layout{ };  // layout_id_t: the one the mode uses
		bool         m_all_layouts{ };    // Edit all layouts: edits land in every layout
		bool         m_can_undo{ };
		bool         m_asking{ };  // Cancel's question shows on the bar
		char         m_selected_label[ 48 ]{ };
		char         m_selected_detail[ 64 ]{ };

		// the picker and its bound values.
		ElementPicker m_picker;
		bool          m_picker_open{ };
		bool          m_picker_shown{ };  // open, and neither the bar hidden nor an element dragged
		bool          m_searching{ };     // its search has the focus
		bool          m_picker_scrolls{ };
		bool          m_picker_empty{ };
		float         m_picker_thumb_top{ };
		float         m_picker_thumb_size{ 100.0f };
		char          m_picker_query[ 64 ]{ };
	};
}
