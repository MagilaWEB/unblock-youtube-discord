export module ui.widget_dns_servers;

import std;
import core.localization;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

// DNS upstream list: mock-style rows (priority number, address, DoH/DoT/IP
// badge, remove button) plus an "add" row (field + button). The order in the
// widget is the priority: the first resolver is the primary one. Values are
// validated by the caller through setValidator().
export class DnsServers final : public BaseElement
{
	ui::dom::Element _list;
	ui::dom::Element _input;

	std::vector<std::string>				_items;
	std::string								_pending;	 // last typed field text (see below)
	std::function<bool(const std::string&)> _validator;
	// Remove buttons parallel to _items (rebuilt on every render); a click is
	// matched by button handle so a fast re-render cannot remove the wrong row.
	std::vector<ui::dom::Element>			_remove_btns;

	void _renderItems();
	void _removeByButton(int handle);
	void _notifyChange(std::string_view action, std::string_view value);

public:
	DnsServers(std::string_view name);

	/** Builds the list plus the add row (field + "add" button). */
	void create(std::string_view selector, Localization::Str add_title = Localization::Str{ "str_dns_add_button" });

	void setValidator(std::function<bool(const std::string&)> validator);

	void setItems(std::vector<std::string> items);
	void clear();

	const std::vector<std::string>& items() const;

	void addEventChange(std::function<bool(JSArgs)>&& callback);
};
