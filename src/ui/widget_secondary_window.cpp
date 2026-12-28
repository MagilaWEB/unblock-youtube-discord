module;

#include "../core/macros.hpp"

module ui.widget_secondary_window;

import std;
import core.debug;
import core.localization;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wglobal-constructors"
std::vector<SecondaryWindow*> SecondaryWindow::_all_window;
SecondaryWindow::MapEvent	  SecondaryWindow::_event_yes_no;	 // NOLINT - global event registry
SecondaryWindow::MapEvent	  SecondaryWindow::_event_cancel;	 // NOLINT - global event registry
SecondaryWindow::MapEvent	  SecondaryWindow::_event_report;	 // NOLINT - global event registry
#pragma clang diagnostic pop

SecondaryWindow::SecondaryWindow(std::string_view name) : BaseElement(name)
{
	_all_window.push_back(this);
}

SecondaryWindow::~SecondaryWindow()
{
	const auto it = std::ranges::find(_all_window, this);
	if (it != _all_window.end())
		_all_window.erase(it);
}

void SecondaryWindow::create(Localization::Str title, Localization::Str description)
{
	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("div");
	_root.id(_name).addClass("secondary_window");
	ui::dom::body().append(_root);

	_content = ui::dom::create("div");
	_content.addClass("content");
	_root.append(_content);

	auto p_title = ui::dom::create("h2");
	p_title.addClass("title").text(title());
	_content.append(p_title);

	auto p_desc = ui::dom::create("p");
	p_desc.addClass("description").text(description());
	_content.append(p_desc);

	// Optional progress bar, hidden until enableProgress().
	_progress = ui::dom::create("div");
	_progress.addClass("progress");
	_content.append(_progress);

	_progress_fill = ui::dom::create("div");
	_progress_fill.addClass("progress_fill");
	_progress.append(_progress_fill);

	_progress_text = ui::dom::create("span");
	_progress_text.addClass("progress_text").text("0%");
	_progress.append(_progress_text);

	_elements = ui::dom::create("div");
	_elements.addClass("elements");
	_content.append(_elements);

	_event_click[_name].clear();
	_event_yes_no[_name].clear();
	_event_cancel[_name].clear();
	_event_report[_name].clear();
	_created = true;
}

void SecondaryWindow::_clearElements()
{
	for (auto& btn : _buttons)
		btn.remove();
	_buttons.clear();
	_cancel_button = {};
	_elements.removeClass("horizontally").removeClass("vertically");
	_elements.html("");
}

void SecondaryWindow::_addButton(std::string_view text, ui::dom::Element& out)
{
	auto btn = ui::dom::create("div");
	btn.addClass("button").show();
	_elements.append(btn);

	auto inner = ui::dom::create("button");
	inner.text(text);
	btn.append(inner);

	out = btn;
	_buttons.push_back(btn);
}

void SecondaryWindow::_buildOk()
{
	ui::dom::Element btn;
	_addButton(Localization::Str{ "str_b_secondary_window_ok" }(), btn);
	btn.on(
		ui::dom::Event::Click,
		[](std::string element_name, js::Value) -> bool { return eventCPP({ std::move(element_name) }, _event_click, true); },
		_name,
		{ .persist = true }
	);
	_elements.addClass("horizontally");
}

void SecondaryWindow::_buildYesNo()
{
	auto yes_no = [](std::string tag, js::Value) -> bool
	{
		const std::string_view view{ tag };
		const auto			   pos = view.find(':');
		const bool			   yes = view.starts_with("yes:");
		std::string			   name{ (pos == std::string_view::npos) ? std::string_view{} : view.substr(pos + 1) };
		return eventCPP({ std::move(name), yes }, _event_yes_no, true);
	};

	ui::dom::Element yes;
	_addButton(Localization::Str{ "str_b_secondary_window_yes" }(), yes);
	yes.on(ui::dom::Event::Click, yes_no, "yes:" + _name, { .persist = true });

	ui::dom::Element no;
	_addButton(Localization::Str{ "str_b_secondary_window_no" }(), no);
	no.on(ui::dom::Event::Click, yes_no, "no:" + _name, { .persist = true });

	_elements.addClass("horizontally");
}

void SecondaryWindow::_buildWait()
{
	auto loader = ui::dom::create("div");
	loader.addClass("anim_loader").html("<div></div><div></div><div></div><div></div><div></div><div></div><div></div><div></div>");
	_elements.append(loader);

	ui::dom::Element cancel;
	_addButton(Localization::Str{ "str_b_secondary_window_cancel" }(), cancel);
	_cancel_button = cancel;
	cancel.on(
		ui::dom::Event::Click,
		[this](std::string element_name, js::Value) -> bool
		{
			// The round in flight can take a moment to notice the cancel flag,
			// so the button commits to the "cancelling" state right away:
			// disabled and relabelled, which also swallows a second click.
			// Only when a handler is wired — some Wait windows show the button
			// with nothing behind it.
			const auto it = _event_cancel.find(_name);
			if (it != _event_cancel.end() && !it->second.empty())
				_resetCancelButton(true);
			return eventCPP({ std::move(element_name) }, _event_cancel, true);
		},
		_name,
		{ .persist = true }
	);

	_elements.addClass("vertically");
}

void SecondaryWindow::_resetCancelButton(bool busy)
{
	if (!_cancel_button.valid())
		return;

	auto inner = _cancel_button.query("button");
	if (!inner.valid())
		return;

	inner.text(Localization::Str{ busy ? "str_b_secondary_window_cancelling" : "str_b_secondary_window_cancel" }());

	if (busy)
		inner.setAttr("disabled", "disabled");
	else
		inner.removeAttr("disabled");
}

void SecondaryWindow::_buildReport()
{
	ui::dom::Element send;
	_addButton(Localization::Str{ "str_button_send_report" }(), send);
	send.on(
		ui::dom::Event::Click,
		[](std::string element_name, js::Value) -> bool { return eventCPP({ std::move(element_name) }, _event_report, true); },
		_name,
		{ .persist = true }
	);

	// "Close" rides the OK registry, so the page wires it with addEventOk.
	ui::dom::Element close;
	_addButton(Localization::Str{ "str_b_secondary_window_ok" }(), close);
	close.on(
		ui::dom::Event::Click,
		[](std::string element_name, js::Value) -> bool { return eventCPP({ std::move(element_name) }, _event_click, true); },
		_name,
		{ .persist = true }
	);

	_elements.addClass("horizontally");
}

void SecondaryWindow::setType(Type type)
{
	if (!_created)
		return;

	_clearElements();

	switch (type)
	{
	case Type::OK:
		_buildOk();
		break;
	case Type::YesNo:
		_buildYesNo();
		break;
	case Type::Wait:
		_buildWait();
		break;
	case Type::Report:
		_buildReport();
		break;
	default:
		break;
	}

	_event_click[_name].clear();
	_event_yes_no[_name].clear();
	_event_cancel[_name].clear();
	_event_report[_name].clear();
}

void SecondaryWindow::setDescription(Localization::Str description)
{
	if (!_created)
		return;

	if (auto p_desc = _content.query(".description"); p_desc.valid())
		p_desc.text(description());
}

void SecondaryWindow::enableProgress(bool state)
{
	_progress_enabled = state;

	if (!_created || !_progress.valid())
		return;

	state ? _progress.show() : _progress.hide();
}

void SecondaryWindow::setProgress(float percent)
{
	if (!_created || !_progress_enabled)
		return;

	// A 0/0 from an empty task list yields NaN; clamp() on it would be UB.
	if (!std::isfinite(percent))
		percent = 0.F;

	const int value = std::clamp(static_cast<int>(percent), 0, 100);
	if (value == _progress_value)
		return;

	_progress_value = value;

	const auto text = std::to_string(value) + "%";
	_progress_fill.style("width", text);
	_progress_text.text(text);
}

void SecondaryWindow::show()
{
	_resetCancelButton();

	for (auto& window : _all_window)
	{
		if (window->isShow() && (!window->waitShow()))
		{
			setWaitShow(true);
			return;
		}
	}

	_is_showing = true;
	BaseElement::show();
}

void SecondaryWindow::hide()
{
	_is_showing = false;

	if (waitShow())
	{
		setWaitShow(false);
		return;
	}

	BaseElement::hide();

	for (auto& window : _all_window)
	{
		if ((!window->isShow()) && window->waitShow())
		{
			window->show();
			window->setWaitShow(false);
			break;
		}
	}
}

bool SecondaryWindow::isShow()
{
	return _is_showing.load();
}

void SecondaryWindow::setWaitShow(bool state)
{
	if (_wait_show.load() != state)
		_wait_show = state;
}

bool SecondaryWindow::waitShow()
{
	return _wait_show.load();
}

void SecondaryWindow::addEventOk(std::function<bool(JSArgs)>&& callback)
{
	if (!_created)
		return;

	// Re-registration replaces the previous handler: a window shown again wires
	// the same scenario, and stacking would run it twice per click.
	_event_click[_name].clear();
	_event_click[_name].push_back(std::move(callback));
}

void SecondaryWindow::clearEventOk()
{
	_event_click[_name].clear();
}

void SecondaryWindow::addEventYesNo(std::function<bool(JSArgs)>&& callback)
{
	if (!_created)
		return;

	// Re-registration replaces the previous handler (see addEventOk).
	_event_yes_no[_name].clear();
	_event_yes_no[_name].push_back(std::move(callback));
}

void SecondaryWindow::clearEventYesNo()
{
	_event_yes_no[_name].clear();
}

void SecondaryWindow::addEventCancel(std::function<bool(JSArgs)>&& callback)
{
	if (!_created)
		return;

	_event_cancel[_name].push_back(std::move(callback));
}

void SecondaryWindow::clearEventCancel()
{
	_event_cancel[_name].clear();
}

void SecondaryWindow::addEventReport(std::function<bool(JSArgs)>&& callback)
{
	if (!_created)
		return;

	_event_report[_name].push_back(std::move(callback));
}

void SecondaryWindow::clearEventReport()
{
	_event_report[_name].clear();
}
