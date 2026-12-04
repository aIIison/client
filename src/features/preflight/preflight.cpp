#include "preflight.h"

#include "text.h"

namespace p2sr::preflight {
	namespace {
		using run_mode::reason_t;

		// what a pending row is called and what it does, as the legal runs
		// page says it. a row not listed here (a new one) shows its name.
		struct pending_row_t {
			feature_t   m_feature;
			const char* m_title;
			const char* m_note;
		};

		constexpr pending_row_t pending_rows[]{
		    { feature_t::newer_dxvk, "Newer DXVK", "Renders through a newer build of the game's graphics layer, which verifiers haven't approved yet. Times still count." },
		    { feature_t::instant_savestates, "Instant savestates", "Replaces the game's memory manager while it runs, which verifiers haven't approved yet. Times still count." },
		    { feature_t::no_viewmodel_shadow, "No shadows on the portal gun", "Changes only how the gun looks to you, but verifiers haven't approved it yet. Times still count." },
		};

		const pending_row_t* pending_row( feature_t which ) noexcept {
			for( const pending_row_t& row : pending_rows ) {
				if( row.m_feature == which )
					return &row;
			}

			return nullptr;
		}

		// fills the lines in order, dropping what doesn't fit.
		class writer_t {
		public:
			writer_t( line_t* lines, std::size_t capacity ) noexcept
			    : m_lines( lines ), m_capacity( lines ? capacity : 0 ) {
			}

			line_t* add( fix_t fix, bool counts, const char* title, const char* note, const char* button ) noexcept {
				if( m_count >= m_capacity )
					return nullptr;

				line_t& line   = m_lines[ m_count ];
				line           = { };
				line.m_index   = static_cast< std::int32_t >( m_count );
				line.m_fix     = static_cast< std::int32_t >( fix );
				line.m_feature = -1;
				line.m_counts  = counts;
				line.m_can_fix = fix != fix_t::none;
				copy_text( line.m_title, title );
				copy_text( line.m_note, note );
				copy_text( line.m_button, button );
				++m_count;
				return &line;
			}

			std::size_t count( ) const noexcept {
				return m_count;
			}

		private:
			line_t*     m_lines;
			std::size_t m_capacity;
			std::size_t m_count{ };
		};

		constexpr const char* next_start = "Next start";

		// a line without a button: what clears it, and when.
		void wait( line_t* line, const char* note, const char* when ) noexcept {
			if( !line )
				return;

			line->m_can_fix = false;
			copy_text( line->m_note, note );
			copy_text( line->m_when, when );
		}

		// "Unverified fixes on" is any active pending row but the modpacks
		// row (the modpacks have their own reason), or a display adjustment.
		void add_fixes( const setup_t& setup, writer_t& writer ) {
			const std::size_t before = writer.count( );
			for( std::size_t index = 0; index < feature_count; ++index ) {
				const auto which = static_cast< feature_t >( index );
				if( which == feature_t::modpacks || feature_table[ index ].m_run_status != run_status_t::pending_approval ||
				    !feature_active( which, setup.m_values[ index ], setup.m_available[ index ], setup.m_mode ) )
					continue;

				const pending_row_t* row  = pending_row( which );
				line_t*              line = writer.add( fix_t::feature_off, false, row ? row->m_title : feature_table[ index ].m_name,
                                           row ? row->m_note : "Verifiers haven't approved it yet. Times still count.", "Turn off" );
				if( line )
					line->m_feature = static_cast< std::int32_t >( index );
				if( setup.m_next_off[ index ] )
					wait( line, which == feature_t::newer_dxvk ? "Switched off: the game's own DXVK runs from the next start. Times still count." : "Switched off from the next start. Times still count.", next_start );
			}
			if( setup.m_render_scale < 1.0f )
				writer.add( fix_t::render_scale, false, "Render scale below 100%", "Verifiers haven't approved rendering at a lower scale yet. Times still count.", "Set to 100%" );
			if( setup.m_intensity != 1.0f )
				writer.add( fix_t::intensity, false, "Intensity isn't 1.0", "Verifiers haven't approved changing the picture's intensity yet. Times still count.", "Set to 1.0" );
			// the badge saw something this can't name: say so rather than nothing.
			if( writer.count( ) == before )
				writer.add( fix_t::none, false, "Unverified fixes on", "Something verifiers haven't approved yet is on. Times still count.", "" );
		}
	}

	std::size_t build_lines( const setup_t& setup, line_t* lines, std::size_t capacity ) noexcept {
		writer_t                 writer( lines, capacity );
		const run_mode::badge_t& badge = setup.m_badge;
		if( badge.has( reason_t::practice ) )
			writer.add( fix_t::run_mode, true, "Practice mode", "Practice tools work, and no attempt is saved, counts as a PB or goes to the boards.", "Switch to Run" );
		if( badge.has( reason_t::cheats ) )
			writer.add( fix_t::cheats, true, "Cheats are on", "The game's sv_cheats is on, so no attempt counts.", "Turn cheats off" );
		if( badge.has( reason_t::timescale ) )
			writer.add( fix_t::timescale, true, "Game speed changed", "The game's host_timescale isn't 1, so no attempt counts.", "Set to 1" );
		if( badge.has( reason_t::game_unknown ) )
			wait( writer.add( fix_t::none, true, "Game settings can't be read", "", "" ), "The client can't read sv_cheats or the timescale, so it can't vouch for a run. Restart the game to read them again.", next_start );
		if( badge.has( reason_t::plugins ) )
			wait( writer.add( fix_t::none, true, "A server plugin is loaded", "", "" ), "A plugin such as SourceAutoRecord runs in the game, so no attempt counts. Start the game without it.", next_start );
		if( badge.has( reason_t::mods ) ) {
			line_t* line = writer.add( fix_t::mods_off, true, "Unverified mods loaded", "A native mod runs code verifiers haven't checked, so no attempt counts.", "Turn them off" );
			if( setup.m_mods_next_off )
				wait( line, "Switched off: they stay loaded until the next start.", next_start );
		}
		if( badge.has( reason_t::fixes ) )
			add_fixes( setup, writer );
		if( badge.has( reason_t::modpacks ) ) {
			line_t* line = writer.add( fix_t::modpacks_off, false, "Modpacks loaded", "Verifiers haven't approved modpacks yet. Times still count.", "Turn them off" );
			if( setup.m_modpacks_leaving )
				wait( line, "Switched off: they come out when you leave the map.", "Leaving the map" );
		}

		return writer.count( );
	}
}
