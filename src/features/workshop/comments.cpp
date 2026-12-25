#include "comments.h"

#include "http_body.h"
#include "version.h"

#include <cstdio>
#include <string>
#include <utility>

namespace p2sr::workshop {
	namespace {
		constexpr const char* address{ "https://api.steampowered.com/ICommunityService/GetCommentThread/v1/" };

		// the comments under a published file.
		constexpr int thread_type{ 5 };
	}

	Comments::~Comments( ) {
		remove( );
	}

	void Comments::set_transport( transport_fn_t transport, void* context ) noexcept {
		m_transport         = transport;
		m_transport_context = context;
	}

	void Comments::ask( std::uint64_t item, std::uint64_t owner ) {
		stop( );
		m_worker.start( );
		m_worker.post( [ this, request = m_wanted.load( ), item, owner ] { fetch( request, item, owner ); } );
	}

	// first what is wanted, then the flag that ends the transfer: fetch( ) looks at them the other way round.
	void Comments::stop( ) {
		++m_wanted;
		m_cancel = true;
	}

	void Comments::remove( ) {
		stop( );
		m_worker.stop( );
	}

	bool Comments::take( map_comments_t& comments ) {
		if( !m_arrived.exchange( false ) )
			return false;

		const std::lock_guard lock{ m_mutex };

		if( m_answered != m_wanted )
			return false;

		comments = std::move( m_answer );

		return true;
	}

	void Comments::fetch( std::uint32_t request, std::uint64_t item, std::uint64_t owner ) {
		// a stop( ) after this look ends the transfer, one before it is seen here.
		m_cancel = false;
		if( request != m_wanted )
			return;

		char      form[ 160 ];
		const int length = std::snprintf( form, sizeof( form ), "steamid=%llu&comment_thread_type=%d&gidfeature=%llu&count=%u",
		                                  static_cast< unsigned long long >( owner ), thread_type,
		                                  static_cast< unsigned long long >( item ), static_cast< unsigned >( shown_comments ) );

		http_body_t body{ max_answer_size };

		os::http_post_t post{ };
		post.m_request.m_url          = address;
		post.m_request.m_user_agent   = user_agent( );
		post.m_request.m_timeout_ms   = http_timeout_ms;
		post.m_request.m_sink         = &http_body_sink;
		post.m_request.m_sink_context = &body;
		post.m_request.m_cancel       = &m_cancel;
		post.m_content_type           = "application/x-www-form-urlencoded";
		post.m_body                   = form;
		post.m_body_size              = static_cast< std::size_t >( length );

		const os::http_response_t response = m_transport ? m_transport( m_transport_context, post ) : os::http_post( post );

		map_comments_t comments;
		comments.m_item = item;

		if( response.m_status != os::http_status_t::ok || body.m_too_big || !parse_comments( body.m_text, comments ) )
			return;

		const std::lock_guard lock{ m_mutex };
		m_answer   = std::move( comments );
		m_answered = request;
		m_arrived  = true;
	}
}
