#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr {

	namespace sdk {
		class INetworkStringTableContainer;
	}

	// a string table as it was just before a load. an online guest keeps every
	// entry the load takes from the server, so an index must go on meaning the
	// same (docs/re/savestates_online.md, "The string tables"). table_t is
	// sdk::INetworkStringTable, or a test's own.
	class StringTableCopy {
	public:
		struct result_t {
			int m_added;    // entries added again
			int m_moved;    // of those, the ones that got another index
			int m_changed;  // entries the load gave other data
		};

		template < typename table_t >
		void take( table_t& table ) {
			m_entries.clear( );
			const int count = table.GetNumStrings( );
			m_entries.reserve( static_cast< std::size_t >( count > 0 ? count : 0 ) );

			for( int index = 0; index < count; ++index ) {
				const char* const name = table.GetString( index );
				m_entries.push_back( { name ? name : "", data_of( table, index ) } );
			}
		}

		// after the load: the entries it took are added again, in their order,
		// and those it gave other data are marked as changed, so the guest gets
		// that data too.
		template < typename table_t >
		result_t put_back( table_t& table ) const {
			result_t  result{ };
			const int count = static_cast< int >( m_entries.size( ) );

			const int kept = table.GetNumStrings( );
			for( int index = 0; index < kept && index < count; ++index ) {
				const data_t  data = data_of( table, index );
				const data_t& then = m_entries[ static_cast< std::size_t >( index ) ].m_data;
				if( data == then )
					continue;

				// the table only marks an entry whose data changes.
				table.SetStringUserData( index, size_of( then ), pointer_to( then ) );
				table.SetStringUserData( index, size_of( data ), pointer_to( data ) );
				++result.m_changed;
			}

			for( int index = kept; index < count; ++index ) {
				const entry_t& entry = m_entries[ static_cast< std::size_t >( index ) ];
				++result.m_added;

				if( table.AddString( true, entry.m_name.c_str( ), size_of( entry.m_data ),
				                     pointer_to( entry.m_data ) ) != index )
					++result.m_moved;
			}

			return result;
		}

	private:
		using data_t = std::vector< std::uint8_t >;

		struct entry_t {
			std::string m_name;
			data_t      m_data;
		};

		static int size_of( const data_t& data ) noexcept {
			return static_cast< int >( data.size( ) );
		}

		static const void* pointer_to( const data_t& data ) noexcept {
			return data.empty( ) ? nullptr : data.data( );
		}

		template < typename table_t >
		static data_t data_of( table_t& table, int index ) {
			int               size = 0;
			const auto* const data = static_cast< const std::uint8_t* >( table.GetStringUserData( index, &size ) );

			return data && size > 0 ? data_t( data, data + size ) : data_t{ };
		}

		std::vector< entry_t > m_entries;
	};

	// every table of the server, around one load with an online guest.
	class ServerStringTables {
	public:
		void take( sdk::INetworkStringTableContainer& tables );

		// says in the console when an entry got another index.
		void put_back( sdk::INetworkStringTableContainer& tables ) const;

	private:
		std::vector< StringTableCopy > m_tables;
	};

}
