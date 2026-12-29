#include "DataView.h"
#include "../../Include/RmlUi/Core/Element.h"
#include <algorithm>

namespace Rml {

DataView::~DataView() {}

Element* DataView::GetElement() const
{
	Element* result = attached_element.get();
	if (!result)
		Log::Message(Log::LT_WARNING, "Could not retrieve element in view, was it destroyed?");
	return result;
}

int DataView::GetSortOrder() const
{
	return sort_order;
}

bool DataView::IsValid() const
{
	return static_cast<bool>(attached_element);
}

DataView::DataView(Element* element, int bias) : attached_element(element->GetObserverPtr()), sort_order(bias + 1000)
{
	RMLUI_ASSERT(bias >= -1000 && bias <= 999);

	if (element)
	{
		for (Element* parent = element->GetParentNode(); parent; parent = parent->GetParentNode())
			sort_order += 2000;
	}
}

DataViews::DataViews() {}

DataViews::~DataViews() {}

void DataViews::Add(DataViewPtr view)
{
	views_to_add.push_back(std::move(view));
}

void DataViews::OnElementRemove(Element* element)
{
	// p2sr patch (third_party/rmlui/P2SR_PATCHES.md): its own views are found at once.
	const auto range = views.equal_range(element);
	for (auto it = range.first; it != range.second; ++it)
		views_to_remove.push_back(std::move(it->second));

	views.erase(range.first, range.second);
}

bool DataViews::Update(DataModel& model, const DirtyVariables& dirty_variables, const ChangedRows& changed_rows)
{
	bool result = false;
	size_t num_dirty_variables_prev = 0;

	// View updates may result in newly added views, or even new dirty variables. Thus, we do the
	// update recursively but with an upper limit. Without the loop, newly added views won't be
	// updated until the next Update() call.
	for (int i = 0; (i == 0 || !views_to_add.empty() || num_dirty_variables_prev != dirty_variables.size()) && i < 10; i++)
	{
		num_dirty_variables_prev = dirty_variables.size();

		Vector<DataView*> dirty_views;

		// p2sr patch (#946): the views that left work for this update.
		if (i == 0 && !views_pending.empty())
		{
			dirty_views = std::move(views_pending);
			views_pending.clear();
		}

		if (!views_to_add.empty())
		{
			views.reserve(views.size() + views_to_add.size());
			for (auto&& view : views_to_add)
			{
				dirty_views.push_back(view.get());
				for (const String& variable_name : view->GetVariableNameList())
					name_view_map.emplace(variable_name, NamedView{view.get(), view->GetRow(variable_name)});

				Element* element = view->GetElement();
				views.emplace(element, std::move(view));
			}
			views_to_add.clear();
		}

		for (const String& variable_name : dirty_variables)
		{
			// p2sr patch (#2237, third_party/rmlui/P2SR_PATCHES.md): not the views of rows that are as they were.
			const auto changed = changed_rows.find(variable_name);
			const auto is_unchanged = [&](int row) {
				return changed != changed_rows.end() && row >= 0 && size_t(row) < changed->second.size() && !changed->second[row];
			};

			auto pair = name_view_map.equal_range(variable_name);
			for (auto it = pair.first; it != pair.second; ++it)
			{
				if (!is_unchanged(it->second.row))
					dirty_views.push_back(it->second.view);
			}
		}

		// Remove duplicate entries
		std::sort(dirty_views.begin(), dirty_views.end());
		auto it_remove = std::unique(dirty_views.begin(), dirty_views.end());
		dirty_views.erase(it_remove, dirty_views.end());

		// Sort by the element's depth in the document tree so that any structural changes due to a changed variable are reflected in the element's
		// children. Eg. the 'data-for' view will remove children if any of its data variable array size is reduced.
		std::sort(dirty_views.begin(), dirty_views.end(), [](auto&& left, auto&& right) { return left->GetSortOrder() < right->GetSortOrder(); });

		for (DataView* view : dirty_views)
		{
			RMLUI_ASSERT(view);
			if (!view)
				continue;

			if (view->IsValid())
			{
				result |= view->Update(model);
				if (view->IsPending() && std::find(views_pending.begin(), views_pending.end(), view) == views_pending.end())
					views_pending.push_back(view);
			}
		}

		// Destroy views marked for destruction
		// p2sr patch (#2223, third_party/rmlui/P2SR_PATCHES.md): one walk for all of them, not one for each.
		if (!views_to_remove.empty())
		{
			UnorderedSet<const DataView*> removed;
			removed.reserve(views_to_remove.size());
			for (const auto& view : views_to_remove)
				removed.insert(view.get());

			const auto is_removed = [&removed](const DataView* view) { return removed.count(view) > 0; };
			views_pending.erase(std::remove_if(views_pending.begin(), views_pending.end(), is_removed), views_pending.end());

			for (auto it = name_view_map.begin(); it != name_view_map.end();)
			{
				if (is_removed(it->second.view))
					it = name_view_map.erase(it);
				else
					++it;
			}

			views_to_remove.clear();
		}
	}

	return result;
}

} // namespace Rml
