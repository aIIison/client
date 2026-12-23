#include "ui_backend.h"

#include "elements/ui_list.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

// the UiBackend's data models: making them, binding what a screen shows,
// marking what changed, and a screen's events on their way to the game thread.

namespace p2sr {
	namespace {
		// a form control keeps its own value, which its events hand over
		// (a text field's change): raise_event's holds.
		bool keeps_own_value( const Rml::Element* element ) {
			if( !element )
				return false;

			const Rml::String& tag = element->GetTagName( );
			return tag == "input" || tag == "textarea" || tag == "select";
		}

		// a model's constructors: the screens' context's and the HUD's.
		std::array< Rml::DataModelConstructor*, 2 > constructors( void* screens, void* hud ) {
			return { static_cast< Rml::DataModelConstructor* >( screens ),
			         static_cast< Rml::DataModelConstructor* >( hud ) };
		}

		// a value of a model, bound as its kind.
		void bind( Rml::DataModelConstructor& constructor, const ui_command_t& command ) {
			switch( command.m_type ) {
			case ui_value_t::toggle:
				constructor.Bind( command.m_name, static_cast< bool* >( command.m_pointer ) );
				break;
			case ui_value_t::integer:
				constructor.Bind( command.m_name, static_cast< int* >( command.m_pointer ) );
				break;
			case ui_value_t::decimal:
				constructor.Bind( command.m_name, static_cast< float* >( command.m_pointer ) );
				break;
			case ui_value_t::text: {
				const char*       buffer   = static_cast< const char* >( command.m_pointer );
				const std::size_t capacity = command.m_capacity;
				constructor.BindFunc( command.m_name, [ buffer, capacity ]( Rml::Variant& value ) {
					value = Rml::String( buffer, strnlen( buffer, capacity ) );
				} );
				break;
			}
			}
		}
	}

	ui_model_t UiBackend::allocate_model( ) noexcept {
		for( std::size_t index = 0; index < max_models; ++index ) {
			bool expected{ };
			if( m_models[ index ].m_used.compare_exchange_strong( expected, true, std::memory_order_acq_rel ) ) {
				m_models[ index ].m_variable_count.store( 0, std::memory_order_relaxed );
				m_models[ index ].m_all_dirty.store( false, std::memory_order_relaxed );

				return static_cast< ui_model_t >( index + 1 );
			}
		}

		return invalid_model;
	}

	bool UiBackend::add_variable( ui_model_t model, const char* name ) noexcept {
		if( model == invalid_model || model > max_models || !name )
			return false;

		model_t&          slot  = m_models[ model - 1 ];
		const std::size_t count = slot.m_variable_count.load( std::memory_order_relaxed );

		const std::size_t size = std::strlen( name );
		if( count >= max_variables || size == 0 || size >= sizeof( slot.m_variables[ count ].m_name ) )
			return false;

		std::memcpy( slot.m_variables[ count ].m_name, name, size + 1 );
		slot.m_variables[ count ].m_dirty.store( false, std::memory_order_relaxed );
		slot.m_variable_count.store( count + 1, std::memory_order_release );

		return true;
	}

	void UiBackend::mark_dirty( ui_model_t model, const char* name ) noexcept {
		if( model == invalid_model || model > max_models || !name )
			return;

		model_t&          slot  = m_models[ model - 1 ];
		const std::size_t count = slot.m_variable_count.load( std::memory_order_acquire );
		for( std::size_t index = 0; index < count; ++index ) {
			if( std::strcmp( slot.m_variables[ index ].m_name, name ) == 0 ) {
				slot.m_variables[ index ].m_dirty.store( true, std::memory_order_release );
				return;
			}
		}
	}

	void UiBackend::mark_all_dirty( ui_model_t model ) noexcept {
		if( model != invalid_model && model <= max_models )
			m_models[ model - 1 ].m_all_dirty.store( true, std::memory_order_release );
	}

	std::uint32_t UiBackend::model_generation( ui_model_t model ) const noexcept {
		return model != invalid_model && model <= max_models
		           ? m_models[ model - 1 ].m_generation.load( std::memory_order_relaxed )
		           : 0;
	}

	bool UiBackend::raise_event( const ui_event_binding_t& binding, const char* const* arguments, std::size_t count,
	                             bool holds ) noexcept {
		if( !binding.m_callback || binding.m_model == invalid_model || binding.m_model > max_models )
			return false;

		ui_event_t* event = m_events.reserve( );
		if( !event ) {
			m_warnings.fetch_add( 1, std::memory_order_relaxed );
			return false;
		}

		event->m_binding = binding;
		event->m_holds   = holds;
		event->set_arguments( arguments, count );

		// counted before the game thread can see it, so the frame that raised
		// it already holds the model's values back.
		if( holds )
			m_models[ binding.m_model - 1 ].m_held.fetch_add( 1, std::memory_order_relaxed );

		m_events.publish( );

		return true;
	}

	std::size_t UiBackend::run_events( ) {
		std::size_t ran{ };
		while( ui_event_t* event = m_events.front( ) ) {
			const ui_event_binding_t& binding = event->m_binding;
			model_t&                  model   = m_models[ binding.m_model - 1 ];
			if( model.m_generation.load( std::memory_order_relaxed ) == binding.m_generation ) {
				const char*       arguments[ ui_event_t::max_arguments ]{ };
				const std::size_t count = event->arguments( arguments );
				binding.m_callback( binding.m_context, arguments, count );
				++ran;
			}

			// what the callback wrote is seen by the frame that sees the
			// hold end.
			if( event->m_holds )
				model.m_held.fetch_sub( 1, std::memory_order_release );

			m_events.pop( );
		}

		m_sounds.play_pending( );

		return ran;
	}

	void UiBackend::create_model( const ui_command_t& command ) {
		// in both contexts, so a HUD element and a screen can share it
		// (the chat feed and the chat box, a mod's element and screen).
		model_t& model       = m_models[ command.m_model - 1 ];
		auto*    constructor = new Rml::DataModelConstructor{ m_context->CreateDataModel( command.m_name ) };

		auto* hud = new Rml::DataModelConstructor{ m_hud_context->CreateDataModel( command.m_name ) };
		if( !*constructor || !*hud ) {
			if( *constructor )
				m_context->RemoveDataModel( command.m_name );

			if( *hud )
				m_hud_context->RemoveDataModel( command.m_name );

			delete constructor;
			delete hud;
			model.m_used.store( false, std::memory_order_release );

			return;
		}

		model.m_name       = command.m_name;
		model.m_handle     = constructor;
		model.m_hud_handle = hud;
	}

	void UiBackend::destroy_model( ui_model_t id ) {
		model_t& model = m_models[ id - 1 ];
		free_constructors( model );
		m_context->RemoveDataModel( model.m_name );
		m_hud_context->RemoveDataModel( model.m_name );
		model.m_lists.clear( );
		model.m_variable_count.store( 0, std::memory_order_relaxed );
		model.m_used.store( false, std::memory_order_release );
	}

	void UiBackend::free_constructors( model_t& model ) {
		for( Rml::DataModelConstructor* constructor : constructors( model.m_handle, model.m_hud_handle ) )
			delete constructor;

		model.m_handle     = nullptr;
		model.m_hud_handle = nullptr;
	}

	void UiBackend::bind_value( const ui_command_t& command ) {
		const model_t& model = m_models[ command.m_model - 1 ];
		for( Rml::DataModelConstructor* constructor : constructors( model.m_handle, model.m_hud_handle ) ) {
			if( constructor )
				bind( *constructor, command );
		}
	}

	void UiBackend::bind_list( const ui_command_t& command ) {
		model_t& model = m_models[ command.m_model - 1 ];
		if( !model.m_handle )
			return;

		auto list = std::make_shared< UiListDefinition >( command.m_pointer, command.m_row_size, command.m_row_count );

		for( const ui_command_t::field_t& field : command.m_fields )
			list->m_row.m_members.push_back(
			    { field.m_name, field.m_offset,
			      std::make_unique< UiFieldDefinition >( field.m_type, field.m_capacity ) } );

		bool bound = false;

		for( Rml::DataModelConstructor* constructor : constructors( model.m_handle, model.m_hud_handle ) )
			bound = constructor->BindCustomDataVariable( command.m_name,
			                                             Rml::DataVariable( list.get( ), list.get( ) ) ) ||
			        bound;

		if( bound )
			model.m_lists.push_back( std::move( list ) );
	}

	void UiBackend::bind_event( const ui_command_t& command ) {
		const model_t& model = m_models[ command.m_model - 1 ];
		if( !model.m_handle )
			return;

		// RmlUi calls this where it handles input; the callback runs on
		// the game thread (raise_event).
		const ui_event_binding_t binding{ command.m_event, command.m_pointer, command.m_model, command.m_generation };
		const auto               raise = [ this, binding ]( Rml::DataModelHandle, Rml::Event& event,
                                              const Rml::VariantList& arguments ) {
            std::array< Rml::String, ui_event_t::max_arguments > texts;
            const char*                                          pointers[ ui_event_t::max_arguments ]{ };

            const std::size_t count = std::min( arguments.size( ), ui_event_t::max_arguments );
            for( std::size_t index = 0; index < count; ++index ) {
                texts[ index ]    = arguments[ index ].Get< Rml::String >( );
                pointers[ index ] = texts[ index ].c_str( );
            }

            raise_event( binding, pointers, count, keeps_own_value( event.GetTargetElement( ) ) );
		};

		for( Rml::DataModelConstructor* constructor : constructors( model.m_handle, model.m_hud_handle ) )
			constructor->BindEventCallback( command.m_name, raise );
	}
}
