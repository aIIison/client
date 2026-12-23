// the bars over the settings list: Undo after Restore defaults, and Keep or Revert for a new video mode.
#include "settings_screen.h"

#include "screen_input.h"

namespace p2sr::settings {
	void SettingsScreen::bind_bars( model_binder_t& bind ) {
		bind.value( "undo_shown", m_undo_shown );
		bind.value( "undo_flip", m_undo_flip );
		bind.value( "trial_shown", m_trial_shown );
		bind.value( "trial_flip", m_trial_flip );

		// Restore defaults, then its bar: Undo, and its time running out.
		bind.event< &SettingsScreen::on_restore >( "restore" );
		bind.event< &SettingsScreen::on_undo >( "undo" );
		bind.event< &SettingsScreen::on_undo_over >( "undo_over" );

		// a new video mode's trial, which its time running out reverts.
		bind.event< &SettingsScreen::on_keep >( "keep" );
		bind.event< &SettingsScreen::on_revert >( "revert" );
	}

	void SettingsScreen::publish_bars( ) {
		const GameRows* game = m_model.game_rows( );
		m_undo_shown         = shown_model( ).can_undo( );
		m_trial_shown        = game && game->video_trial( );

		// a new undoable edit, or a new mode on trial: its time starts over.
		const std::uint32_t undone = shown_model( ).undo_serial( );
		if( m_undo_serial != undone )
			m_undo_flip = !m_undo_flip;

		const std::uint32_t tried = game ? game->trial_serial( ) : 0;
		if( m_trial_serial != tried )
			m_trial_flip = !m_trial_flip;

		m_undo_serial  = undone;
		m_trial_serial = tried;

		for( const char* name : { "undo_shown", "undo_flip", "trial_shown", "trial_flip" } )
			dirty( name );
	}

	// -- Restore defaults --

	void SettingsScreen::on_restore( ) {
		shown_model( ).restore_defaults( );
		publish( );
	}

	void SettingsScreen::on_undo( ) {
		if( shown_model( ).undo( ) )
			publish( );
	}

	void SettingsScreen::on_undo_over( ) {
		shown_model( ).forget_undo( );
		publish_bars( );
	}

	bool SettingsScreen::restore_page_rows( ) {
		const bool restored = m_page_model.restore_defaults( );
		dirty( "page_rows" );

		return restored;
	}

	bool SettingsScreen::undo_page_rows( ) {
		const bool undone = m_page_model.undo( );
		dirty( "page_rows" );

		return undone;
	}

	// -- a new video mode --

	// Enter keeps it, Escape goes back.
	bool SettingsScreen::trial_key( std::int32_t key ) {
		const bool enter = key == ui_key::enter || key == ui_key::numpad_enter;
		if( !m_trial_shown || ( !enter && key != ui_key::escape ) )
			return false;

		if( enter )
			on_keep( );
		else
			on_revert( );

		return true;
	}

	void SettingsScreen::on_keep( ) {
		if( GameRows* game = m_model.game_rows( ) )
			game->keep_video( );

		publish( );
	}

	void SettingsScreen::on_revert( ) {
		if( GameRows* game = m_model.game_rows( ) )
			game->revert_video( );

		m_model.rebuild( );
		publish( );
	}
}
