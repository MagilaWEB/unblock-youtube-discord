export module ui.widget_select_list;

import std;
import core.localization;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

// -----------------------------------------------------------------------
// SelectList — custom dropdown. The state machine (open/hover/choose) lives
// here in C++: the bridge only provides clicks/blur/hover (on()), classes,
// label cloning (cloneFirstChild) and measurements. The shim knows nothing
// about options or values.
// -----------------------------------------------------------------------
export class SelectList final : public BaseElement
{
	ui::dom::Element _select;	 // dropdown container
	ui::dom::Element _label;	 // label showing the currently selected option
	// Guarded: a background task (autopick) may set the value while the UI
	// thread reads it in the metrics update, so the string needs a lock.
	std::mutex		 _value_mutex;
	std::string		 _selected_value;

	// Options as (value, node) pairs: lookup by value is in C++, without
	// querySelectorAll over ".option" in the shim.
	std::vector<std::pair<std::string, ui::dom::Element>> _options;
	bool												  _open{ false };
	bool												  _hover{ false };

	void close();
	void choose(std::string_view value);
	void showValue(std::string_view value);

public:
	SelectList(std::string_view name);

	void addEventClick(std::function<bool(JSArgs)>&& callback)							= delete;
	void create(std::string_view selector, Localization::Str title, bool first = false) = delete;

	void create(std::string_view selector, Localization::Str title, Localization::Str description, Localization::Str small = "", bool first = false);
	void createOption(JSValue value, Localization::Str text, bool select = false);

	void addEventChange(std::function<bool(JSArgs)>&& callback);

	void	setSelectedOptionValue(std::string_view value);
	JSValue getSelectedOptionValue();

	void clear();

private:
	// Internal dropdown state machine. Protocol: (action, detail),
	// action — open/blur/enter/leave/choose:<value> (see create()).
	bool _action(std::string action);
};
