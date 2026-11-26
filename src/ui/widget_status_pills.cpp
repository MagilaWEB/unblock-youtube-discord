module;

#include "../core/macros.hpp"

module ui.widget_status_pills;

import std;
import core.debug;
import core.types;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

StatusPills::StatusPills(std::string_view name) : BaseElement(name)
{
}

void StatusPills::create(std::string_view selector)
{
	auto container = ui::dom::querySelector(selector);
	if (!container.valid())
		return;

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_container = container;
	_root	   = container;
	_created   = true;
}

StatusPills::Pill* StatusPills::_find(std::string_view id)
{
	for (auto& [key, pill] : _pills)
		if (key == id)
			return &pill;

	return nullptr;
}

void StatusPills::add(std::string_view id)
{
	if (!_created || _find(id) != nullptr)
		return;

	Pill pill;
	pill.root = ui::dom::create("span");
	pill.root.addClass("pill");

	pill.dot = ui::dom::create("span");
	pill.dot.addClass("dot");
	pill.root.append(pill.dot);

	pill.label = ui::dom::create("span");
	pill.root.append(pill.label);

	_container.append(pill.root);
	_pills.emplace_back(std::string{ id }, std::move(pill));
}

void StatusPills::set(std::string_view id, State state, std::string_view text)
{
	Pill* pill = _find(id);
	if (!pill)
		return;

	// Shadow of what the DOM already shows: the caller re-asserts the state
	// on every tick, and a write that changes nothing would cost a round trip.
	if (pill->has_state && pill->state == state && pill->text == text)
		return;

	pill->has_state = true;
	pill->state		= state;
	pill->text		= std::string{ text };

	pill->root.removeClass("ok").removeClass("warn").removeClass("bad");

	switch (state)
	{
	case State::Ok:
		pill->root.addClass("ok");
		break;
	case State::Warn:
		pill->root.addClass("warn");
		break;
	case State::Bad:
		pill->root.addClass("bad");
		break;
	default:
		break;
	}

	// Clear before writing: WebView2 skips the invalidation when the new text
	// equals the old one, so a changed line could otherwise stay unpainted.
	pill->label.html("");
	pill->label.text(text);
}
