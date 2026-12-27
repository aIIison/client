#include "unsaved_marks.h"

#include "engine/engine_server.h"
#include "vstdlib/key_values_system.h"

#include <cstring>

namespace p2sr {
	namespace {
		constexpr const char* save_command{ "write_stats" };
		constexpr const char* finished_map{ "MP.complete." };

		const char* symbol_name( void* context, std::int32_t case_sensitive ) {
			return static_cast< sdk::IKeyValuesSystem* >( context )->GetStringForSymbol( case_sensitive );
		}
	}

	bool saves_finished_maps( const sdk::key_symbols_t& symbols, const sdk::KeyValues* command ) noexcept {
		if( std::strcmp( sdk::key_name( symbols, command ), save_command ) != 0 )
			return false;

		for( const sdk::KeyValues* value = command->m_pSub; value; value = value->m_pPeer ) {
			if( std::strncmp( sdk::key_name( symbols, value ), finished_map, std::strlen( finished_map ) ) == 0 )
				return true;
		}

		return false;
	}

	bool UnsavedMarks::install( sdk::IVEngineServer* server, const Module& engine, sdk::IKeyValuesSystem* keys ) {
		if( !server || !keys )
			return false;

		m_keys       = keys;
		m_keeps_back = false;

		return m_ClientCommandKeyValues.install< &ClientCommandKeyValues >( &server->ClientCommandKeyValues, engine );
	}

	void UnsavedMarks::remove( ) {
		m_keeps_back = false;
		m_ClientCommandKeyValues.remove( );
	}

	void UnsavedMarks::begin( ) noexcept {
		m_kept_back  = 0;
		m_keeps_back = installed( );
	}

	std::int32_t UnsavedMarks::end( ) noexcept {
		m_keeps_back = false;
		return m_kept_back;
	}

	void UnsavedMarks::ClientCommandKeyValues( sdk::IVEngineServer* server, void* client, sdk::KeyValues* command ) {
		if( !m_keeps_back || !saves_finished_maps( { nullptr, &symbol_name, m_keys }, command ) ) {
			m_ClientCommandKeyValues.original( server, client, command );
			return;
		}

		++m_kept_back;
		free_command( command );
	}

	// the engine owns the command and frees it once it is sent. its values are numbers, so there is no text to free.
	void UnsavedMarks::free_command( sdk::KeyValues* command ) {
		sdk::KeyValues* value = command->m_pSub;

		while( value ) {
			sdk::KeyValues* const next = value->m_pPeer;
			m_keys->FreeKeyValuesMemory( value );
			value = next;
		}

		m_keys->FreeKeyValuesMemory( command );
	}

}
