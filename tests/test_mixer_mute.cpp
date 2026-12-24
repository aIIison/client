#include "tests.h"
#include "assets/mixer_mute.h"
#include "bridge/rush.h"
#include "console_commands.h"
#include "demo_player.h"
#include "engine_signatures.h"
#include "pattern.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// what the client silences at the engine's mixer: dialogue_mute's groups, and everything while it rushes the game.
namespace p2sr::tests {
	namespace {
		// the mixer signatures match the functions
		// they name in each OS's build (docs/re/dialogue_mute.md), and their
		// detours move whole, position-free instructions.
		bool test_mixer_mute_signatures( ) {
			const game::engine_signatures_t& engine = game::portal2_engine_signatures( );
			const auto matches = []( const char* signature, const std::uint8_t* bytes, std::size_t size ) {
				return signature && pattern::find( Address( bytes ), size, pattern::parse( signature ) )
				                            .as< const std::uint8_t* >( ) == bytes;
			};

			// engine.dll: MIX_PaintChannels' list paint 0x100313c0, the duck
			// update 0x100333c0 and S_GetMixGroupIndex 0x10033be0.
			static constexpr std::uint8_t windows_mix[]{ 0x55, 0x8b, 0xec, 0x83, 0xec, 0x10, 0xb8, 0x44, 0xac, 0x00,
			                                             0x00, 0x99, 0xf7, 0x7d, 0x1c, 0x8b, 0x4d, 0x0c, 0x2b, 0x0d,
			                                             0xe8, 0xf1, 0x44, 0x10, 0x56, 0x8b, 0x75, 0x10, 0x1b, 0x35,
			                                             0xec, 0xf1, 0x44, 0x10, 0x99, 0x52, 0x50, 0x56, 0x51, 0xe8 };
			static constexpr std::uint8_t windows_duck[]{ 0x55, 0x8b, 0xec, 0xa1, 0x4c, 0xd8, 0x4c, 0x10, 0x81, 0xec,
			                                              0x98, 0x01, 0x00, 0x00, 0x83, 0x78, 0x30, 0x00, 0x0f, 0x85 };
			static constexpr std::uint8_t windows_index[]{ 0x55, 0x8b, 0xec, 0x56, 0x8b, 0x75, 0x08, 0x56,
			                                               0xe8, 0x13, 0xee, 0xff, 0xff, 0x83, 0xc4, 0x04,
			                                               0x83, 0xf8, 0x7f, 0x76, 0x12, 0x56, 0x68 };

			// engine.so: 0x2fd100, 0x300a20 and 0x301ba0.
			static constexpr std::uint8_t linux_mix[]{
			    0x55, 0x89, 0xe5, 0x57, 0x56, 0x53, 0x83, 0xec, 0x2c, 0xa1, 0xb8, 0x91, 0xc7, 0x00, 0xf3, 0x0f,
			    0x7e, 0x45, 0x0c, 0x89, 0x45, 0xcc, 0x85, 0xc0, 0x0f, 0x85, 0x9a, 0x03, 0x00, 0x00, 0xf3, 0x0f,
			    0x7e, 0x0d, 0x10, 0x0a, 0x9f, 0x00, 0xb8, 0x44, 0xac, 0x00, 0x00, 0x99, 0xf7, 0x7d, 0x1c };
			static constexpr std::uint8_t linux_duck[]{ 0xa1, 0xbc, 0x84, 0xa3, 0x00, 0x8b, 0x40, 0x30, 0x85,
			                                            0xc0, 0x0f, 0x85, 0x56, 0x03, 0x00, 0x00, 0x55, 0x57,
			                                            0x56, 0x53, 0x81, 0xec, 0xb8, 0x01, 0x00, 0x00 };
			static constexpr std::uint8_t linux_index[]{ 0x53, 0x83, 0xec, 0x14, 0x8b, 0x5c, 0x24, 0x1c, 0x53,
			                                             0xe8, 0x82, 0xff, 0xff, 0xff, 0x83, 0xc4, 0x10, 0x83,
			                                             0xf8, 0x7f, 0x77, 0x05, 0x83, 0xc4, 0x08, 0x5b, 0xc3 };

			// every signature finds its own build's bytes, with its prologue length and the call the xref points at.
			const bool on_windows = matches( engine.sound_mix_channels, windows_mix, sizeof( windows_mix ) ) &&
			                        engine.sound_mix_channels_prologue == 6 &&
			                        matches( engine.sound_duck_update, windows_duck, sizeof( windows_duck ) ) &&
			                        engine.sound_duck_update_prologue == 8 &&
			                        matches( engine.sound_mixgroup_index, windows_index, sizeof( windows_index ) ) &&
			                        windows_index[ engine.xref_sound_mixgroup_index_find ] == 0xe8;
			const bool on_linux = matches( engine.sound_mix_channels, linux_mix, sizeof( linux_mix ) ) &&
			                      engine.sound_mix_channels_prologue == 9 &&
			                      matches( engine.sound_duck_update, linux_duck, sizeof( linux_duck ) ) &&
			                      engine.sound_duck_update_prologue == 8 &&
			                      matches( engine.sound_mixgroup_index, linux_index, sizeof( linux_index ) ) &&
			                      linux_index[ engine.xref_sound_mixgroup_index_find ] == 0xe8;

			// the channel layout is the same on both: 24 volumes at 0x18, 8
			// mix group ids at 0xbc, the summed volume at 0xe0.
			return on_windows != on_linux && engine.channel_volumes == 0x18 &&
			       engine.channel_volume_count == LoweredChannels::max_values && engine.channel_mixgroups == 0xbc &&
			       engine.channel_mixgroup_count == 8 && engine.channel_duck_volume == 0xe0;
		}

		// the set of mix group ids: only 0 to 127, and empty again when cleared.
		bool test_mixgroup_set( ) {
			MixgroupSet set;

			// a new set is empty, and ids outside 0 to 127 stay out.
			if( !set.empty( ) )
				return false;

			set.add( -1 );
			set.add( 128 );

			if( !set.empty( ) )
				return false;

			// ids at the ends and across the 32-bit words.
			set.add( 0 );
			set.add( 31 );
			set.add( 32 );
			set.add( 127 );

			// only those are in it.
			if( set.empty( ) || !set.contains( 0 ) || !set.contains( 31 ) || !set.contains( 32 ) ||
			    !set.contains( 127 ) || set.contains( 1 ) || set.contains( 33 ) || set.contains( -1 ) ||
			    set.contains( 128 ) )
				return false;

			// cleared, it is empty again.
			set.clear( );
			return set.empty( ) && !set.contains( 0 );
		}

		// one of a channel's volumes.
		float channel_volume( const std::uint8_t* channel, const channel_layout_t& layout, std::size_t which ) {
			float value;
			std::memcpy( &value, channel + layout.m_volumes + which * sizeof( float ), sizeof( value ) );

			return value;
		}

		// four channels in two group slots each, the second one its own index; the first volume tells them apart.
		void fill_channels( std::uint8_t* channels, const channel_layout_t& layout, const int* sounds,
		                    std::size_t count ) {
			for( std::size_t index = 0; index < count; ++index ) {
				std::uint8_t* const channel = channels + index * layout.m_size;
				const void*         sfx     = &sounds[ index ];
				const std::int32_t  groups[]{ -1, static_cast< std::int32_t >( index ) };
				const float         volumes[]{ 1.0f + index, 2.0f, 3.0f };

				std::memcpy( channel + layout.m_sfx, &sfx, sizeof( sfx ) );
				std::memcpy( channel + layout.m_mixgroups, groups, sizeof( groups ) );
				std::memcpy( channel + layout.m_volumes, volumes, sizeof( volumes ) );
			}
		}

		constexpr std::size_t channel_size{ 0x40 };
		constexpr std::size_t channel_count{ 4 };

		// four small channels: three volumes, two mix group ids.
		channel_layout_t small_channel_layout( ) {
			channel_layout_t layout{ };
			layout.m_size           = channel_size;
			layout.m_sfx            = 0x0;
			layout.m_volumes        = 0x10;
			layout.m_volume_count   = 3;
			layout.m_mixgroups      = 0x20;
			layout.m_mixgroup_count = 2;
			layout.m_duck_volume    = 0x30;
			layout.m_ui_sound       = 2;

			return layout;
		}

		// a muted group's channels are zeroed for one call and then restored; others, free and out of range ones are
		// left alone.
		bool test_silenced_channels( ) {
			const channel_layout_t layout = small_channel_layout( );

			alignas( 8 ) std::uint8_t channels[ channel_size * channel_count ]{ };
			int                       sounds[ channel_count ]{ };
			fill_channels( channels, layout, sounds, channel_count );

			std::uint8_t* const first  = channels;
			std::uint8_t* const second = channels + channel_size;
			std::uint8_t* const third  = channels + 2 * channel_size;
			std::uint8_t* const fourth = channels + 3 * channel_size;

			// channel 3 is free (no sound) though in a muted group.
			const void* none = nullptr;
			std::memcpy( fourth + layout.m_sfx, &none, sizeof( none ) );

			// groups 1 and 3 are muted: only channel 1 of the first three is in one.
			heard_t heard;
			heard.m_silent.add( 1 );
			heard.m_silent.add( 3 );

			if( !channel_in_groups( second, layout, heard.m_silent ) ||
			    channel_in_groups( first, layout, heard.m_silent ) ||
			    channel_in_groups( third, layout, heard.m_silent ) )
				return false;

			// silence a list with an empty and an out of range entry in it: only channel 1 counts.
			const std::int16_t   indices[]{ 0, 1, 2, 3, -1, 9 };
			const channel_list_t list{ channels, channel_count, indices, 6 };
			LoweredChannels      lowered;

			if( lowered.lower( list, layout, heard, layout.m_volumes, layout.m_volume_count ) != 1 )
				return false;

			// all its volumes are zero, the others keep theirs.
			if( channel_volume( second, layout, 0 ) != 0.0f || channel_volume( second, layout, 1 ) != 0.0f ||
			    channel_volume( second, layout, 2 ) != 0.0f || channel_volume( first, layout, 0 ) != 1.0f ||
			    channel_volume( third, layout, 0 ) != 3.0f )
				return false;

			// restoring brings them back.
			lowered.restore( layout );

			if( channel_volume( second, layout, 0 ) != 2.0f || channel_volume( second, layout, 1 ) != 2.0f ||
			    channel_volume( second, layout, 2 ) != 3.0f )
				return false;

			// the engine frees channel 1 during the call: its zeroes stay.
			if( lowered.lower( list, layout, heard, layout.m_volumes, layout.m_volume_count ) != 1 )
				return false;

			std::memcpy( second + layout.m_sfx, &none, sizeof( none ) );
			lowered.restore( layout );

			if( channel_volume( second, layout, 0 ) != 0.0f )
				return false;

			// nothing muted, or no list: nothing silenced.
			const channel_list_t unlisted{ channels, channel_count, nullptr, 6 };

			return lowered.lower( list, layout, heard_t{ }, layout.m_volumes, layout.m_volume_count ) == 0 &&
			       lowered.lower( unlisted, layout, heard, layout.m_volumes, layout.m_volume_count ) == 0;
		}

		// channel 0 is in no group, channel 1 a voice line and channel 2 a menu's sound.
		struct mixer_t {
			alignas( 8 ) std::uint8_t m_channels[ channel_size * channel_count ]{ };
			int              m_sounds[ channel_count ]{ 0, 0, 2, 0 };
			std::int16_t     m_indices[ 3 ]{ 0, 1, 2 };
			channel_layout_t m_layout{ small_channel_layout( ) };
			heard_t          m_heard;
			RushFade         m_fade;
			std::int64_t     m_sample{ };

			mixer_t( ) {
				fill_channels( m_channels, m_layout, m_sounds, channel_count );
			}

			// one piece the mixer paints: how loud the channel is in it, next to its own volume.
			float paint( std::size_t channel ) {
				const channel_list_t list{ m_channels, channel_count, m_indices, 3 };
				m_sample += 1024;
				m_heard.m_rest = m_fade.advance( m_sample );

				std::uint8_t* const painted = m_channels + channel * channel_size;
				const float         before  = channel_volume( painted, m_layout, 0 );

				LoweredChannels lowered;
				lowered.lower( list, m_layout, m_heard, m_layout.m_volumes, m_layout.m_volume_count );
				const float heard = channel_volume( painted, m_layout, 0 ) / before;
				lowered.restore( m_layout );

				return channel_volume( painted, m_layout, 0 ) == before ? heard : -1.0f;
			}

			void paint_all( ) {
				for( int piece = 0; piece < 50; ++piece )
					paint( 0 );
			}
		};

		// a rush silences every channel but a menu's, and the sound comes back in small steps, within half a second.
		bool test_rush_fade( ) {
			mixer_t mixer;

			if( mixer.paint( 0 ) != 1.0f || !mixer.m_fade.over( ) )
				return false;

			// quieter from its first piece on, then silent.
			mixer.m_fade.begin( );
			const float first = mixer.paint( 0 );
			mixer.paint_all( );

			if( first >= 1.0f || mixer.paint( 0 ) != 0.0f || mixer.paint( 1 ) != 0.0f || mixer.paint( 2 ) != 1.0f )
				return false;

			mixer.m_fade.end( );
			float share = 0.0f;

			for( int piece = 0; piece < 22 && !mixer.m_fade.over( ); ++piece ) {
				const float next = mixer.paint( 0 );
				if( next <= share || next - share > 0.1f )
					return false;

				share = next;
			}

			return share == 1.0f && mixer.m_fade.over( );
		}

		// a rush that is over before the mixer paints is silent all the same: what started in it is still playing.
		bool test_short_rush( ) {
			mixer_t mixer;
			mixer.m_fade.begin( );
			mixer.m_fade.end( );

			bool silent = false;
			for( int piece = 0; piece < 30; ++piece )
				silent = mixer.paint( 0 ) == 0.0f || silent;

			return silent && mixer.m_fade.over( ) && mixer.paint( 0 ) == 1.0f;
		}

		// both mutes at once: whichever ends first, the other's channels stay silent.
		bool test_both_mutes( ) {
			mixer_t mixer;
			mixer.m_heard.m_silent.add( 1 );
			mixer.m_fade.begin( );
			mixer.paint_all( );

			if( mixer.paint( 0 ) != 0.0f || mixer.paint( 1 ) != 0.0f )
				return false;

			// the rush ends: the voice line stays silent.
			mixer.m_fade.end( );
			mixer.paint_all( );

			if( mixer.paint( 0 ) != 1.0f || mixer.paint( 1 ) != 0.0f )
				return false;

			// the other way round.
			mixer.m_fade.begin( );
			mixer.paint_all( );
			mixer.m_heard.m_silent.clear( );

			if( mixer.paint( 0 ) != 0.0f || mixer.paint( 1 ) != 0.0f )
				return false;

			mixer.m_fade.end( );
			mixer.paint_all( );

			return mixer.paint( 0 ) == 1.0f && mixer.paint( 1 ) == 1.0f;
		}

		// the game's speed variables: at half speed, without cheats.
		struct speed_t {
			char   m_no_cheats[ 2 ]{ "0" };
			ConVar m_timescale{ { "", "", 0 }, nullptr, nullptr, nullptr, nullptr, 0, 0.5f, 0 };
			ConVar m_cheats{ { "", "", 0 }, nullptr, nullptr, nullptr, nullptr, 0, 0.0f, 0 };

			speed_t( ) {
				m_cheats.m_pszString = m_no_cheats;
			}

			bool fast( ) const {
				return m_timescale.m_fValue == Rush::speed && m_cheats.m_nValue == 1;
			}

			bool own( ) const {
				return m_timescale.m_fValue == 0.5f && m_cheats.m_nValue == 0;
			}
		};

		// the reasons to rush overlap, and the last one to end gives the speed back.
		bool test_rush_reasons( ) {
			speed_t speed;
			Rush    rush;

			// nothing to speed up with: neither starts.
			rush.set( rush_t::takeover, true );
			if( rush.goes( rush_t::takeover ) )
				return false;

			// a restart's wait, and a takeover that starts in it.
			rush.connect( &speed.m_timescale, &speed.m_cheats );
			rush.wait_for_run( { false, true, true } );
			rush.set( rush_t::takeover, true );
			if( !speed.fast( ) )
				return false;

			// the end of the wait goes by at the game's own speed, but the rush isn't over.
			rush.wait_for_run( { false, true, false } );
			if( !speed.own( ) || !rush.goes( rush_t::takeover ) )
				return false;

			// the run starts, and the takeover goes on to its point.
			rush.wait_for_run( { } );
			if( !speed.fast( ) )
				return false;

			rush.set( rush_t::takeover, false );
			return speed.own( );
		}

		// a start that is held back: the last ticks of its wait are silent too, at the game's own speed. a wait that
		// was never rushed is heard.
		bool test_rush_held_start( ) {
			speed_t speed;
			Rush    rush;
			rush.connect( &speed.m_timescale, &speed.m_cheats );

			rush.wait_for_run( { true, false, false } );
			if( rush.goes( rush_t::run_start ) )
				return false;

			rush.wait_for_run( { true, false, true } );
			if( !speed.fast( ) )
				return false;

			rush.wait_for_run( { true, false, false } );
			if( !speed.own( ) || !rush.goes( rush_t::run_start ) )
				return false;

			rush.wait_for_run( { } );
			return speed.own( ) && !rush.goes( rush_t::run_start );
		}

		// a demo's skip needs no speed and ends by itself; a speed set meanwhile stays; removed, all of it ends.
		bool test_rush_ends( ) {
			speed_t speed;
			Rush    rush;
			rush.connect( &speed.m_timescale, &speed.m_cheats );

			// no demo plays, so none skips.
			rush.set( rush_t::demo_skip, true );
			const bool skips = rush.goes( rush_t::demo_skip ) && speed.own( );
			rush.frame( DemoPlayer{ } );

			if( !skips || rush.goes( rush_t::demo_skip ) )
				return false;

			// the player's own speed.
			rush.set( rush_t::takeover, true );
			speed.m_timescale.m_fValue = 2.0f;
			rush.set( rush_t::takeover, false );

			if( speed.m_timescale.m_fValue != 2.0f || speed.m_cheats.m_nValue != 0 )
				return false;

			speed.m_timescale.m_fValue = 0.5f;
			rush.wait_for_run( { false, true, true } );
			rush.remove( );

			return speed.own( ) && !rush.goes( rush_t::run_start );
		}

		constexpr test_t tests[]{
		    { "mixer_mute_signatures", test_mixer_mute_signatures },
		    { "mixgroup_set", test_mixgroup_set },
		    { "silenced_channels", test_silenced_channels },
		    { "rush_fade", test_rush_fade },
		    { "short_rush", test_short_rush },
		    { "both_mutes", test_both_mutes },
		    { "rush_reasons", test_rush_reasons },
		    { "rush_held_start", test_rush_held_start },
		    { "rush_ends", test_rush_ends },
		};
	}

	test_table_t mixer_mute_tests( ) noexcept {
		return make_table( tests );
	}
}
