#include "tests.h"
#include "abi.h"
#include "bridge/coop_logic.h"
#include "engine_signatures.h"
#include "bridge/online_guest.h"
#include "bridge/string_table_copy.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the setting's value and the host's sync lines.
		bool test_coop_text( ) {
			// a protocol number is read from the setting's text.
			std::int32_t protocol{ };
			if( !parse_coop_protocol( "1", protocol ) || protocol != 1 || !parse_coop_protocol( "12", protocol ) ||
			    protocol != 12 )
				return false;

			// anything that isn't a whole positive number is refused.

			for( const char* bad : { "", "0", "01", "-1", "1a", " 1", "99999999999" } ) {
				if( parse_coop_protocol( bad, protocol ) )
					return false;
			}

			if( parse_coop_protocol( nullptr, protocol ) )
				return false;

			// a sync line can't end or add a command.
			if( !coop_line_safe( "start 120 sp_a1_intro1" ) )
				return false;

			for( const char* bad : { "", "a;quit", "a\"b", "a\nb", "a\tb" } ) {
				if( coop_line_safe( bad ) )
					return false;
			}

			// the longest line passes, one more byte doesn't.
			std::string line( max_coop_line, 'a' );

			if( !coop_line_safe( line.c_str( ) ) )
				return false;

			line += 'a';
			return !coop_line_safe( line.c_str( ) ) && !coop_line_safe( nullptr ) && handle_index( 0x00050003u ) == 3;
		}

		// the host learns from the setting and says hello once; a stock guest
		// is taken for stock after ten seconds; a guest that leaves is asked again.
		bool test_coop_partner_host( ) {
			CoopPartnerTracker coop;

			// no role, no partner.
			coop.frame( coop_role_t::none, false, false, 0.0f );

			if( coop.partner( ) != coop_partner_t::none )
				return false;

			// hosting: unknown until a guest is in, and stock ten seconds after.
			coop.frame( coop_role_t::host, false, false, 1.0f );

			if( coop.partner( ) != coop_partner_t::unknown || coop.host_setting( "1" ) )
				return false;

			coop.frame( coop_role_t::host, false, true, 2.0f );

			if( coop.host_setting( "" ) || coop.partner( ) != coop_partner_t::unknown )
				return false;

			coop.frame( coop_role_t::host, false, true, 11.9f );

			if( coop.partner( ) != coop_partner_t::unknown )
				return false;

			coop.frame( coop_role_t::host, false, true, 12.0f );

			if( coop.partner( ) != coop_partner_t::stock || coop.protocol( ) != 0 )
				return false;

			// a late setting still counts; the hello goes once.
			if( !coop.host_setting( "1" ) || coop.partner( ) != coop_partner_t::p2sr || coop.protocol( ) != 1 ||
			    coop.host_setting( "1" ) )
				return false;

			if( coop.host_setting( "" ) || coop.partner( ) != coop_partner_t::stock )
				return false;

			// the guest left: the next one is asked and greeted again.
			coop.frame( coop_role_t::host, false, false, 13.0f );

			if( coop.partner( ) != coop_partner_t::unknown )
				return false;

			coop.frame( coop_role_t::host, false, true, 14.0f );

			if( !coop.host_setting( "2" ) || coop.protocol( ) != 2 )
				return false;

			// splitscreen has no channel.
			coop.frame( coop_role_t::host, true, true, 15.0f );
			return coop.partner( ) == coop_partner_t::splitscreen && !coop.host_setting( "1" ) &&
			       !coop.guest_hello( 1 ) && coop.protocol( ) == 0;
		}

		// a stock guest's setting is read host_setting_reads times, then no more until it comes back; a late setting
		// inside that counts, and a P2SR guest is read on, whatever it said before.
		bool test_coop_partner_reads( ) {
			CoopPartnerTracker coop;
			coop.frame( coop_role_t::host, false, true, 0.0f );

			// every read but the last comes back empty, then one with the setting.
			for( std::uint32_t read = 1; read < CoopPartnerTracker::host_setting_reads; ++read ) {
				if( !coop.host_reads_setting( ) || coop.host_setting( "" ) )
					return false;
			}

			if( !coop.host_setting( "3" ) || coop.partner( ) != coop_partner_t::p2sr )
				return false;

			// and a P2SR guest is read on past the cap.
			for( std::uint32_t read = 0; read < CoopPartnerTracker::host_setting_reads; ++read )
				coop.host_setting( "3" );

			if( !coop.host_reads_setting( ) )
				return false;

			// a P2SR guest's reads never spend the cap: one that doesn't parse
			// for a moment makes it stock, and the next read P2SR again.
			coop.host_setting( "" );

			if( coop.partner( ) != coop_partner_t::stock || !coop.host_reads_setting( ) )
				return false;

			coop.host_setting( "3" );

			if( coop.partner( ) != coop_partner_t::p2sr || coop.protocol( ) != 3 )
				return false;

			// a guest that comes back silent is stock once the reads are spent.
			coop.frame( coop_role_t::host, false, false, 1.0f );
			coop.frame( coop_role_t::host, false, true, 2.0f );

			for( std::uint32_t read = 0; read < CoopPartnerTracker::host_setting_reads; ++read )
				coop.host_setting( "" );

			coop.frame( coop_role_t::host, false, true, 13.0f );

			if( coop.host_reads_setting( ) || coop.host_setting( "3" ) || coop.partner( ) != coop_partner_t::stock )
				return false;

			// it reconnects: read again.
			coop.frame( coop_role_t::host, false, false, 14.0f );
			coop.frame( coop_role_t::host, false, true, 15.0f );

			return coop.host_reads_setting( ) && coop.host_setting( "3" );
		}

		// the guest counts only the time it plays, and the hello wins.
		bool test_coop_partner_guest( ) {
			CoopPartnerTracker coop;

			// a guest doesn't read the host's setting.
			coop.frame( coop_role_t::guest, false, false, 0.0f );

			if( coop.partner( ) != coop_partner_t::unknown || coop.host_setting( "1" ) )
				return false;

			// some seconds in and out of the game: still unknown.
			coop.frame( coop_role_t::guest, false, true, 30.0f );
			coop.frame( coop_role_t::guest, false, false, 35.0f );
			coop.frame( coop_role_t::guest, false, true, 50.0f );
			coop.frame( coop_role_t::guest, false, true, 59.0f );

			if( coop.partner( ) != coop_partner_t::unknown )
				return false;

			// the hello, with a protocol, makes the host P2SR and it stays.
			if( coop.guest_hello( 0 ) || !coop.guest_hello( 1 ) || coop.partner( ) != coop_partner_t::p2sr ||
			    coop.protocol( ) != 1 )
				return false;

			coop.frame( coop_role_t::guest, false, true, 70.0f );

			if( coop.partner( ) != coop_partner_t::p2sr )
				return false;

			// a new connection starts over, and a silent host is stock.
			coop.frame( coop_role_t::none, false, false, 71.0f );
			coop.frame( coop_role_t::guest, false, true, 72.0f );
			coop.frame( coop_role_t::guest, false, true, 82.0f );

			return coop.partner( ) == coop_partner_t::stock &&
			       std::strcmp( coop_partner_name( coop_partner_t::stock ), "stock" ) == 0;
		}

		// a net channel with INetChannelInfo's first 13 slots: each
		// average answers with its flow in the tenths, so the test sees which
		// flow was read.
		struct fake_channel_t {
			fake_channel_t( float latency, float loss, float choke ) noexcept
			    : m_latency{ latency }, m_loss{ loss }, m_choke{ choke } {
			}

			float m_latency;
			float m_loss;
			float m_choke;

			virtual void unused0( ) {
			}

			virtual void unused1( ) {
			}

			virtual void unused2( ) {
			}

			virtual void unused3( ) {
			}

			virtual void unused4( ) {
			}

			virtual void unused5( ) {
			}

			virtual void unused6( ) {
			}

			virtual void unused7( ) {
			}

			virtual void unused8( ) {
			}

			virtual void unused9( ) {
			}

			virtual float GetAvgLatency( int flow ) {
				return m_latency + 0.1f * static_cast< float >( flow );
			}

			virtual float GetAvgLoss( int flow ) {
				return m_loss + 0.1f * static_cast< float >( flow );
			}

			virtual float GetAvgChoke( int flow ) {
				return m_choke + 0.1f * static_cast< float >( flow );
			}
		};

		// the connection reads ping out, loss in and the server's choke: the host's outgoing flow, the guest's incoming
		// one; no channel is a waiting host or split screen, and numbers out of range are kept in it.
		bool test_coop_connection( ) {
			// a channel with known numbers.
			fake_channel_t channel{ 0.04f, 0.0f, 0.0f };
			auto*          info = reinterpret_cast< sdk::INetChannelInfo* >( &channel );
			const auto     near = []( float value, float expected ) { return std::fabs( value - expected ) < 1e-4f; };

			// each role reads its own flow.
			const coop_connection_t host  = read_coop_connection( coop_role_t::host, false, info );
			const coop_connection_t guest = read_coop_connection( coop_role_t::guest, false, info );
			const coop_connection_t local = read_coop_connection( coop_role_t::host, true, info );
			const bool              flows = host.m_link == coop_link_t::online && near( host.m_latency, 0.04f ) &&
			                   near( host.m_loss, 0.1f ) && near( host.m_choke, 0.0f ) &&
			                   guest.m_link == coop_link_t::online && near( guest.m_latency, 0.04f ) &&
			                   near( guest.m_loss, 0.1f ) && near( guest.m_choke, 0.1f ) &&
			                   local.m_link == coop_link_t::local && near( local.m_choke, 0.1f );

			// no role or no channel.
			const bool none    = read_coop_connection( coop_role_t::none, false, info ).m_link == coop_link_t::none;
			const bool waiting = read_coop_connection( coop_role_t::host, false, nullptr ).m_link ==
			                         coop_link_t::waiting &&
			                     read_coop_connection( coop_role_t::guest, true, nullptr ).m_link == coop_link_t::local;

			// numbers out of range are kept in it.
			channel                       = { -1.0f, 3.0f, std::numeric_limits< float >::quiet_NaN( ) };
			const coop_connection_t wrong = read_coop_connection( coop_role_t::host, false, info );
			const bool              kept  = wrong.m_latency == 0.0f && wrong.m_loss == 1.0f && wrong.m_choke == 0.0f;

			return flows && none && waiting && kept &&
			       std::strcmp( coop_link_name( coop_link_t::online ), "online" ) == 0;
		}

		// the four coop loading videos are kept from starting; any other
		// video, and a missing argument, plays as before.
		bool test_coop_loading_videos( ) {
			for( const char* video : coop_loading_videos ) {
				if( !coop_loading_video( video ) )
					return false;
			}

			return coop_loading_video( "COOP_BOTS_LOAD" ) && !coop_loading_video( "p2_menu01" ) &&
			       !coop_loading_video( "coop_bts_radar" ) && !coop_loading_video( "coop_bots_load_" ) &&
			       !coop_loading_video( "" ) && !coop_loading_video( nullptr );
		}

		// the level resumes at the first fullscreen 0 after the fadeout, once per level, and its transition is the
		// first transition video after it; outside coop or in challenge mode nothing is reported.
		bool test_coop_level_tracker( ) {
			CoopLevelTracker level;

			// no resume without a fadeout.
			if( level.fullscreen( 0, true ) )
				return false;

			// then once, at fullscreen 0.
			level.fadeout( );

			if( level.fullscreen( 1, true ) || !level.fullscreen( 0, true ) || level.fullscreen( 0, true ) )
				return false;

			// a second fadeout gives no second resume, but the transition is still to come.
			level.fadeout( );

			if( level.fullscreen( 0, true ) )
				return false;

			if( !level.transition( true ) || level.transition( true ) )
				return false;

			// the next level starts over: no fadeout yet, no resume. a video
			// before the resume (online coop's waiting or joining video) isn't the transition and doesn't use it up.
			level.level_end( );

			if( level.fullscreen( 0, true ) || level.transition( true ) )
				return false;

			level.fadeout( );

			if( level.transition( true ) )
				return false;

			if( !level.fullscreen( 0, true ) || !level.transition( true ) )
				return false;

			// challenge mode and single player: nothing, and nothing is used up.
			level.level_end( );
			level.fadeout( );

			if( level.fullscreen( 0, false ) || level.transition( false ) )
				return false;

			return level.fullscreen( 0, true ) && level.transition( true );
		}

		// after a load the server hears no confirmed tick but the full update's own, once the guest has it, and any
		// request for another one.
		bool test_confirmed_ticks( ) {
			ConfirmedTicks ticks;

			// before any load every tick is heard.
			const bool idle = ticks.accepts( 500, -1, false );

			// after one, only a request or the full update's own tick, once it has arrived.
			ticks.start( );
			const bool before  = !ticks.accepts( 500, -1, true );    // the full update isn't out yet
			const bool stale   = !ticks.accepts( 501, 120, false );  // from before the load
			const bool same    = !ticks.accepts( 120, 120, false );  // the same number, also from before it
			const bool older   = !ticks.accepts( 119, 120, true );
			const bool request = ticks.accepts( -1, 120, false ) && !ticks.accepts( 502, 120, false );
			const bool arrived = ticks.accepts( 120, 120, true ) && ticks.accepts( 121, -1, false );

			// a second load starts over; the level's end stops it.
			ticks.start( );
			const bool again = !ticks.accepts( 121, 90, false );
			ticks.stop( );

			return idle && before && stale && same && older && request && arrived && again &&
			       ticks.accepts( 121, 90, false );
		}

		// a savestate waits while the channel has anything reliable on its way, wherever the engine keeps it.
		bool test_nothing_reliable_waits( ) {
			struct channel_t {
				std::int32_t m_stream;
				std::int32_t m_waiting[ 2 ];
				std::int32_t m_received[ 2 ];
				std::int32_t m_parts[ 8 ][ 3 ];
			};

			// the channel's fields laid out as the engine's.
			game::online_guest_layout_t layout{ };
			layout.m_stream_bits       = offsetof( channel_t, m_stream );
			layout.m_waiting_messages  = offsetof( channel_t, m_waiting );
			layout.m_waiting_files     = layout.m_waiting_messages + 4;
			layout.m_received_messages = offsetof( channel_t, m_received );
			layout.m_received_files    = layout.m_received_messages + 4;
			layout.m_sub_channels      = offsetof( channel_t, m_parts );
			layout.m_sub_channel_size  = sizeof( channel_t::m_parts[ 0 ] );
			layout.m_sub_channel_count = 8;
			layout.m_sub_channel_state = 8;

			channel_t channel{ };

			// a free part keeps what it carried last.
			channel.m_parts[ 7 ][ 0 ] = 4;

			if( !nothing_reliable_waits( &channel, layout ) )
				return false;

			// anything on its way, in any of these fields, means waiting.
			for( std::int32_t* const field :
			     { &channel.m_stream, &channel.m_waiting[ 0 ], &channel.m_waiting[ 1 ], &channel.m_received[ 0 ],
			       &channel.m_received[ 1 ], &channel.m_parts[ 0 ][ 2 ], &channel.m_parts[ 7 ][ 2 ] } ) {
				*field = 1;

				if( nothing_reliable_waits( &channel, layout ) )
					return false;

				*field = 0;
			}

			return true;
		}

		struct entry_t {
			std::string m_name;
			std::string m_data;
			bool        m_sent;
		};

		struct table_t {
			std::vector< entry_t > m_entries;
			std::size_t            m_room{ 8 };

			int GetNumStrings( ) const {
				return static_cast< int >( m_entries.size( ) );
			}

			const char* GetString( int index ) const {
				return m_entries[ static_cast< std::size_t >( index ) ].m_name.c_str( );
			}

			const void* GetStringUserData( int index, int* size ) const {
				const std::string& data = m_entries[ static_cast< std::size_t >( index ) ].m_data;
				*size                   = static_cast< int >( data.size( ) );

				return data.empty( ) ? nullptr : data.data( );
			}

			// as the engine's: an entry is sent only when its data changes.
			void SetStringUserData( int index, int size, const void* data ) {
				entry_t&          entry = m_entries[ static_cast< std::size_t >( index ) ];
				const std::string next  = data ? std::string( static_cast< const char* >( data ),
				                                              static_cast< std::size_t >( size ) )
				                               : std::string{ };
				entry.m_sent            = entry.m_sent || next != entry.m_data;
				entry.m_data            = next;
			}

			int AddString( bool, const char* name, int size, const void* data ) {
				if( m_entries.size( ) >= m_room )
					return 0xffff;

				m_entries.push_back(
				    { name,
				      data ? std::string( static_cast< const char* >( data ), static_cast< std::size_t >( size ) )
				           : std::string{ },
				      true } );

				return GetNumStrings( ) - 1;
			}
		};

		// one entry of the table that was put back.
		bool entry_is( const table_t& loaded, std::size_t index, const char* name, const std::string& data,
		               bool sent ) {
			const entry_t& entry = loaded.m_entries[ index ];
			return entry.m_name == name && entry.m_data == data && entry.m_sent == sent;
		}

		// after a load every index of the server's string tables means
		// what it meant to the guest before it.
		bool test_string_table_copy( ) {
			// the table as it was saved, then changed: two entries differ and two are new.
			const table_t saved{ { { "same", "a", false }, { "changed", "old", false }, { "emptied", "", false } } };
			table_t       before         = saved;
			before.m_entries[ 1 ].m_data = "new";
			before.m_entries[ 2 ].m_data = "x";
			before.m_entries.push_back( { "cube", "", false } );
			before.m_entries.push_back( { "turret", std::string( "\0b", 2 ), false } );
			StringTableCopy copy;
			copy.take( before );

			// put back on the loaded table: only what differs is sent.
			table_t    loaded = saved;
			const auto result = copy.put_back( loaded );

			const bool back = result.m_added == 2 && result.m_moved == 0 && result.m_changed == 2 &&
			                  loaded.m_entries.size( ) == 5 && entry_is( loaded, 0, "same", "a", false ) &&
			                  entry_is( loaded, 1, "changed", "old", true ) &&
			                  entry_is( loaded, 2, "emptied", "", true ) && entry_is( loaded, 3, "cube", "", true ) &&
			                  entry_is( loaded, 4, "turret", std::string( "\0b", 2 ), true );

			// a full table: the entry that finds no room is counted.
			table_t full     = saved;
			full.m_room      = 4;
			const auto moved = copy.put_back( full );

			// nothing new since the save: nothing is sent.
			table_t untouched = saved;
			copy.take( untouched );
			const auto none = copy.put_back( untouched );

			return back && moved.m_added == 2 && moved.m_moved == 1 && !none.m_added && !none.m_changed &&
			       !untouched.m_entries[ 0 ].m_sent;
		}

		constexpr test_t tests[]{
		    { "coop_text", test_coop_text },
		    { "coop_partner_host", test_coop_partner_host },
		    { "coop_partner_reads", test_coop_partner_reads },
		    { "coop_partner_guest", test_coop_partner_guest },
		    { "coop_connection", test_coop_connection },
		    { "coop_loading_videos", test_coop_loading_videos },
		    { "coop_level_tracker", test_coop_level_tracker },
		    { "confirmed_ticks", test_confirmed_ticks },
		    { "nothing_reliable_waits", test_nothing_reliable_waits },
		    { "string_table_copy", test_string_table_copy },
		};
	}

	test_table_t coop_bridge_tests( ) noexcept {
		return make_table( tests );
	}
}
