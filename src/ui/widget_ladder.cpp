module;

#include "../core/macros.hpp"

module ui.widget_ladder;

import std;
import core.debug;
import core.localization;
import core.types;
import core.utils;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

Ladder::Ladder(std::string_view name) : BaseElement(name)
{
}

void Ladder::create(std::string_view selector)
{
	auto parent = ui::dom::querySelector(selector);

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("div");
	_root.id(_name).addClass("ladder").show();
	parent.append(_root);

	_created = true;
}

Ladder::RowWidgets Ladder::_makeRow() const
{
	RowWidgets row;

	row.root = ui::dom::create("div");
	row.root.addClass("rung");

	row.no = ui::dom::create("div");
	row.no.addClass("no");
	row.root.append(row.no);

	auto body = ui::dom::create("div");
	body.addClass("rbody");
	row.root.append(body);

	auto title = ui::dom::create("div");
	title.addClass("title");
	body.append(title);

	row.name = ui::dom::create("span");
	title.append(row.name);

	row.tag = ui::dom::create("span");
	row.tag.addClass("tag").addClass("good");
	title.append(row.tag);

	row.meta = ui::dom::create("div");
	row.meta.addClass("meta");
	body.append(row.meta);

	auto weight = ui::dom::create("div");
	weight.addClass("weight");
	row.root.append(weight);

	auto track = ui::dom::create("div");
	track.addClass("track");
	weight.append(track);

	row.count = ui::dom::create("span");
	row.count.addClass("val");
	weight.append(row.count);

	row.fill = ui::dom::create("i");
	track.append(row.fill);

	return row;
}

void Ladder::setRows(std::vector<Row> rows)
{
	if (!_created)
		return;

	if (rows.empty())
	{
		for (auto& row : _rows)
			row.root.remove();
		_rows.clear();
		_order.clear();

		if (!_empty_shown)
		{
			_empty = ui::dom::create("div");
			_empty.addClass("ladder_empty").text(Localization::Str{ "str_ladder_empty" }());
			_root.append(_empty);
			_empty_shown = true;
		}
		return;
	}

	if (_empty_shown)
	{
		_empty.remove();
		_empty		 = {};
		_empty_shown = false;
	}

	// Hand the existing widgets over to the incoming rows by label: a strategy
	// keeps its DOM node, so replacing the whole subtree (and the flicker that
	// came with it) is not needed.
	std::unordered_map<std::string, RowWidgets> existing;
	existing.reserve(_rows.size());
	for (auto& row : _rows)
		existing.emplace(row.label, std::move(row));
	_rows.clear();
	_rows.reserve(rows.size());

	double max_weight = 0.0;
	size_t max_hosts  = 1;
	for (const auto& row : rows)
	{
		if (row.has_weight)
			max_weight = std::max(max_weight, row.weight);
		max_hosts = std::max(max_hosts, row.hosts);
	}

	bool					 created_any = false;
	std::vector<std::string> labels;
	labels.reserve(rows.size());

	for (size_t index = 0; index < rows.size(); ++index)
	{
		const auto& data = rows[index];
		labels.push_back(data.label);

		RowWidgets widgets;
		if (auto it = existing.find(data.label); it != existing.end())
		{
			widgets = std::move(it->second);
			existing.erase(it);
		}
		else
		{
			widgets = _makeRow();
			widgets.name.text(data.label);
			created_any = true;
		}
		widgets.label = data.label;

		const std::string no = std::to_string(data.number >= 0 ? data.number : static_cast<int>(index) + 1);
		if (widgets.cache_no != no)
		{
			widgets.no.text(no);
			widgets.cache_no = no;
		}

		const std::string tag = utils::format(Localization::Str{ "str_zapret_ladder_hosts" }(), data.hosts);
		if (widgets.cache_tag != tag)
		{
			widgets.tag.text(tag);
			widgets.cache_tag = tag;
		}

		const std::string meta = data.speed > 0.0 ? utils::format("v={:.1f} {}", data.speed / 1024.0, Localization::Str{ "str_zapret_kbps" }())
												  : Localization::Str{ "str_zapret_speed_unknown" }();
		if (widgets.cache_meta != meta)
		{
			widgets.meta.text(meta);
			widgets.cache_meta = meta;
		}

		const std::string count = data.has_weight ? utils::format("w={:.2f}", data.weight) : std::string{ "w=—" };
		if (widgets.cache_count != count)
		{
			widgets.count.text(count);
			widgets.cache_count = count;
		}

		const double ratio =
			data.has_weight && max_weight > 0.0 ? data.weight / max_weight : static_cast<double>(data.hosts) / static_cast<double>(max_hosts);
		const std::string fill = utils::format("{:.0f}%", std::clamp(ratio, 0.0, 1.0) * 100.0);
		if (widgets.cache_fill != fill)
		{
			widgets.fill.style("width", fill);
			widgets.cache_fill = fill;
		}

		const bool current = index == 0;
		if (widgets.current != current)
		{
			if (current)
				widgets.root.addClass("current");
			else
				widgets.root.removeClass("current");
			widgets.current = current;
		}

		_rows.push_back(std::move(widgets));
	}

	// Drop the strategies that are gone, then re-append only when the order
	// really changed (weights cross rarely) - append() is what moves a node.
	for (auto& entry : existing)
		entry.second.root.remove();

	if (created_any || labels != _order)
	{
		for (auto& row : _rows)
			_root.appendMove(row.root);
		_order = std::move(labels);
	}
}
