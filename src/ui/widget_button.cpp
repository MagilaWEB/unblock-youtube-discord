module;

#include "../core/macros.hpp"

module ui.widget_button;

import std;
import core.debug;
import core.localization;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

Button::Button(std::string_view name) : BaseElement(name)
{
	_tutorial_type = "button";
}

void Button::create(std::string_view selector, Localization::Str title, bool first)
{
	auto parent = ui::dom::querySelector(selector);
	if (!parent.valid())
		return;

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("button");
	_root.id(_name).addClass("btn").show();

	if (first)
		parent.prepend(_root);
	else
		parent.append(_root);

	// The root itself is the clickable element: the concept mock styles the
	// <button class="btn"> directly, with no wrapper around it. The title lives
	// in its own child so setIcon/setTitle never overwrite each other.
	_inner = _root;

	_title		= title();
	_title_node = ui::dom::create("span");
	_title_node.addClass("btn-title").text(_title);
	_root.append(_title_node);

	_inner.on(
		ui::dom::Event::Click,
		[](std::string element_name, js::Value) -> bool { return eventCPP({ std::move(element_name) }, _event_click); },
		_name
	);

	_event_click[_name].clear();
	_created = true;
}

void Button::addModifier(std::string_view modifier)
{
	if (!_created || modifier.empty())
		return;

	_root.addClass(modifier);
}

void Button::setIcon(std::string_view svg)
{
	if (!_created || svg.empty())
		return;

	auto icon = ui::dom::create("span");
	icon.addClass("btn-ico").html(svg);
	_root.prepend(icon);
}

void Button::addEventClick(std::function<bool(JSArgs)>&& callback)
{
	if (!_created)
		return;

	_event_click[_name].push_back(std::move(callback));
}

void Button::setTitle(Localization::Str title)
{
	if (!_created)
		return;

	std::string text = title();
	if (text == _title)
		return;

	_title = std::move(text);
	_title_node.text(_title);
}

void Button::setEnabled(bool state)
{
	if (!_created || state == _enabled)
		return;

	_enabled = state;

	if (state)
		_inner.removeAttr("disabled");
	else
		_inner.setAttr("disabled", "disabled");
}
