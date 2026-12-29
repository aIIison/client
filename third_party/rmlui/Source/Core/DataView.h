#pragma once

#include "../../Include/RmlUi/Core/DataTypes.h"
#include "../../Include/RmlUi/Core/Header.h"
#include "../../Include/RmlUi/Core/Traits.h"
#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

class Element;
class DataModel;

class DataViewInstancer : public NonCopyMoveable {
public:
	DataViewInstancer() {}
	virtual ~DataViewInstancer() {}
	virtual DataViewPtr InstanceView(Element* element) = 0;
};

template <typename T>
class DataViewInstancerDefault final : public DataViewInstancer {
public:
	DataViewPtr InstanceView(Element* element) override { return DataViewPtr(new T(element)); }
};

/**
    Data view.

    Data views are used to present a data variable in the document by different means.
    A data view is declared in the document by the element attribute:

        data-[type]-[modifier]="[expression]"

    The modifier may or may not be required depending on the data view.
 */

class DataView : public Releasable {
public:
	virtual ~DataView();

	// Initialize the data view.
	// @param[in] model The data model the view will be attached to.
	// @param[in] element The element which spawned the view.
	// @param[in] expression The value of the element's 'data-' attribute which spawned the view (see class documentation).
	// @param[in] modifier The modifier for the given view type (see class documentation).
	// @return True on success.
	virtual bool Initialize(DataModel& model, Element* element, const String& expression, const String& modifier) = 0;

	// Update the data view.
	// Returns true if the update resulted in a document change.
	virtual bool Update(DataModel& model) = 0;

	// Returns the list of data variable name(s) which can modify this view.
	virtual StringList GetVariableNameList() const = 0;

	// p2sr patch (#2237, third_party/rmlui/P2SR_PATCHES.md): the one row of this list the view shows, so that it
	// is left alone when only others changed; -1 to update it whenever the list is dirty.
	virtual int GetRow(const String& /*variable_name*/) const { return -1; }

	// Returns the attached element if it still exists.
	Element* GetElement() const;

	// Data views are first sorted by the depth of the attached element in the
	// document tree, then optionally by an offset specified for each data view.
	int GetSortOrder() const;

	// Returns true if the element still exists.
	bool IsValid() const;

	// p2sr patch (#946, third_party/rmlui/P2SR_PATCHES.md): true when the last update left work for later frames (a
	// 'data-for' in a hidden document makes its rows a few at a time). Such a view is updated again on the next update.
	virtual bool IsPending() const { return false; }

protected:
	// @param[in] element The element this data view is attached to.
	// @param[in] sort_offset A number [-1000, 999] specifying the update order of this
	//            data view at the same tree depth, negative numbers are updated first.
	DataView(Element* element, int sort_offset);

private:
	ObserverPtr<Element> attached_element;
	int sort_order;
};

class DataViews : NonCopyMoveable {
public:
	DataViews();
	~DataViews();

	void Add(DataViewPtr view);

	void OnElementRemove(Element* element);

	bool Update(DataModel& model, const DirtyVariables& dirty_variables, const ChangedRows& changed_rows);

private:
	using DataViewList = Vector<DataViewPtr>;

	// p2sr patch: by element, so that one that leaves finds its own without a walk over all of them.
	UnorderedMultimap<Element*, DataViewPtr> views;

	DataViewList views_to_add;
	DataViewList views_to_remove;

	// p2sr patch (#946): the views to update again on the next update (DataView::IsPending).
	Vector<DataView*> views_pending;

	// p2sr patch (#2237, third_party/rmlui/P2SR_PATCHES.md): with the row it shows (DataView::GetRow).
	struct NamedView {
		DataView* view;
		int row;
	};
	using NameViewMap = UnorderedMultimap<String, NamedView>;
	NameViewMap name_view_map;
};

} // namespace Rml
