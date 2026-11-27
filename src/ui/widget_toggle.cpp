module;

#include "../core/macros.hpp"

module ui.widget_toggle;

import std;
import core.debug;
import core.localization;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

Toggle::Toggle(std::string_view name) : BaseElement(name)
{
	_tutorial_type = "checkbox";
}

Toggle::~Toggle()
{
	// The hover pop-up lives in <body>, outside _root: removing the toggle must
	// take it along or it stays orphaned in the document.
	_description.remove();
	_root.remove();
}

void Toggle::create(std::string_view selector, Localization::Str title, Localization::Str description, bool first)
{
	auto parent = ui::dom::querySelector(selector);
	if (!parent.valid())
		return;

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("div");
	_root.id(_name).addClass("svc").show();

	if (first)
		parent.prepend(_root);
	else
		parent.append(_root);

	_icon = ui::dom::create("span");
	_icon.addClass("ico");
	_root.append(_icon);

	auto body = ui::dom::create("div");
	body.addClass("body");
	_root.append(body);

	_name_label = ui::dom::create("span");
	_name_label.addClass("name").text(title());
	body.append(_name_label);

	_hint_label = ui::dom::create("span");
	_hint_label.addClass("hint");
	body.append(_hint_label);

	auto switch_el = ui::dom::create("span");
	switch_el.addClass("switch");
	_root.append(switch_el);

	_description = ui::dom::create("p");
	_description.addClass("info_description").text(description());
	ui::dom::body().append(_description);

	_root.hoverPopup(_description, "info_description_active");

	_root.on(
		ui::dom::Event::Click,
		[this](std::string element_name, js::Value) -> bool
		{
			_state = !_state;
			_apply();
			return eventCPP({ std::move(element_name), js::Value{ _state } }, _event_click);
		},
		_name,
		{ .persist = true }
	);

	_event_click[_name].clear();
	_created = true;
}

void Toggle::_apply()
{
	if (!_created)
		return;

	if (_state)
		_root.addClass("on");
	else
		_root.removeClass("on");
}

void Toggle::addEventClick(std::function<bool(JSArgs)>&& callback)
{
	if (!_created)
		return;

	_event_click[_name].push_back(std::move(callback));
}

void Toggle::setIcon(std::string svg)
{
	if (!_created)
		return;

	// The icon slot holds inline markup (an SVG), not a text glyph.
	_icon.html(svg);
}

void Toggle::setHint(std::string text)
{
	if (!_created)
		return;

	_hint_label.text(text);
}

void Toggle::setState(bool state)
{
	if (_state == state)
		return;

	_state = state;
	_apply();
}

bool Toggle::getState()
{
	return _state;
}
