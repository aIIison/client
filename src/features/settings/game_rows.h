#pragma once

#include "value_bind.h"

#include <cstddef>
#include <cstdint>
#include <string>

// the game's own options as rows on Settings' pages: what the list needs from whoever reads and sets them
// (game_options/game_options_model.h). an option is known by its place there.
namespace p2sr::settings {
	struct row_t;

	class GameRows {
	public:
		virtual ~GameRows( ) = default;

		// reads every value from the game again, before the rows show.
		virtual void refresh( ) = 0;

		// an option by its cvar. false when the game doesn't have it.
		virtual bool find_row( const char* name, std::size_t& option ) const noexcept = 0;

		// its cvar.
		virtual const char* name_of( std::size_t option ) const noexcept = 0;

		// its texts, its value and how it stands.
		virtual void fill_row( std::size_t option, row_t& row ) const = 0;

		// edits, as the row's controls make them; each runs the game's command at once. false when nothing changed.
		virtual bool toggle( std::size_t option )                      = 0;
		virtual bool step( std::size_t option, double steps )          = 0;
		virtual bool set_value( std::size_t option, const char* text ) = 0;
		virtual bool reset( std::size_t option )                       = 0;

		// its value now as set_value takes it back. false for one that has no such text (Resolution).
		virtual bool row_text( std::size_t option, std::string& text ) const = 0;

		// a choice's list, and the entry the game holds (the count for none of them).
		virtual std::size_t choice_count( std::size_t option ) const noexcept   = 0;
		virtual bool        choice_label( std::size_t option, std::size_t index, char* buffer,
		                                  std::size_t size ) const noexcept     = 0;
		virtual std::size_t current_choice( std::size_t option ) const noexcept = 0;
		virtual bool        choose( std::size_t option, std::size_t index )     = 0;

		// a number as its row shows it, for binding a key to two values; false for any other.
		virtual bool value_row( std::size_t option, value_row_t& row ) const = 0;

		// the setting the client keeps the option in, whose values by place its row edits; null for none.
		virtual const char* kept_setting( std::size_t option ) const noexcept = 0;

		// a new resolution or display mode is on trial until it is kept or reverted; the serial counts the trials.
		virtual bool          video_trial( ) const noexcept  = 0;
		virtual std::uint32_t trial_serial( ) const noexcept = 0;
		virtual bool          keep_video( ) noexcept         = 0;
		virtual bool          revert_video( )                = 0;
	};
}
