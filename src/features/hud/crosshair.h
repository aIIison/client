#pragma once

#include "config.h"
#include "crosshair_pictures.h"
#include "crosshair_shapes.h"
#include "events.h"
#include "feature.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {
	namespace sdk {
		struct ConVar;
	}
}

// the crosshair and the portal indicator ("quickhud"): the game draws its own in the stock style. else they are shapes in
// WorldDraw's crosshair layer or the player's pictures in a HUD document, a set per view, built only on a change. fixes/
// hides the game's then, and while one is off. game thread only.
namespace p2sr::crosshair {
	// the options' settings (one compact set, in the layout's groups). The style is stock_choice, a shape's id
	// (crosshair_styles) or picture_prefix and a picture's name; the portal indicator's style stock_choice, a shape's, or
	// set_prefix and a picture set's name. Colours are #RRGGBB or #RRGGBBAA; the sizes pixels, fractions allowed.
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
	inline constexpr const char* stock_choice{ "portal2" };  // the game draws its own
	inline constexpr const char* smooth_choice{ "smooth" };
	inline constexpr const char* point_choice{ "point" };

	// Scale with resolution: the sizes are pixels of a window this high.
	inline constexpr float resolution_height{ 1080.0f };

	// thickness moves in these steps, from one up.
	inline constexpr float thickness_step{ 0.5f };

	// the two switches, as settings: off, neither the game's nor the client's shows.
	inline constexpr const char* crosshair_row{ "feature_crosshair" };
	inline constexpr const char* indicator_row{ "feature_portal_indicator" };

	// crosshair_pixels' row, as a setting: a crosshair picture is drawn this
	// many pixels across, as the stock crosshair is.
	inline constexpr const char* pixels_row{ "feature_crosshair_pixels" };

	// the settings before the one compact set, kept hidden only to be folded into
	// the ones above (crosshair_migration.h), and the version that folding is at.
	inline constexpr const char* old_thickness_setting{ "crosshair_thickness" };

	// its choice that scaled is resolution_choice.
	inline constexpr const char* size_mode_setting{ "crosshair_size_mode" };
	inline constexpr const char* resolution_choice{ "resolution" };

	// the switches while off meant the game's own, and the portal indicator style that hid it.
	inline constexpr const char* old_crosshair_row{ "feature_custom_crosshair" };
	inline constexpr const char* old_indicator_row{ "feature_custom_quickhud" };
	inline constexpr const char* hidden_choice{ "hidden" };

	// was a window height.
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

	// a chosen picture's file in the pictures folder ('/'), and the BLAKE3 of the PNG it was loaded from: zeros when it
	// couldn't be used, and shapes are drawn instead.
	struct picture_file_t {
		std::string     m_name;
		blake3_digest_t m_digest;
	};

	// the options as the settings hold them; unknown or bad values give
	// the defaults.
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
	// (1 for a height that isn't known).
	float resolution_scale( bool resolution, float height ) noexcept;

	// a thickness on thickness_step's grid, the nearest step, one step at
	// least.
	float snapped_thickness( double thickness ) noexcept;

	class Crosshair : public Feature< Crosshair > {
	public:
		Crosshair( );

		void install( ) override;
		void remove( ) override;
		void report( Report& report ) const override;
		void follow( ) override;

		// the two rows: its own, and CustomQuickhud's.
		void set_enabled( bool crosshair ) override;
		void set_quickhud( bool quickhud );

		// the line under each style's row: the pictures and the picture sets in the folder that aren't listed, and why
		// (picture_names_t). "" with none.
		const char* left_out_pictures( ) const noexcept {
			return m_files.m_left_out.c_str( );
		}

		const char* left_out_sets( ) const noexcept {
			return m_sets.m_left_out.c_str( );
		}

		// the files of the pictures a style setting chose, as they were loaded; none while it chooses none.
		void picture_files( const char* setting, std::vector< picture_file_t >& files ) const;

		// whether the client draws each: on, in a style that isn't the game's.
		bool drawing_crosshair( ) const noexcept {
			return m_installed && m_crosshair && m_own_crosshair;
		}

		bool drawing_quickhud( ) const noexcept {
			return m_installed && m_quickhud && m_own_quickhud;
		}

		// whether the game's dots and brackets are hidden: the client draws in
		// their place, or nothing shows at all.
		bool hiding_dots( ) const noexcept {
			return m_installed && ( !m_crosshair || m_own_crosshair );
		}

		bool hiding_brackets( ) const noexcept {
			return m_installed && ( !m_quickhud || m_own_quickhud );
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

	private:
		// the rows: the crosshair picture's layers and the quickhud's sides,
		// for each split-screen view.
		using picture_rows_t = std::array< picture_row_view_t, ( max_picture_layers + 2 ) * split_slots >;

		// the buttons beside its rows. the folder's makes the pictures folder if it isn't there, shows it in the file
		// manager and lists it again.
		void add_row_tools( );
		void open_folder( std::int32_t );

		void set_rows( bool crosshair, bool quickhud );

		// the stock crosshair as it leaves it: its dots and brackets hidden under the client's or while off, its size in
		// 1080p pixels with Scale with resolution.
		void update_stock( );

		// what shows, for report( ).
		const char* drawn_word( bool drawing, bool hiding ) const noexcept;

		void on_frame( const frame_event_t& event );
		void on_setting( setting_id_t setting );
		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_level_end( const level_end_event_t& event );

		// a style's choices: its shapes, then one for each picture
		// (its id the prefix and the name, its label the name and what it
		// is), then a null id ending the list.
		static constexpr std::size_t max_shape_choices{ 6 };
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
			blake3_digest_t             m_digest{ };
		};

		// what was built since the layer was cleared.
		struct built_t {
			std::size_t m_shapes{ };
			std::size_t m_pictures{ };
		};

		// installing.
		bool add_listeners( );
		void install_pictures( );

		// its settings (crosshair_settings.cpp).
		bool add_settings( );
		void read_options( );

		// what it asks the game.
		float            window_height( ) const;
		bool             quickinfo_on( );
		quickhud_state_t held_gun( std::size_t slot ) const;

		// what goes by the window's height is drawn again when that changes.
		void follow_window( );

		// the steps of a frame while a row is on or shapes are shown.
		void follow_level( const game_state_t& state );
		void follow_game_draws( bool in_level, bool paused );
		void follow_views( );
		void follow_guns( );
		void hide( );
		bool game_draws( std::size_t slot, bool in_level, bool paused ) const;

		// the views to follow: both robots' in split screen, else the one.
		std::size_t slot_count( ) const noexcept {
			return m_split ? split_slots : 1;
		}

		// building the shapes and pictures.
		void build( );
		void build_crosshair( std::size_t slot, built_t& built );
		void build_quickhud( std::size_t slot, built_t& built );
		void add_rects( std::size_t slot, built_t& built );
		void add_picture( std::size_t slot, const picture_t& picture, const picture_layer_t& layer, built_t& built );
		void show_rows( std::size_t count );

		// the preview in Settings (crosshair_preview.cpp).
		struct preview_part_t;
		void           build_preview( );
		preview_part_t preview_quickhud( ) const;
		preview_part_t preview_crosshair( ) const;
		image_t        preview_picture( const picture_t& picture, const picture_place_t& place ) const;
		float          stock_scale( ) const;
		void           remove_preview( );

		// the pictures folder (crosshair_folder.cpp). scan lists it again into the
		// choices: true when a list changed.
		void        make_folder( ) const;
		bool        scan( );
		void        rescan( );
		void        fill_lists( ) noexcept;
		static void fill_choices( picture_choices_t& out, const setting_choice_t* shapes, std::size_t shape_count,
		                          const picture_names_t& names, const char* prefix, const char* kind ) noexcept;

		// loads the chosen pictures, only the ones whose choice changed. one that
		// can't be used is reported and the shapes stay.
		void load_pictures( );
		bool load_crosshair_picture( bool resample );
		bool load_picture_set( bool resample );
		void load_set_files( );
		bool load_one( const std::string& path, const char* label, const char* kind, picture_t& out );
		void report_unusable( const char* label, const char* kind, picture_error_t error );
		void drop( picture_t& picture );
		void drop_set( );
		void flush_retired( );

		bool crosshair_picture( ) const noexcept {
			return m_picture.m_source[ 0 ] != '\0';
		}

		bool quickhud_pictures( ) const noexcept {
			return m_set[ 0 ][ 0 ].m_source[ 0 ] != '\0';
		}

		bool m_installed{ };
		bool m_ui_draws{ };  // without the UI there are no pictures, only the shapes

		const sdk::ConVar* m_quickinfo{ };  // once the engine has it

		// the two rows.
		bool m_crosshair{ };
		bool m_quickhud{ };

		// the options, as last read.
		crosshair_options_t m_options{ };
		quickhud_options_t  m_quickhud_options{ };
		bool                m_resolution{ };     // Scale with resolution is on
		bool                m_own_crosshair{ };  // the style isn't the game's
		bool                m_own_quickhud{ };

		// the old settings are folded in, so the portal indicator's list leaves hidden_choice out.
		bool m_folded{ };

		// the options' settings, the size row's and the switches', to tell their changes from others'.
		std::array< setting_id_t, option_count + 3 > m_settings{ };

		// what is on the screen.
		bool        m_shown{ };            // shapes are in the layer
		bool        m_dirty{ };            // the shapes need building at the next frame
		bool        m_in_map{ };           // a map is loaded: the folder isn't listed
		bool        m_game_draws{ true };  // as last asked (any slot's), for its log line
		float       m_window_height{ };    // as last read
		float       m_scale{ 1.0f };
		rect_list_t m_rects{ };
		int         m_preview{ -1 };  // which of the two preview names is shown; -1 none

		// each slot's; outside split screen only the first counts.
		bool             m_split{ };                                 // split screen: a set for each slot's view
		bool             m_slot_draws[ split_slots ]{ true, true };  // its HUD draws the crosshair
		bool             m_views_shown[ split_slots ]{ };            // split screen: its view is on the screen
		std::int32_t     m_centres[ split_slots ][ 2 ]{ };           // split screen: its view's centre from the screen's
		quickhud_state_t m_states[ split_slots ]{ };

		// the pictures folder, and the lists the choices point into.
		std::string       m_folder;
		picture_names_t   m_files{ };
		picture_names_t   m_sets{ };
		picture_choices_t m_style_choices{ };
		picture_choices_t m_quickhud_choices{ };
		double            m_last_scan{ };

		// the loaded pictures.
		std::string   m_picture_choice;  // the crosshair picture's name; "" for none
		std::string   m_picture_file;    // and its file's
		std::string   m_set_choice;      // the picture set's
		bool          m_nearest{ };      // they were loaded for Point scaling
		picture_t     m_picture{ };
		picture_t     m_set[ 2 ][ 2 ]{ };  // by side and state, as set_files
		std::uint32_t m_generation{ };     // makes each loaded picture's name new

		// the HUD element that draws them, and its rows.
		ui_model_t     m_model{ invalid_model };
		bool           m_element{ };  // it is added
		bool           m_element_shown{ };
		picture_rows_t m_rows{ };
		std::size_t    m_row_count{ };

		// pictures to remove once no row shows them.
		std::array< std::array< char, 32 >, 10 > m_retired{ };
		std::size_t                              m_retired_count{ };
	};

	// the portal indicator's row; the crosshair draws both.
	class CustomQuickhud : public Feature< CustomQuickhud > {
	public:
		CustomQuickhud( );

		void set_enabled( bool enabled ) override;
	};
}
