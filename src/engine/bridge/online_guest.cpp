#include "online_guest.h"

#include "interface_factory.h"
#include "interfaces/engine.h"
#include "interfaces/string_tables.h"
#include "module.h"

#include <cstring>

namespace p2sr {

	namespace {

		template < typename value_t >
		value_t read( const void* object, std::ptrdiff_t offset ) noexcept {
			value_t value;
			std::memcpy( &value, static_cast< const std::uint8_t* >( object ) + offset, sizeof( value ) );

			return value;
		}

		void write( std::uint8_t* object, std::ptrdiff_t offset, std::int32_t value ) noexcept {
			std::memcpy( object + offset, &value, sizeof( value ) );
		}

	}

	OnlineGuest* OnlineGuest::m_instance{ };

	bool nothing_reliable_waits( const void* channel, const game::online_guest_layout_t& layout ) noexcept {
		for( const std::ptrdiff_t count : { layout.m_stream_bits, layout.m_waiting_messages, layout.m_waiting_files,
		                                    layout.m_received_messages, layout.m_received_files } )
			if( read< std::int32_t >( channel, count ) != 0 )
				return false;

		for( std::ptrdiff_t index = 0; index < layout.m_sub_channel_count; ++index )
			if( read< std::int32_t >( channel, layout.m_sub_channels + index * layout.m_sub_channel_size +
			                                       layout.m_sub_channel_state ) != 0 )
				return false;

		return true;
	}

	OnlineGuest::~OnlineGuest( ) {
		remove( );
	}

	bool OnlineGuest::install( const Module& engine, const game::engine_signatures_t& signatures ) {
		if( !signatures.acknowledged_framecount )
			return false;

		for( const char* const check : signatures.online_guest_checks )
			if( !engine.find( check ) )
				return false;

		const Address acknowledged = engine.find( signatures.acknowledged_framecount );
		auto* const   tables       = sdk::InterfaceFactory{ engine }.get< sdk::INetworkStringTableContainer >( );
		if( !acknowledged || !tables )
			return false;

		m_signatures   = &signatures;
		m_acknowledged = acknowledged.as< void* >( );
		m_tables       = tables;
		m_unavailable  = nullptr;
		m_instance     = this;

		return true;
	}

	void OnlineGuest::remove( ) {
		m_acknowledged_hook.remove( );
		m_ticks.stop( );
		m_loaded_client = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	std::uint8_t* OnlineGuest::client( sdk::INetChannelInfo* channel ) const noexcept {
		// the channel's message handler is a base class inside the client object.
		auto* const handler = reinterpret_cast< std::uint8_t* >( channel->GetMsgHandler( ) );
		if( !handler )
			return nullptr;

		std::uint8_t* const client = handler - m_signatures->online_guest.m_client_handler;
		return read< const void* >( client, m_signatures->online_guest.m_client_channel ) == channel ? client : nullptr;
	}

	OnlineGuest::connection_t OnlineGuest::connection( bool online, sdk::INetChannelInfo* channel ) const noexcept {
		return channel ? connection_t{ online, channel,
		                               read< double >( channel, m_signatures->online_guest.m_connect_time ) }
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

		std::uint8_t* const guest = client( channel );
		if( !guest )
			return "your partner's connection wasn't found";

		if( !m_acknowledged_hook.installed( ) ) {
			void** const slot_of = *reinterpret_cast< void*** >( guest ) + m_signatures->acknowledged_framecount_slot;
			if( *slot_of != m_acknowledged ||
			    !m_acknowledged_hook.install( slot_of, reinterpret_cast< void* >( &UpdateAcknowledgedFramecount ) ) )
				return "your partner's connection couldn't be followed";
		}

		return nullptr;
	}

	savestates::kept_span_t OnlineGuest::kept( sdk::INetChannelInfo* channel ) const noexcept {
		return { reinterpret_cast< std::uint8_t* >( channel ) + m_signatures->online_guest.m_counters,
		         m_signatures->online_guest.m_counter_bytes, 0, 1 };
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
		std::uint8_t* const guest = client( channel );
		if( !guest )
			return;

		// no tick confirmed and none waited for: the next snapshot is a full
		// update. the ones the restored server has are from the save, and the
		// guest dropped those frames long ago.
		write( guest, m_signatures->online_guest.m_client_confirmed_tick, -1 );
		write( guest, m_signatures->online_guest.m_client_full_update_tick, -1 );

		// the tables' entries put back carry the save's own tick, which the
		// guest may have confirmed already: one less, and they are sent.
		const std::ptrdiff_t tables_tick = m_signatures->online_guest.m_client_tables_tick;
		write( guest, tables_tick, read< std::int32_t >( guest, tables_tick ) - 1 );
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

	bool P2SR_THISCALL_HOOK OnlineGuest::UpdateAcknowledgedFramecount( void* client P2SR_EDX, int tick ) {
		OnlineGuest* const guest = m_instance;
		if( client == guest->m_loaded_client ) {
			const game::online_guest_layout_t& layout  = guest->m_signatures->online_guest;
			const void* const                  channel = read< const void* >( client, layout.m_client_channel );

			if( !guest->m_ticks.accepts( tick, read< std::int32_t >( client, layout.m_client_full_update_tick ),
			                             channel && nothing_reliable_waits( channel, layout ) ) )
				return true;
		}

		return guest->m_acknowledged_hook.previous< acknowledged_fn_t >( )( client, tick );
	}

}
