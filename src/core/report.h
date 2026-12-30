#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the client is really doing now, for the demos: each component says it in its report( ) (docs/style.md, "What
// adds itself"). it is asked once a tick while a demo records, so a pass only mixes the values into a hash; a text is
// made of a state that changed, and of no other.
namespace p2sr {
	class Report {
	public:
		// "precise cap=300", for a state that isn't what the pass before found.
		using changed_fn_t = void ( * )( void* context, const char* name, const char* text );

		// the most values of one state, and the bytes of all their texts together.
		static constexpr std::size_t max_values{ 32 };
		static constexpr std::size_t max_text{ 768 };

		// -- what a component calls --

		// a state begins, and the values after it are its own. a component always names the same ones, in the same order.
		// both texts stay as long as the client.
		void state( const char* name, const char* word ) noexcept;

		void value( const char* name, bool on ) noexcept;
		void value( const char* name, int value ) noexcept;
		void value( const char* name, double value ) noexcept;

		// this one is copied. null or empty is "none", and a space is written as '_'.
		void value( const char* name, const char* text ) noexcept;

		// -- a pass --

		void start( changed_fn_t changed, void* context ) noexcept;
		void finish( );

		// the next pass tells of every state.
		void forget( ) noexcept {
			m_hashes.clear( );
		}

		// how many of the states that the last pass told had no room for all their values. their texts end in
		// "[cut here]".
		std::uint32_t cut_states( ) const noexcept {
			return m_cut_states;
		}

	private:
		enum class kind_t : std::uint8_t {
			toggle,
			number,
			decimal,
			text,
		};

		struct value_t {
			const char* m_name;
			kind_t      m_kind;
			double      m_number;  // for a text, where it begins in m_texts
		};

		void        add( const char* name, kind_t kind, double number ) noexcept;
		void        mix( std::uint64_t bits ) noexcept;
		void        cut( ) noexcept;
		void        end_state( );
		std::string text( ) const;

		// the state now.
		const char*                       m_name{ };
		const char*                       m_word{ };
		std::uint64_t                     m_hash{ };
		std::array< value_t, max_values > m_values{ };
		std::size_t                       m_value_count{ };
		std::array< char, max_text >      m_texts{ };
		std::size_t                       m_text_size{ };
		bool                              m_cut{ };

		// each state's hash of the pass before, and which one is next.
		std::vector< std::uint64_t > m_hashes;
		std::size_t                  m_place{ };

		changed_fn_t m_changed{ };
		void*        m_context{ };

		std::uint32_t m_cut_states{ };
	};
}
