#pragma once

#include "config.h"
#include "crosshair_pictures.h"
#include "crosshair_shapes.h"
#include "events.h"
#include "ui.h"
#include "world/world_draw.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the custom crosshair and quickhud (rows custom_crosshair and
// custom_quickhud): CS:GO-style crosshair options (style, size, gap,
// thickness, outline, colour) and a quickhud whose sides show which portals
// are placed, drawn as screen rects in WorldDraw's crosshair layer while a
// map is shown. The stock dots and brackets are hidden by fixes/
// (Fixes::hide_stock_crosshair) while these draw. The options are settings
// in the Crosshair section, in groups (settings_layout.h), whose
// heading shows a live preview. Sizes are pixels and may be fractions of
// one, drawn smoothly or, with Point scaling, on whole pixels; the Scale
// with resolution toggle keeps them as they are (screen pixels) or
// makes them pixels of a resolution_height window, scaled with the window's
// height. Either can be a picture instead (crosshair_pictures.h),
// chosen in its style: a PNG file or a picture
// set from <user data>/crosshairs, drawn by a HUD document
// (screens/crosshair/crosshair_pictures.rml) centred on the screen, nearest
// pixel with Point scaling. A crosshair picture takes the colour, opacity
// and outline. The lists are scanned at install, when the heading's
// Open folder button is pressed and, while a row is on and Settings is open,
// once a second; a picture is loaded only when its choice changes. While a
// map is loaded what is in force stays: the client locks the
// Settings rows (FeatureSettings::lock_section) and the folder isn't listed
// again; a Run mode attempt keeps them, values by place included, across its
// maps. Shapes are built only when an option, the scale or the
// portals change: per frame it reads the scale and, with the quickhud on,
// the portal gun, and while both rows are off it does nothing but one
// branch. The portal indicator can be hidden altogether (its style
// hidden_choice), only while Custom portal indicator is on: nothing of it is
// drawn, the stock brackets are hidden too, and the portal gun isn't read.
// With the row off the stock brackets show whatever the style says. The
// settings before the one compact set are folded into these once, at install
// (crosshair_migration.h).
// In split screen (Solo Co-op) everything is per view: each
// robot's view draws its own crosshair and portal indicator, shapes or
// pictures, centred in that view, from its own robot's portal gun and its
// own HUD's answer to whether the game draws the crosshair. The shapes are
// built for each slot and kept to its view; the pictures get a row set for
// each view on the screen, placed from that view's centre. One settings set
// serves both views. Outside split screen one set, as before, with no view
// read. Game thread.
namespace p2sr::crosshair {
	// the options' settings (one compact set, in the layout's groups).
	// The style is a shape's id (crosshair_styles) or picture_prefix and a
	// picture's name; the portal indicator's style a shape's, hidden_choice,
	// or set_prefix and a picture set's name. Colours are #RRGGBB or
	// #RRGGBBAA; the sizes pixels, fractions allowed.
	inline constexpr const char* style_setting{ "crosshair_style" };
	inline constexpr const char* size_setting{ "crosshair_size" };
	inline constexpr const char* gap_setting{ "crosshair_gap" };
	inline constexpr const char* thickness_setting{ "crosshair_line_thickness" };
	inline constexpr const char* outline_setting{ "crosshair_outline" };
	inline constexpr const char* resolution_setting{ "crosshair_resolution_scale" };
	inline constexpr const char* scaling_setting{ "crosshair_scaling" };
	inline constexpr const char* colour_setting{ "crosshair_colour" };
	inline constexpr const char* quickhud_style_setting{ "quickhud_style" };
	inline constexpr const char* blue_setting{ "quickhud_blue" };
	inline constexpr const char* orange_setting{ "quickhud_orange" };

	// how many option settings there are.
	inline constexpr std::size_t option_count{ 11 };

	// the choices' ids the code reads.
	inline constexpr const char* picture_prefix{ "picture:" };
	inline constexpr const char* set_prefix{ "pictures:" };
	inline constexpr const char* hidden_choice{ "hidden" };
	inline constexpr const char* smooth_choice{ "smooth" };
	inline constexpr const char* point_choice{ "point" };

	// Scale with resolution: the sizes are pixels of a window this high.
	inline constexpr float resolution_height{ 1080.0f };

	// thickness moves in these steps, from one up.
	inline constexpr float thickness_step{ 0.5f };

	// crosshair_pixels' row, as a setting: a crosshair picture is drawn this
	// many pixels across, as the stock crosshair is.
	inline constexpr const char* pixels_row{ "feature_crosshair_pixels" };

	// the settings before the one compact set, kept hidden only to be folded into
	// the ones above (crosshair_migration.h), and the version that folding is
	// at. The size mode's choice that scaled, and the row that was a window
	// height.
	inline constexpr const char* old_thickness_setting{ "crosshair_thickness" };
	inline constexpr const char* size_mode_setting{ "crosshair_size_mode" };
	inline constexpr const char* resolution_choice{ "resolution" };
	inline constexpr const char* scale_row{ "feature_crosshair_scale" };
	inline constexpr const char* alpha_setting{ "crosshair_alpha" };
	inline constexpr const char* centre_dot_setting{ "crosshair_centre_dot" };
	inline constexpr const char* hidden_setting{ "quickhud_hidden" };
	inline constexpr const char* picture_setting{ "crosshair_picture" };
	inline constexpr const char* quickhud_picture_setting{ "quickhud_picture" };
	inline constexpr const char* settings_version_setting{ "crosshair_settings_version" };

	// the HUD element that draws the pictures, and its data model.
	inline constexpr const char* pictures_element{ "crosshair_pictures" };
	inline constexpr const char* pictures_document{ "screens/crosshair/crosshair_pictures.rml" };

	// the section the rows and options are listed in.
	inline constexpr const char* section{ "Crosshair" };

	// its rows' note while a map is loaded: they are locked then, in
	// every mode, and change only from the main menu.
	inline constexpr const char* map_lock_note{ "Locked while a map is loaded: change it from the main menu" };

	// and for a whole Run mode attempt, its maps and the menu between them:
	// what the first map had stays until the attempt ends.
	inline constexpr const char* attempt_lock_note{
	    "Locked for the Run mode attempt: change it once the attempt ends" };

	// split screen's slots, each with its own view and portal gun.
	inline constexpr std::size_t split_slots{ 2 };

	// the preview: side by side pixels, drawn at preview_scale.
	inline constexpr std::int32_t preview_side{ 128 };
	inline constexpr float        preview_scale{ 2.0f };

	struct crosshair_sources_t {
		Events*    m_events;
		Config*    m_config;
		WorldDraw* m_draw;  // null: nothing can be drawn, install fails

		// the held portal gun as the quickhud shows it; false: none held.
		// slot: in split screen the robot of that slot (0, 1); otherwise
		// the local player, whatever the slot.
		bool ( *m_portal_gun )( void* context, std::int32_t slot, quickhud_state_t& out );

		// in split screen the slot the keyboard and mouse play (0, 1), the one
		// view while m_view_centre knows none; null: 0.
		std::int32_t ( *m_controlled_slot )( void* context );

		// in split screen whether slot's view is on the screen, and its centre
		// in pixels from the screen's centre, where its pictures go.
		// null, or no view known: the controlled slot's, at the centre.
		bool ( *m_view_centre )( void* context, std::int32_t slot, std::int32_t& x, std::int32_t& y );

		// the window's height in pixels now; 0 when it isn't known. Read only
		// with Scale with resolution on.
		float ( *m_window_height )( void* context );

		// the preview picture's source on the section's heading, "" for none;
		// null: no preview.
		void ( *m_set_preview )( void* context, const char* source );

		// whether the game draws its own crosshair now: both draw
		// only then, as the stock one would. slot: in split screen that
		// robot's HUD's answer; otherwise the one answer. null: they
		// draw whenever a map is shown.
		bool ( *m_game_draws )( void* context, std::int32_t slot );

		// whether the game's hud_quickinfo is on: without it the
		// game draws no portal brackets, and the portal indicator draws
		// nothing either. Read, never set. null: on.
		bool ( *m_quickinfo )( void* context );

		// whether the settings screen is open; null: the lists are scanned
		// only at install and by open_folder.
		bool ( *m_settings_open )( void* context );

		// hiding_brackets or resolution changed with a setting; null: nobody
		// is told.
		void ( *m_stock_changed )( void* context );
		void* m_context;

		// draws the pictures and shows the toasts; null: no pictures, the
		// picture settings list only the shapes.
		Ui*         m_ui;
		const char* m_user_data;  // the user data folder; the pictures are in pictures_folder there
	};

	// the options as the settings hold them; unknown or bad values give
	// the defaults. Pure, for the tests.
	crosshair_options_t crosshair_options( const Config& config ) noexcept;
	quickhud_options_t  quickhud_options( const Config& config ) noexcept;

	// the picture and the picture set the styles choose, by name; "" for
	// the shapes.
	const char* chosen_picture( const Config& config ) noexcept;
	const char* chosen_set( const Config& config ) noexcept;

	// whether Scale with resolution is on.
	bool resolution_mode( const Config& config ) noexcept;

	// the scale the sizes are drawn at on a window height pixels high: 1
	// with Scale with resolution off, else height over resolution_height
	// (1 for a height that isn't known). Pure, for the tests.
	float resolution_scale( bool resolution, float height ) noexcept;

	// a thickness on thickness_step's grid, the nearest step, one step at
	// least. Pure, for the tests.
	float snapped_thickness( double thickness ) noexcept;

	class Crosshair {
	public:
		Crosshair( ) = default;
		~Crosshair( );
		Crosshair( const Crosshair& )            = delete;
		Crosshair& operator=( const Crosshair& ) = delete;

		// adds the settings and listens to them and to frames. false when
		// there is nothing to draw with, or a setting or listener was refused.
		bool install( const crosshair_sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// the rows, from the client's apply_enabled_state.
		void set_enabled( bool crosshair, bool quickhud );

		// the heading's Open folder button: makes the pictures folder if it
		// isn't there, shows it in the file manager and lists it again.
		// false when the folder couldn't be made or shown.
		bool open_folder( );

		// the folder's path (UTF-8), empty without a user data folder.
		const std::string& folder( ) const noexcept {
			return m_folder;
		}

		// whether each draws: on and installed, and the portal indicator not
		// hidden. the stock dots are hidden only while the crosshair draws.
		bool drawing_crosshair( ) const noexcept {
			return m_installed && m_crosshair;
		}

		bool drawing_quickhud( ) const noexcept {
			return m_installed && quickhud_drawn( );
		}

		// whether the stock brackets are hidden: the portal indicator draws in
		// their place, or is hidden altogether. Only with the row on.
		bool hiding_brackets( ) const noexcept {
			return m_installed && m_quickhud;
		}

		// whether the portal indicator is hidden altogether: the Hidden style
		// counts only while Custom portal indicator is on.
		bool quickhud_hidden( ) const noexcept {
			return m_quickhud && m_quickhud_options.m_hidden;
		}

		// whether Scale with resolution is on: the stock crosshair's size row
		// is in 1080p pixels too.
		bool resolution( ) const noexcept {
			return m_resolution;
		}

		// a picture as the HUD document draws it (a row of its list): its
		// source, its tint as #RRGGBBAA and its place in pixels from the
		// screen's centre (in split screen its view's centre moved there).
		struct picture_row_view_t {
			char         m_source[ 64 ];
			char         m_colour[ 12 ];
			std::int32_t m_left;
			std::int32_t m_top;
			std::int32_t m_width;
			std::int32_t m_height;
		};

		// the rows the HUD document draws now, for the tests.
		const picture_row_view_t* picture_rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t picture_row_count( ) const noexcept {
			return m_row_count;
		}

	private:
		// the rows: the crosshair picture's layers and the quickhud's sides,
		// for each split-screen view.
		using picture_rows_t = std::array< picture_row_view_t, ( max_picture_layers + 2 ) * split_slots >;

		static void on_frame( void* context, const frame_event_t& event );
		static void on_setting( void* context, setting_id_t setting );
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );

		// a style's choices: its shapes, then one for each picture
		// (its id the prefix and the name, its label the name and what it
		// is), then a null id ending the list.
		static constexpr std::size_t max_shape_choices{ 5 };
		struct picture_choices_t {
			std::array< setting_choice_t, max_shape_choices + max_pictures + 1 >  m_choices{ };
			std::array< std::array< char, max_picture_name + 16 >, max_pictures > m_ids{ };
			std::array< std::array< char, max_picture_name + 16 >, max_pictures > m_labels{ };
		};

		// a loaded picture: its size and the runtime image's source; an
		// empty source for none.
		struct picture_t {
			std::int32_t                m_width{ };
			std::int32_t                m_height{ };
			char                        m_name[ 32 ]{ };
			char                        m_source[ 64 ]{ };
			std::vector< std::uint8_t > m_pixels;  // straight RGBA, for the preview
		};

		// the steps of a frame while a row is on or shapes are shown.
		void follow( const game_state_t& state );
		void follow_game_draws( bool in_level, bool paused );
		void follow_views( );
		void follow_guns( );
		void hide( );

		// the views to follow: both robots' in split screen, else the one.
		std::size_t slot_count( ) const noexcept {
			return m_split ? split_slots : 1;
		}

		void read_options( );
		void build( );
		void build_preview( );

		// the folder listed again into the choices; true when a list changed.
		bool        scan( );
		void        fill_lists( ) noexcept;
		static void fill_choices( picture_choices_t& out, const setting_choice_t* shapes, std::size_t shape_count,
		                          const picture_names_t& names, const char* prefix, const char* kind ) noexcept;

		// loads the chosen pictures, the ones whose choice changed only;
		// a picture that can't be used is toasted and the shapes stay.
		void load_pictures( bool toast );
		bool load_one( const std::string& path, const char* label, int slot, picture_t& out, bool toast );
		void drop( picture_t& picture );
		void install_pictures( );
		void flush_retired( );
		void show_rows( std::size_t count );
		bool crosshair_picture( ) const noexcept {
			return m_picture.m_source[ 0 ] != '\0';
		}

		bool quickhud_drawn( ) const noexcept {
			return m_quickhud && !quickhud_hidden( );
		}

		bool quickhud_pictures( ) const noexcept {
			return m_set[ 0 ][ 0 ].m_source[ 0 ] != '\0';
		}

		crosshair_sources_t m_sources{ };
		bool                m_installed{ };
		bool                m_listening{ };
		bool                m_crosshair{ };
		bool                m_quickhud{ };
		bool                m_shown{ };            // shapes are in the layer
		bool                m_game_draws{ true };  // as last asked (any slot's), for its log line
		bool                m_dirty{ };            // the shapes need building at the next frame
		bool                m_in_map{ };           // a map is loaded: the folder isn't listed
		float               m_scale{ 1.0f };
		bool                m_resolution{ };  // Scale with resolution is on
		crosshair_options_t m_options{ };
		quickhud_options_t  m_quickhud_options{ };
		bool                m_split{ };  // split screen: a set for each slot's view
		bool                m_slot_draws[ split_slots ]{
            true, true };  // whether each slot's HUD draws the crosshair; only the first outside split screen
		bool             m_views_shown[ split_slots ]{ };   // split screen: each slot's view is on the screen
		std::int32_t     m_centres[ split_slots ][ 2 ]{ };  // split screen: each view's centre from the screen's
		quickhud_state_t m_states[ split_slots ]{ };        // each slot's; only the first outside split screen
		rect_list_t      m_rects{ };
		int              m_preview{ -1 };  // which of the two preview names is shown; -1 none

		std::array< setting_id_t, option_count + 1 >
		    m_settings{ };  // the options' and the size row's, to tell their changes from others'

		// the pictures: the folder, the lists the choices point into (a
		// shapes entry first, then the names, then a null id), and what is
		// loaded from the choices as they were read.
		std::string                              m_folder;
		picture_names_t                          m_files{ };
		picture_names_t                          m_sets{ };
		picture_choices_t                        m_style_choices{ };
		picture_choices_t                        m_quickhud_choices{ };
		std::string                              m_picture_choice;  // the loaded picture's name; "" for none
		std::string                              m_set_choice;      // the loaded picture set's
		bool                                     m_nearest{ };      // they were loaded for Point scaling
		picture_t                                m_picture{ };
		picture_t                                m_set[ 2 ][ 2 ]{ };
		std::uint32_t                            m_generation{ };  // makes each loaded picture's name new
		double                                   m_last_scan{ };
		ui_model_t                               m_model{ invalid_model };
		bool                                     m_element{ };  // the HUD element is added
		bool                                     m_element_shown{ };
		picture_rows_t                           m_rows{ };
		std::size_t                              m_row_count{ };
		std::array< std::array< char, 32 >, 10 > m_retired{ };  // pictures to remove once no row shows them
		std::size_t                              m_retired_count{ };
	};
}
