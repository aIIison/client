#include "dialogue_mute.h"

#include "bridge/engine_bridge.h"
#include "console.h"

namespace p2sr {

	DialogueMute::DialogueMute( )
	    : Feature{ "dialogue_mute",
	               "silence the voice lines (GLaDOS, Wheatley, the announcer, Cave Johnson, the cores and the potato) "
	               "and keep other sounds from ducking under them; the lines play on in silence, so scenes, captions "
	               "and their timing are unchanged and switching it off mid-line brings the rest of the line back" } {
		row( "Volume", "Mute dialogue", "Silences GLaDOS, Wheatley, the announcer and the others." );
		off_by_default( );
		goes_in( stage_t::first_frame );
	}

	void DialogueMute::install( ) {
		MixerMute& mute = game( ).rush( ).mixer_mute( );
		mute.set_groups( mixgroups, mixgroup_count );

		if( !mute.installed( ) )
			fail( "the mixer's channel paint, its duck update or its mix group lookup wasn't found on this build; voice "
			      "lines play as the game has them" );
	}

	void DialogueMute::remove( ) {
		if( on( ) )
			set_enabled( false );
	}

	void DialogueMute::set_enabled( bool on ) {
		MixerMute& mute = game( ).rush( ).mixer_mute( );
		mute.mute_groups( on );

		console_detail( "[p2sr] dialogue_mute %s, %llu channel paints silenced so far\n",
		                mute.groups_muted( ) ? "on" : "off",
		                static_cast< unsigned long long >( mute.silenced_count( ) ) );
	}

}
