// Minimal standalone runtime for the .dc.html mockups in this folder.
// Lets the files open directly in a browser (no design tool needed).
// Supports what the mockups use: {{ path }} holes, <sc-for>, <sc-if>,
// on* event handlers bound to functions, data-props defaults and setState.
( function() {
	class DCLogic {
		constructor() {
			this.props = {};
			this.state = {};
		}
		setState( patch ) {
			Object.assign( this.state, patch );
			render();
		}
		forceUpdate() {
			render();
		}
	}

	let component = null;
	let mount     = null;
	let source    = '';

	const HOLE = /\{\{\s*([^}]+?)\s*\}\}/g;
	const WHOLE = /^\s*\{\{\s*([^}]+?)\s*\}\}\s*$/;

	function lookup( path, scope ) {
		if ( path === 'true' ) return true;
		if ( path === 'false' ) return false;
		if ( /^-?\d+(\.\d+)?$/.test( path ) ) return Number( path );
		let value = scope;
		for ( const key of path.split( '.' ) ) {
			if ( value == null ) return undefined;
			value = value[ key ];
		}
		return value;
	}

	function interpolate( text, scope ) {
		return text.replace( HOLE, ( _, path ) => {
			const value = lookup( path, scope );
			return value == null ? '' : String( value );
		} );
	}

	function processAttributes( el, scope ) {
		for ( const attr of Array.from( el.attributes ) ) {
			if ( attr.name.startsWith( 'hint-' ) ) {
				el.removeAttribute( attr.name );
				continue;
			}
			if ( !attr.value.includes( '{{' ) ) continue;
			const whole = attr.value.match( WHOLE );
			if ( whole ) {
				const value = lookup( whole[ 1 ], scope );
				if ( attr.name.startsWith( 'on' ) && typeof value === 'function' ) {
					el.removeAttribute( attr.name );
					el.addEventListener( attr.name.slice( 2 ).toLowerCase(), value );
					continue;
				}
				el.setAttribute( attr.name, value == null ? '' : String( value ) );
				continue;
			}
			el.setAttribute( attr.name, interpolate( attr.value, scope ) );
		}
	}

	function processChildren( parent, scope ) {
		for ( const child of Array.from( parent.childNodes ) ) {
			processNode( child, scope );
		}
	}

	function processNode( node, scope ) {
		if ( node.nodeType === Node.TEXT_NODE ) {
			if ( node.nodeValue.includes( '{{' ) ) node.nodeValue = interpolate( node.nodeValue, scope );
			return;
		}
		if ( node.nodeType !== Node.ELEMENT_NODE ) return;

		const tag = node.tagName.toLowerCase();
		if ( tag === 'sc-for' ) {
			const list     = lookup( ( node.getAttribute( 'list' ).match( WHOLE ) || [] )[ 1 ] || '', scope ) || [];
			const as       = node.getAttribute( 'as' ) || 'item';
			const fragment = document.createDocumentFragment();
			list.forEach( ( item, index ) => {
				const inner = Object.assign( Object.create( scope ), { [ as ]: item, $index: index } );
				for ( const child of Array.from( node.childNodes ) ) {
					const copy = child.cloneNode( true );
					const holder = document.createElement( 'div' );
					holder.appendChild( copy );
					processNode( copy, inner );
					while ( holder.firstChild ) fragment.appendChild( holder.firstChild );
				}
			} );
			node.replaceWith( fragment );
			return;
		}
		if ( tag === 'sc-if' ) {
			const value = lookup( ( node.getAttribute( 'value' ).match( WHOLE ) || [] )[ 1 ] || '', scope );
			if ( !value ) {
				node.remove();
				return;
			}
			processChildren( node, scope );
			node.replaceWith( ...Array.from( node.childNodes ) );
			return;
		}

		processAttributes( node, scope );
		processChildren( node, scope );
	}

	function render() {
		const template     = document.createElement( 'template' );
		template.innerHTML = source;
		const scope        = component ? component.renderVals() : {};
		processChildren( template.content, scope );
		mount.replaceChildren( document.importNode( template.content, true ) );
	}

	function boot() {
		const root = document.querySelector( 'x-dc' );
		if ( !root ) return;

		const helmet = root.querySelector( 'helmet' );
		if ( helmet ) {
			for ( const child of Array.from( helmet.children ) ) document.head.appendChild( child );
			helmet.remove();
		}
		source = root.innerHTML;

		const script = document.querySelector( 'script[data-dc-script]' );
		if ( script ) {
			const Component = new Function( 'DCLogic', script.textContent + '\nreturn Component;' )( DCLogic );
			component       = new Component();
			const props     = JSON.parse( script.getAttribute( 'data-props' ) || '{}' );
			for ( const key of Object.keys( props ) ) {
				if ( key.startsWith( '$' ) ) continue;
				if ( props[ key ] && 'default' in props[ key ] ) component.props[ key ] = props[ key ].default;
			}
		}

		mount = document.createElement( 'div' );
		root.replaceWith( mount );
		render();
	}

	document.write( '<style>x-dc{display:none}</style>' );
	document.addEventListener( 'DOMContentLoaded', boot );
} )();
