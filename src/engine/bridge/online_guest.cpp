#include "online_guest.h"

#include "engine/string_tables.h"
#include "game_modules.h"
#include "interface_factory.h"

namespace p2sr {

	OnlineGuest* OnlineGuest::m_instance{ };

	bool nothing_reliable_waits( const sdk::CNetChan& channel ) noexcept {
		if( channel.reliable_bits != 0 || channel.waiting_messages != 0 || channel.waiting_files != 0 ||
		    channel.received_messages != 0 || channel.received_files != 0 )
			return false;

		for( const sdk::CNetChan::subchannel_t& part : channel.subchannels )
			if( part.state != 0 )
				return false;

		return true;
	}

	OnlineGuest::~OnlineGuest( ) {
		remove( );
	}

	bool OnlineGuest::install( ) {
		for( const Signature& check : sdk::online_guest_checks )
			if( check.ported( ) && !check.find( ) )
				return false;

		const auto  acknowledged = &sdk::CGameClient::own_UpdateAcknowledgedFramecount;
		auto* const tables       = sdk::InterfaceFactory{ sdk::engine( ) }.get< sdk::INetworkStringTableContainer >( );
		if( !acknowledged || !tables )
			return false;

		m_acknowledged = acknowledged.m_address;
		m_tables       = tables;
		m_unavailable  = nullptr;
		m_instance     = this;

		return true;
	}

	void OnlineGuest::remove( ) {
		m_UpdateAcknowledgedFramecount.remove( );
		m_ticks.stop( );
		m_loaded_client = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	sdk::CGameClient* OnlineGuest::client( sdk::INetChannelInfo* channel ) const noexcept {
		sdk::CGameClient* const client = sdk::CGameClient::of( channel->GetMsgHandler( ) );
		return client && client->m_NetChannel == &channel->channel( ) ? client : nullptr;
	}

	OnlineGuest::connection_t OnlineGuest::connection( bool online, sdk::INetChannelInfo* channel ) const noexcept {
		return channel ? connection_t{ online, channel, channel->channel( ).connect_time }
		               : connection_t{ online, nullptr, 0.0 };
	}

	const char* OnlineGuest::refuses( bool online, sdk::INetChannelInfo* channel, bool load, std::size_t slot ) {
		if( online && m_unavailable )
			return m_unavailable;

		if( load ) {
			const connection_t now  = connection( online, channel );
			const connection_t then = m_connections[ slot ];
			if( now.m_online != then.m_online )
				return "it's from another game";

			if( now.m_channel != then.m_channel || now.m_since != then.m_since )
				return channel ? "it's from before your partner joined this level"
				               : "your partner has left since it was saved";
		}

		if( !channel )
			return nullptr;

		sdk::CGameClient* const guest = client( channel );
		if( !guest )
			return "your partner's connection wasn't found";

		if( !m_UpdateAcknowledgedFramecount.installed( ) ) {
			const auto entry = &guest->UpdateAcknowledgedFramecount;
			if( entry.function( ) != m_acknowledged ||
			    !m_UpdateAcknowledgedFramecount.install_on_top_in_object< &UpdateAcknowledgedFramecount >( entry ) )
				return "your partner's connection couldn't be followed";
		}

		return nullptr;
	}

	savestates::kept_span_t OnlineGuest::kept( sdk::INetChannelInfo* channel ) const noexcept {
		auto& counters = channel->channel( ).packet_counters;
		return { counters, sizeof( counters ), 0, 1 };
	}

	void OnlineGuest::saved( bool online, sdk::INetChannelInfo* channel, std::size_t slot ) noexcept {
		m_connections[ slot ] = connection( online, channel );
	}

	ServerStringTables OnlineGuest::string_tables( ) const {
		ServerStringTables tables;
		tables.take( *m_tables );

		return tables;
	}

	void OnlineGuest::loaded( sdk::INetChannelInfo* channel, const ServerStringTables& tables ) {
		tables.put_back( *m_tables );
		sdk::CGameClient* const guest = client( channel );
		if( !guest )
			return;

		// no tick confirmed and none waited for: the next snapshot is a full
		// update. the ones the restored server has are from the save, and the
		// guest dropped those frames long ago.
		guest->acknowledged_tick   = -1;
		guest->m_nForceWaitForTick = -1;

		// the tables' entries put back carry the save's own tick, which the
		// guest may have confirmed already: one less, and they are sent.
		--guest->acknowledged_tables_tick;
		m_loaded_client = guest;
		m_ticks.start( );
	}

	void OnlineGuest::level_shutdown( ) noexcept {
		m_ticks.stop( );
		m_loaded_client = nullptr;

		for( connection_t& connection : m_connections )
			if( connection.m_channel )
				connection.m_since = -1.0;
	}

	bool OnlineGuest::UpdateAcknowledgedFramecount( sdk::CGameClient* client, int tick ) {
		OnlineGuest* const guest = m_instance;
		if( client == guest->m_loaded_client ) {
			const sdk::CNetChan* const channel = client->m_NetChannel;
			const bool                 arrived = channel && nothing_reliable_waits( *channel );

			if( !guest->m_ticks.accepts( tick, client->m_nForceWaitForTick, arrived ) )
				return true;
		}

		return m_UpdateAcknowledgedFramecount.original( client, tick );
	}

}
