#include "tests.h"
#include "assets/mixer_mute.h"
#include "bridge/rush.h"
#include "console_commands.h"
#include "demo_player.h"
#include "engine/sound.h"
#include "linux_build.h"
#include "ticks.h"
#include "fixes_test_support.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>

// what the client silences at the engine's mixer: dialogue_mute's groups, and everything while it rushes the game.
namespace p2sr::tests {
	namespace {
		// where the lookup by name is that S_GetMixGroupIndex calls, in bytes recorded at an address.
		template < std::size_t size >
		bool calls_lookup( const std::uint8_t ( &index )[ size ], std::size_t call ) {
			const Address target = Address{ index + call }.call_target( );
			return find_recorded( sdk::FindMixGroup.signature( ), index ).m_address == target;
		}

		// the mixer's declarations match the functions they name in each OS's build (docs/re/dialogue_mute.md), and
		// their hooks move whole, position-free instructions.
		bool test_mixer_mute_signatures( ) {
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

			const Signature& paint = sdk::PaintChannelList.signature( );
			const Signature& duck  = sdk::UpdateDucking.signature( );

			if( os::linux_build )
				return fits_recorded( paint, linux_mix, 9 ) && fits_recorded( duck, linux_duck, 8 ) &&
				       calls_lookup( linux_index, 9 );

			return fits_recorded( paint, windows_mix, 6 ) && fits_recorded( duck, windows_duck, 8 ) &&
			       calls_lookup( windows_index, 8 );
		}

		// the set of mix group ids: only 0 to 127, and empty again when cleared.
		bool test_mixgroup_set( ) {
			MixgroupSet set;

			// a new set is empty, and ids outside 0 to 127 stay out.
			if( !set.empty( ) )
				return false;

			set.add( -1 );
			set.add( sdk::max_mixgroups );

			if( !set.empty( ) )
				return false;

			// ids at the ends and across the 32-bit words.
			set.add( 0 );
			set.add( 31 );
			set.add( 32 );
			set.add( sdk::max_mixgroups - 1 );

			// only those are in it.
			if( set.empty( ) || !set.contains( 0 ) || !set.contains( 31 ) || !set.contains( 32 ) ||
			    !set.contains( 127 ) || set.contains( 1 ) || set.contains( 33 ) || set.contains( -1 ) ||
			    set.contains( 128 ) )
				return false;

			// cleared, it is empty again.
			set.clear( );
			return set.empty( ) && !set.contains( 0 );
		}

		constexpr std::size_t channel_count{ 4 };

		// a sound of the game: only its flags are read.
		class fake_sound_t {
		public:
			sdk::CSfxTable* entry( ) noexcept {
				return reinterpret_cast< sdk::CSfxTable* >( m_bytes );
			}

		private:
			alignas( void* ) std::uint8_t m_bytes[ 0x10 ]{ };
		};

		// four playing channels, each in the group of its own index; the first volume tells them apart.
		struct channels_t {
			fake_sound_t   m_sounds[ channel_count ];
			sdk::channel_t m_channels[ channel_count ]{ };

			channels_t( ) {
				for( std::size_t index = 0; index < channel_count; ++index ) {
					sdk::channel_t& channel = m_channels[ index ];
					channel.sfx             = m_sounds[ index ].entry( );

					std::fill( std::begin( channel.m_mixgroups ), std::end( channel.m_mixgroups ), -1 );
					channel.m_mixgroups[ 1 ] = static_cast< std::int32_t >( index );

					std::fill( std::begin( channel.m_volumes ), std::end( channel.m_volumes ), 3.0f );
					channel.m_volumes[ 0 ] = 1.0f + index;
					channel.m_final_volume = 5.0f;
				}
			}
		};

		// how many of its volumes are zero.
		std::size_t zeroes( const sdk::channel_t& channel ) {
			return std::count( std::begin( channel.m_volumes ), std::end( channel.m_volumes ), 0.0f );
		}

		// a muted group's channels are zeroed for one call and then restored; others, free and out of range ones are
		// left alone.
		bool test_silenced_channels( ) {
			channels_t      channels;
			sdk::channel_t& first  = channels.m_channels[ 0 ];
			sdk::channel_t& second = channels.m_channels[ 1 ];
			sdk::channel_t& third  = channels.m_channels[ 2 ];

			// channel 3 is free (no sound) though in a muted group.
			channels.m_channels[ 3 ].sfx = nullptr;

			// groups 1 and 3 are muted: only channel 1 of the first three is in one.
			heard_t heard;
			heard.m_silent.add( 1 );
			heard.m_silent.add( 3 );

			if( !channel_in_groups( second, heard.m_silent ) || channel_in_groups( first, heard.m_silent ) ||
			    channel_in_groups( third, heard.m_silent ) )
				return false;

			// silence a list with an empty and an out of range entry in it: only channel 1 counts.
			const std::int16_t   indices[]{ 0, 1, 2, 3, -1, 9 };
			const channel_list_t list{ channels.m_channels, channel_count, indices, 6 };
			LoweredChannels      lowered;

			if( lowered.lower( list, heard, volumes_t::painted ) != 1 )
				return false;

			// all its volumes are zero, the others keep theirs.
			if( zeroes( second ) != sdk::channel_t::volume_count || zeroes( first ) != 0 || zeroes( third ) != 0 )
				return false;

			// restoring brings them back.
			lowered.restore( );

			if( second.m_volumes[ 0 ] != 2.0f || second.m_volumes[ 1 ] != 3.0f || zeroes( second ) != 0 )
				return false;

			// the engine frees channel 1 during the call: its zeroes stay.
			if( lowered.lower( list, heard, volumes_t::painted ) != 1 )
				return false;

			second.sfx = nullptr;
			lowered.restore( );

			if( second.m_volumes[ 0 ] != 0.0f )
				return false;

			// nothing muted, or no list: nothing silenced.
			const channel_list_t unlisted{ channels.m_channels, channel_count, nullptr, 6 };

			return lowered.lower( list, heard_t{ }, volumes_t::painted ) == 0 &&
			       lowered.lower( unlisted, heard, volumes_t::painted ) == 0;
		}

		// for the duck update only the volume it sums is zeroed, and then restored.
		bool test_silenced_ducking( ) {
			channels_t      channels;
			sdk::channel_t& second = channels.m_channels[ 1 ];

			heard_t heard;
			heard.m_silent.add( 1 );

			const std::int16_t indices[]{ 0, 1 };
			LoweredChannels    lowered;
			lowered.lower( { channels.m_channels, channel_count, indices, 2 }, heard, volumes_t::summed );

			const bool silent      = second.m_final_volume == 0.0f && zeroes( second ) == 0;
			const bool heard_first = channels.m_channels[ 0 ].m_final_volume == 5.0f;
			lowered.restore( );

			return silent && heard_first && second.m_final_volume == 5.0f;
		}

		// channel 0 is in no muted group, channel 1 a voice line and channel 2 a menu's sound.
		struct mixer_t {
			channels_t   m_channels;
			std::int16_t m_indices[ 3 ]{ 0, 1, 2 };
			heard_t      m_heard;
			RushFade     m_fade;
			std::int64_t m_sample{ };

			mixer_t( ) {
				m_channels.m_sounds[ 2 ].entry( )->mark_ui_sound( );
			}

			// one piece the mixer paints: how loud the channel is in it, next to its own volume.
			float paint( std::size_t channel ) {
				const channel_list_t list{ m_channels.m_channels, channel_count, m_indices, 3 };
				m_sample += 1024;
				m_heard.m_rest = m_fade.advance( m_sample );

				const float& volume = m_channels.m_channels[ channel ].m_volumes[ 0 ];
				const float  before = volume;

				LoweredChannels lowered;
				lowered.lower( list, m_heard, volumes_t::painted );
				const float heard = volume / before;
				lowered.restore( );

				return volume == before ? heard : -1.0f;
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
			char        m_no_cheats[ 2 ]{ "0" };
			sdk::ConVar m_timescale{ { "", "", 0 }, nullptr, nullptr, nullptr, nullptr, 0, 0.5f, 0 };
			sdk::ConVar m_frame{ { "", "", 0 }, nullptr, nullptr, nullptr, nullptr, 0, 0.0f, 0 };
			sdk::ConVar m_cheats{ { "", "", 0 }, nullptr, nullptr, nullptr, nullptr, 0, 0.0f, 0 };

			speed_t( ) {
				m_cheats.m_pszString = m_no_cheats;
			}

			speed_variables_t variables( ) {
				return { &m_timescale, &m_frame, &m_cheats };
			}

			// at half speed the ticks of a rushed frame take twice their time. the speed itself stays the player's.
			bool fast( ) const {
				const float ticks = m_frame.m_fValue * m_timescale.m_fValue / default_interval_per_tick;
				return std::lround( ticks ) == Rush::frame_ticks && m_timescale.m_fValue == 0.5f && m_cheats.m_nValue == 1;
			}

			bool own( ) const {
				return m_timescale.m_fValue == 0.5f && m_frame.m_fValue == 0.0f && m_cheats.m_nValue == 0;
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
			rush.connect( speed.variables( ) );
			rush.wait_for_run( { false, true, true } );
			rush.set( rush_t::takeover, true );
			if( !speed.fast( ) )
				return false;

			// the end of the wait goes by as the game's own frames do, but the rush isn't over.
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

		// a start that is held back goes by its own steps, and the last ticks of its wait are silent too. a
		// wait that was never rushed is heard.
		bool test_rush_held_start( ) {
			speed_t speed;
			Rush    rush;
			rush.connect( speed.variables( ) );

			rush.wait_for_run( { true, false, false } );
			if( rush.goes( rush_t::run_start ) )
				return false;

			rush.wait_for_run( { true, false, true } );
			if( !speed.own( ) || !rush.goes( rush_t::run_start ) )
				return false;

			rush.wait_for_run( { true, false, false } );
			if( !speed.own( ) || !rush.goes( rush_t::run_start ) )
				return false;

			rush.wait_for_run( { } );
			return speed.own( ) && !rush.goes( rush_t::run_start );
		}

		// a frame runs the ticks it is told to at the player's own speed, for that frame alone.
		bool test_rush_step( ) {
			speed_t speed;
			Rush    rush;

			// nothing to do it with.
			rush.step( 1, 0.5f );

			rush.connect( speed.variables( ) );
			rush.set( rush_t::takeover, true );

			// at half speed two ticks take twice their time.
			rush.step( 2, 0.25f );
			if( speed.m_frame.m_fValue != 1.0f || speed.m_timescale.m_fValue != 0.5f || speed.m_cheats.m_nValue != 1 )
				return false;

			// standing still isn't 0, which is the frame's own time.
			rush.step( 0, 0.25f );
			if( speed.m_frame.m_fValue <= 0.0f || speed.m_frame.m_fValue > 0.001f )
				return false;

			// the frame after it hurries again.
			rush.frame( DemoPlayer{ } );
			if( !speed.fast( ) )
				return false;

			rush.set( rush_t::takeover, false );
			return speed.own( );
		}

		// a demo's skip needs no speed and ends by itself; what is set meanwhile stays; removed, all of it ends.
		bool test_rush_ends( ) {
			speed_t speed;
			Rush    rush;
			rush.connect( speed.variables( ) );

			// no demo plays, so none skips.
			rush.set( rush_t::demo_skip, true );
			const bool skips = rush.goes( rush_t::demo_skip ) && speed.own( );
			rush.frame( DemoPlayer{ } );

			if( !skips || rush.goes( rush_t::demo_skip ) )
				return false;

			// the player's own frame time.
			rush.set( rush_t::takeover, true );
			speed.m_frame.m_fValue = 2.0f;
			rush.set( rush_t::takeover, false );

			if( speed.m_frame.m_fValue != 2.0f || speed.m_cheats.m_nValue != 0 )
				return false;

			speed.m_frame.m_fValue = 0.0f;
			rush.wait_for_run( { false, true, true } );
			rush.remove( );

			return speed.own( ) && !rush.goes( rush_t::run_start );
		}

		constexpr test_t tests[]{
		    { "mixer_mute_signatures", test_mixer_mute_signatures },
		    { "mixgroup_set", test_mixgroup_set },
		    { "silenced_channels", test_silenced_channels },
		    { "silenced_ducking", test_silenced_ducking },
		    { "rush_fade", test_rush_fade },
		    { "short_rush", test_short_rush },
		    { "both_mutes", test_both_mutes },
		    { "rush_reasons", test_rush_reasons },
		    { "rush_held_start", test_rush_held_start },
		    { "rush_step", test_rush_step },
		    { "rush_ends", test_rush_ends },
		};
	}

	test_table_t mixer_mute_tests( ) noexcept {
		return make_table( tests );
	}
}
