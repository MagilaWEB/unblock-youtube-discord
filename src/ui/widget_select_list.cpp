module;

#include "../core/macros.hpp"

module ui.widget_select_list;

import std;
import core.debug;
import core.localization;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

SelectList::SelectList(std::string_view name) : BaseElement(name)
{
	_tutorial_type = "select";
}

void SelectList::create(std::string_view selector, Localization::Str title, Localization::Str description, std::string_view small, bool first)
{
	auto parent = ui::dom::querySelector(selector);
	if (!parent.valid())
		return;

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("div");
	_root.id(_name).addClass("fld").show();

	if (first)
		parent.prepend(_root);
	else
		parent.append(_root);

	auto title_el = ui::dom::create("span");
	title_el.addClass("fk").text(title());
	_root.append(title_el);

	if (!small.empty())
	{
		auto small_el = ui::dom::create("small");
		small_el.text(Localization::Str{ small }());
		title_el.append(small_el);
	}

	_label = ui::dom::create("div");
	_label.setAttr("tabindex", "0").addClass("select");
	_root.append(_label);

	_select = ui::dom::create("div");
	_select.addClass("select-menu");
	_root.append(_select);

	if (!description.str_id.empty())
	{
		auto p_description = ui::dom::create("p");
		p_description.addClass("info_description").text(description());
		ui::dom::body().append(p_description);

		_root.hoverPopup(p_description, "info_description_active");
	}

	// State machine lives in C++ (_action): label opens,
	// blur closes (except hovering over the options), hover tracks the cursor.
	auto action = [this](std::string action, js::Value) -> bool { return _action(action); };
	_label.on(ui::dom::Event::Click, action, "open", { .persist = true });
	_label.on(ui::dom::Event::Blur, action, "blur");
	_select.on(ui::dom::Event::MouseEnter, action, "enter");
	_select.on(ui::dom::Event::MouseLeave, action, "leave");

	_event_click[_name].clear();
	_created = true;
}

void SelectList::createOption(JSValue value, Localization::Str text, bool select)
{
	if (!_created)
		return;

	const std::string value_str = value.toString();

	auto option = ui::dom::create("div");
	option.addClass("option").text(text());
	option.setAttr("value", value_str);

	// Each option reports its own value — the shim does not look up ".option".
	option.on(
		ui::dom::Event::Click,
		[this](std::string action, js::Value) -> bool { return _action(action); },
		"choose:" + value_str,
		{ .persist = true }
	);
	_select.append(option);

	_options.emplace_back(value_str, option);

	if (select)
	{
		std::lock_guard lock{ _value_mutex };
		_selected_value = value_str;
	}
}

void SelectList::addEventChange(std::function<bool(JSArgs)>&& callback)
{
	if (!_created)
		return;

	_event_click[_name].push_back(std::move(callback));
}

void SelectList::setSelectedOptionValue(std::string_view value)
{
	if (!_created)
		return;

	{
		std::lock_guard lock{ _value_mutex };
		_selected_value = value;
	}
	showValue(value);
}

JSValue SelectList::getSelectedOptionValue()
{
	// Copied under the lock: the autopick task may set the value concurrently.
	std::string value;
	{
		std::lock_guard lock{ _value_mutex };
		value = _selected_value;
	}
	return JSValue{ std::move(value) };
}

void SelectList::clear()
{
	if (!_created)
		return;

	// Remove old options explicitly: html("") only kills DOM nodes, the C++
	// lambdas would stay exposed in saucer forever (persist subscriptions).
	for (auto& opt : _options)
		opt.second.remove();
	_options.clear();
	{
		std::lock_guard lock{ _value_mutex };
		_selected_value.clear();
	}
	_select.html("");
}

void SelectList::close()
{
	_open = false;
	_select.removeClass("select_active");
}

void SelectList::choose(std::string_view value)
{
	if (!_created)
		return;

	const auto it = std::ranges::find_if(_options, [&](const auto& opt) { return opt.first == value; });
	if (it == _options.end())
		return;

	std::string selected;
	{
		std::lock_guard lock{ _value_mutex };
		_selected_value = it->first;
		selected		= _selected_value;
	}
	showValue(it->first);
	close();
	eventCPP({ _name, selected }, _event_click);
}

void SelectList::showValue(std::string_view value)
{
	const auto it = std::ranges::find_if(_options, [&](const auto& opt) { return opt.first == value; });
	if (it == _options.end())
		return;

	_label.html("");
	_label.append(it->second.cloneFirstChild());
}

bool SelectList::_action(std::string action)
{
	if (action == "open")
	{
		_open = true;
		_label.focus();
		_select.addClass("select_active");
	}
	else if (action == "blur")
	{
		// Blur past the options does not close —
		// the option click follows the blur, hover saves it.
		if (!_hover)
			close();
	}
	else if (action == "enter")
		_hover = true;
	else if (action == "leave")
		_hover = false;
	else if (constexpr std::string_view kPrefix{ "choose:" }; action.starts_with(kPrefix))
		choose(std::string_view{ action }.substr(kPrefix.size()));

	return false;
}
