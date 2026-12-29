#include "demo_stamps.h"

// what native mods write into a demo (PluginDataHost): the name each library registers, and its data under it.
namespace p2sr::demos {
	bool DemoStamps::register_name( const char* library, const char* name, std::uint8_t version ) {
		if( !library || !stamp::valid_name( name ) )
			return false;

		// SAR's is reserved, the client's is its own, and a library has one name only.
		const std::string folded = fold_path( library );
		const std::string lower  = fold_path( name );

		if( lower == "sar" || lower == fold_path( stamp::client_name ) || m_bindings.count( folded ) )
			return false;

		// a name is one library's, in any case.
		for( const auto& [ other, binding ] : m_bindings ) {
			if( fold_path( binding.m_name ) == lower )
				return false;
		}

		m_bindings[ folded ] = { name, version };

		// the record in effect lists the name before the mod's first message.
		if( m_stamping )
			write_record( false );

		return true;
	}

	bool DemoStamps::write( const char* library, const void* data, std::size_t size ) {
		// does the library have a name?
		const auto binding = library ? m_bindings.find( fold_path( library ) ) : m_bindings.end( );

		if( binding == m_bindings.end( ) || !m_recording )
			return false;

		if( size && !data )
			return false;

		// its data goes in under that name.
		const auto& [ name, version ] = binding->second;
		stamp::MessageWriter message  = stamp::plugin_data( name.c_str( ), version );
		message.bytes( data, size );

		if( !message.ok( ) )
			return false;

		write( message, stream_t::mods );

		return true;
	}

	void DemoStamps::libraries_changed( ) {
		if( m_stamping )
			write_record( false );
	}

	void DemoStamps::set_start_listener( start_fn_t listener, void* context ) {
		m_start_listener = listener;
		m_start_context  = context;
	}
}
