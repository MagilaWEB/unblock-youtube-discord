module;

#include "../core/macros.hpp"

module ui.widget_dns_servers;

import std;
import core.debug;
import core.localization;
import core.types;
import core.utils;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

namespace
{
	// Badge for an upstream line: DoH (https / dns-query), DoT (tls/dot) or a
	// plain IP. Purely presentational, derived from the address itself.
	pcstr upstreamType(std::string_view address)
	{
		if (address.starts_with("https://") || address.contains("/dns-query"))
			return "DOH";
		if (address.starts_with("tls://") || address.starts_with("dot://"))
			return "DOT";
		return "IP";
	}
}	 // namespace

DnsServers::DnsServers(std::string_view name) : BaseElement(name)
{
}

void DnsServers::create(std::string_view selector, Localization::Str add_title)
{
	auto parent = ui::dom::querySelector(selector);
	if (!parent.valid())
		return;

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("div");
	_root.id(_name).addClass("dns-block").show();
	parent.append(_root);

	_list = ui::dom::create("div");
	_list.addClass("dns-list");
	_root.append(_list);

	auto add_row = ui::dom::create("div");
	add_row.addClass("add-row");
	_root.append(add_row);

	_input = ui::dom::create("input");
	_input.addClass("field").setAttr("type", "text");
	_input.setAttr("placeholder", Localization::Str{ "str_dns_add_placeholder" }());
	add_row.append(_input);

	auto add_btn = ui::dom::create("button");
	add_btn.addClass("btn").addClass("show").text(add_title());
	add_row.append(add_btn);

	const auto commit = [this](const std::string& text) -> bool
	{
		if (!text.empty() && (!_validator || _validator(text)))
		{
			_items.push_back(text);
			_renderItems();
			_notifyChange("add", text);
			_input.value("");
			_pending.clear();
		}
		return false;
	};

	// The field carries its own text on Enter; a click on the button has no
	// value on the bridge, so the last typed text is cached on every keystroke.
	_input.on(
		ui::dom::Event::Input,
		[this](std::string, js::Value value) -> bool
		{
			_pending = value.toString();
			return false;
		},
		_name
	);
	_input.on(ui::dom::Event::Submit, [commit](std::string, js::Value value) -> bool { return commit(value.toString()); }, _name);
	add_btn.on(ui::dom::Event::Click, [this, commit](std::string, js::Value) -> bool { return commit(_pending); }, _name, { .persist = true });

	_event_click[_name].clear();
	_created = true;
}

void DnsServers::setValidator(std::function<bool(const std::string&)> validator)
{
	_validator = std::move(validator);
}

void DnsServers::setItems(std::vector<std::string> items)
{
	if (!_created)
		return;

	_items = std::move(items);
	_renderItems();
}

void DnsServers::clear()
{
	if (!_created)
		return;

	_items.clear();
	_renderItems();
}

const std::vector<std::string>& DnsServers::items() const
{
	return _items;
}

void DnsServers::addEventChange(std::function<bool(JSArgs)>&& callback)
{
	if (!_created)
		return;

	_event_click[_name].push_back(std::move(callback));
}

void DnsServers::_renderItems()
{
	for (auto& btn : _remove_btns)
		btn.remove();
	_list.html("");
	_remove_btns.clear();

	for (size_t index = 0; index < _items.size(); ++index)
	{
		auto row = ui::dom::create("div");
		row.addClass("dns-row");
		if (index == 0)
			row.addClass("primary");

		auto no = ui::dom::create("span");
		no.addClass("no").text(std::to_string(index + 1));
		row.append(no);

		auto host = ui::dom::create("span");
		host.addClass("host").text(_items[index]);
		row.append(host);

		auto type = ui::dom::create("span");
		type.addClass("type").text(upstreamType(_items[index]));
		row.append(type);

		auto remove_btn = ui::dom::create("button");
		remove_btn.addClass("x").text("✕");
		row.append(remove_btn);
		remove_btn.on(
			ui::dom::Event::Click,
			[this](std::string action, js::Value) -> bool
			{
				constexpr std::string_view kPrefix{ "remove:" };
				if (!action.starts_with(kPrefix))
					return false;

				int		   handle = -1;
				const auto number = std::string_view{ action }.substr(kPrefix.size());
				if (const auto [ptr, ec] = std::from_chars(number.data(), number.data() + number.size(), handle);
					ec == std::errc{} && ptr == number.data() + number.size())
					_removeByButton(handle);

				return false;
			},
			"remove:" + std::to_string(remove_btn.handle()),
			{ .persist = true }
		);

		_remove_btns.push_back(remove_btn);
		_list.append(row);
	}
}

void DnsServers::_removeByButton(int handle)
{
	const auto it = std::ranges::find_if(_remove_btns, [&](const auto& btn) { return btn.handle() == handle; });
	if (it == _remove_btns.end())
		return;

	const auto index = static_cast<std::size_t>(std::distance(_remove_btns.begin(), it));
	if (index >= _items.size())
		return;

	const std::string removed = _items[index];
	_items.erase(_items.begin() + static_cast<std::ptrdiff_t>(index));
	_renderItems();
	_notifyChange("remove", removed);
}

void DnsServers::_notifyChange(std::string_view action, std::string_view value)
{
	eventCPP({ _name, std::string{ action }, std::string{ value } }, _event_click);
}
