#include "string_table_copy.h"

#include "console.h"
#include "interfaces/string_tables.h"

namespace p2sr {

	void ServerStringTables::take( sdk::INetworkStringTableContainer& tables ) {
		const int count = tables.GetNumTables( );
		m_tables.assign( static_cast< std::size_t >( count > 0 ? count : 0 ), { } );

		for( int index = 0; index < count; ++index )
			if( sdk::INetworkStringTable* const table = tables.GetTable( index ) )
				m_tables[ static_cast< std::size_t >( index ) ].take( *table );
	}

	void ServerStringTables::put_back( sdk::INetworkStringTableContainer& tables ) const {
		for( std::size_t index = 0; index < m_tables.size( ); ++index ) {
			sdk::INetworkStringTable* const table = tables.GetTable( static_cast< int >( index ) );
			if( !table )
				continue;

			const StringTableCopy::result_t result = m_tables[ index ].put_back( *table );
			if( result.m_moved )
				console_print( "[p2sr] savestate: %d of %d new entries of %s got another number; your partner may see "
				               "wrong things until the next level\n",
				               result.m_moved, result.m_added, table->GetTableName( ) );
		}
	}

}
