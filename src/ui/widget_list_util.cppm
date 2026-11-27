export module ui.widget_list_util;

import std;
import dom;

// Shared mechanics of the row-list widgets (EditableList, DnsServers): both
// wire a per-row "remove:<handle>" button and erase the item behind it.
export namespace ui::widget_list
{
	/// The handle carried by a "remove:<handle>" click action, or nullopt when the
	/// action is not a remove.
	std::optional<int> removeHandle(std::string_view action);

	/// Index of the remove button with this handle among `buttons`, or nullopt when
	/// the click is stale (the rows were re-rendered since).
	std::optional<std::size_t> buttonIndex(std::span<const ui::dom::Element> buttons, int handle);
}
