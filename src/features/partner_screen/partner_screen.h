#pragma once

#include "config.h"
#include "events.h"
#include "menus/chamber_backdrop.h"
#include "menus/screen_shared.h"
#include "partner_session/partner_session.h"
#include "partner_sets/partner_sets.h"
#include "robot.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the screen that starts a full coop run with a recorded partner, opened from the Full game screen: the robot the
// player plays, where the run starts, and the download of its demos. everything on the game thread.
namespace p2sr::partner_screen {
	// the longest course has 9 levels.
	inline constexpr std::size_t max_rows{ 12 };

	// the Calibration Course, then courses 1 to 5.
	inline constexpr std::size_t course_count{ 6 };

	// what the screen asks of the client. all but the robot's are needed.
	struct actions_t {
		void* m_context{ };

		// the run's demos (partner_sets::PartnerSets).
		partner_sets::state_t ( *m_state )( void* context ){ };
		partner_sets::level_t ( *m_level )( void* context, const char* map, std::int32_t visit ){ };
		bool ( *m_download )( void* context ){ };
		void ( *m_cancel )( void* context ){ };

		// why a run can't start there, and starting it: null when it can, and once it is on its way.
		const char* ( *m_blocked )(void* context, const partner_session::start_point_t& from){ };
		const char* ( *m_start )(void* context, robot_t robot, const partner_session::start_point_t& from){ };

		// the player's robot, which the Practice screen's card shares.
		robot_t ( *m_robot )( void* context ){ };
		void ( *m_set_robot )( void* context, robot_t robot ){ };
	};

	// one level, as RML binds it.
	struct level_row_t {
		std::int32_t m_index;  // into start_points( )
		char         m_number[ 4 ];
		char         m_name[ 48 ];
		char         m_demos[ 32 ];  // how its demos are doing
		bool         m_ready;
		bool         m_missing;  // they couldn't be downloaded, so it can't be picked
	};

	// how the download is doing, as the document reads it.
	enum class download_t : std::int32_t {
		checking,
		needed,
		downloading,
		ready,
	};

	class PartnerScreen {
	public:
		static constexpr const char* screen_id  = "partner";
		static constexpr const char* model_name = "partner";
		static constexpr const char* document   = "screens/partner/partner.rml";

		struct sources_t {
			Ui*       m_ui{ };
			Events*   m_events{ };  // may be null: it never closes by itself
			actions_t m_actions;
		};

		PartnerScreen( ) = default;
		~PartnerScreen( );
		PartnerScreen( const PartnerScreen& )            = delete;
		PartnerScreen& operator=( const PartnerScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: it doesn't open, and closes at its next frame if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// opens where it was left. a download goes on while it is closed.
		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		void set_badge( const run_mode::badge_t& badge );

		// the arrows pick the level and the course, Tab the robot, D downloads or cancels, Enter starts, Escape goes back.
		void key( std::int32_t key );

		// a course starts at its first level that can be picked.
		void select_course( std::int32_t course );

		// into start_points( ). a level whose demos couldn't be downloaded isn't picked.
		void select_level( std::int32_t index );

		void set_robot( robot_t robot );
		bool start( );
		void download( );
		void cancel( );

		// -- what it shows, for the tests --

		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

		const level_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_row_count;
		}

		const char* runners( ) const noexcept {
			return m_runners;
		}

		const char* download_text( ) const noexcept {
			return m_download_text;
		}

		// why some of it couldn't be downloaded.
		const char* trouble( ) const noexcept {
			return m_trouble;
		}

		download_t download_state( ) const noexcept {
			return static_cast< download_t >( m_download );
		}

		std::int32_t percent( ) const noexcept {
			return m_progress.m_percent;
		}

		// why Start is off; empty while it isn't.
		const char* why( ) const noexcept {
			return m_why;
		}

	private:
		// what of the download the screen shows: it is built again when one of these changes.
		struct progress_t {
			partner_sets::phase_t m_phase{ };
			std::size_t           m_downloaded{ };
			std::size_t           m_runs{ };
			std::size_t           m_finished{ };
			std::int32_t          m_percent{ };

			bool operator==( const progress_t& other ) const noexcept;
		};

		static progress_t progress_of( const partner_sets::state_t& state ) noexcept;

		bool bind_model( );
		void pick_robot( std::int32_t orange );
		void on_frame( const frame_event_t& event );

		void build( );
		void build_rows( );
		void build_level( );
		void build_download( );
		void publish( );
		void step_level( std::int32_t step );

		// how many levels couldn't be downloaded; trouble is the first one's reason, untouched for none.
		std::size_t missing_levels( const char*& trouble ) const;

		const partner_session::start_point_t* selected_level( ) const noexcept;

		sources_t        m_sources{ };
		ui_model_t       m_model{ invalid_model };
		bool             m_installed{ };
		bool             m_open{ };
		std::atomic_bool m_enabled{ true };

		// bound values: the levels of a course.
		std::array< level_row_t, max_rows > m_rows{ };
		std::size_t                         m_row_count{ };
		std::int32_t                        m_course{ };
		std::int32_t                        m_selected{ };

		// the picked level and its run.
		char m_subtitle[ 64 ]{ };
		char m_where[ 48 ]{ };
		char m_name[ 48 ]{ };
		char m_goes_on[ 96 ]{ };
		char m_runners[ 96 ]{ };
		char m_time[ 24 ]{ };
		bool m_orange{ };

		// the download, and whether the run can start.
		progress_t   m_progress;
		std::int32_t m_download{ };
		bool         m_again{ };  // some of it failed before
		char         m_download_text[ 96 ]{ };
		char         m_trouble[ 160 ]{ };  // why
		char         m_why[ 128 ]{ };
		bool         m_can_start{ };

		screen_badge_t  m_badge;
		ChamberBackdrop m_backdrop;
	};
}
