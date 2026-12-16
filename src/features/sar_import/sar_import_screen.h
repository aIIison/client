#pragma once

#include "events.h"
#include "file_picker.h"
#include "sar_apply.h"
#include "sar_files.h"
#include "sar_plan.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// the SAR setup import's review (#1243), from Settings > General > Import:
// the cfg files found, each with a switch and the files it runs under it,
// and Add file for one the player picks; then every change before it happens: each key's bind old
// and new, the settings, the new custom actions and trigger sets, what
// becomes a load rule and what is skipped with why. Nothing changes until
// Apply. Everything on the game thread; the picker runs on its own and is
// polled on frames while the screen is up.
namespace p2sr::sar_import {
	// one line of a list.
	struct review_line_t {
		std::int32_t m_index{ };
		bool         m_on{ };
		bool         m_child{ };  // a file another one runs: shown under it, with its switch
		char         m_title[ 96 ]{ };
		char         m_before[ 128 ]{ };
		char         m_after[ 160 ]{ };
		char         m_note[ 256 ]{ };
	};

	struct import_sources_t {
		Ui*     m_ui{ };
		Events* m_events{ };  // null: the picker isn't polled

		// the game's cfg folder, and the files in it (find_cfg_files).
		std::string ( *m_folder )( void* context ){ };
		std::vector< cfg_file_t > ( *m_find )( void* context ){ };
		// the plan for the chosen files (plan_setup with the client's rows).
		plan_t ( *m_plan )( void* context, const std::vector< cfg_file_t >& files ){ };
		// apply_plan with the client's targets; null: Apply does nothing.
		bool ( *m_apply )( void* context, const plan_t& plan, applied_t& result, std::string& error ){ };
		// the system's file picker can be shown (false in ui_sandbox captures).
		bool  m_can_pick{ true };
		void* m_context{ };
	};

	class SarImportScreen {
	public:
		static constexpr const char* screen_id  = "sar_import";
		static constexpr const char* model_name = "sar_import";
		static constexpr const char* document   = "screens/sar_import/sar_import.rml";

		// the most lines a list shows; the rest are counted in its last line.
		static constexpr std::size_t max_lines{ 96 };

		SarImportScreen( ) = default;
		~SarImportScreen( );
		SarImportScreen( const SarImportScreen& )            = delete;
		SarImportScreen& operator=( const SarImportScreen& ) = delete;

		bool install( const import_sources_t& sources );
		void remove( );

		// finds the files, plans and shows the review.
		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// a file's checkbox; the plan is made again.
		void toggle_file( std::int32_t index );
		// a file the player picked, as the picker hands it back.
		void add_file( const std::string& path );
		// opens the system's file picker.
		void pick( );
		// applies the plan and closes; false when nothing was applied.
		bool apply( );

		const plan_t& plan( ) const noexcept {
			return m_plan;
		}

		// keyboard: Enter applies, Escape closes.
		void key( std::int32_t key );

	private:
		// the rows live on the heap, sized once at install, so the screen
		// adds little to the client and the bound rows never move.
		struct list_t {
			std::vector< review_line_t > m_lines;
			std::size_t                  m_count{ };
		};

		void                  replan( );
		void                  publish( );
		static review_line_t& add_line( list_t& list, std::size_t total );

		static void on_frame( void* context, const frame_event_t& event );

		import_sources_t                         m_sources{ };
		ui_model_t                               m_model{ invalid_model };
		bool                                     m_installed{ };
		bool                                     m_open{ };
		std::vector< cfg_file_t >                m_files;
		plan_t                                   m_plan;
		std::shared_ptr< const os::file_pick_t > m_pick;

		// bound to the document.
		list_t m_notes;
		list_t m_file_list;
		list_t m_binds;
		list_t m_settings;
		list_t m_actions;
		list_t m_triggers;
		list_t m_rules;
		list_t m_skipped;
		bool   m_empty{ true };  // nothing would change
		bool   m_can_pick{ };
		bool   m_picking{ };
		char   m_summary[ 160 ]{ };
		char   m_problem[ 200 ]{ };  // why the last pick or apply failed
	};
}
