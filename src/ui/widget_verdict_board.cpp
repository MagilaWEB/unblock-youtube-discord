module;

#include "../core/macros.hpp"

module ui.widget_verdict_board;

import std;
import core.debug;
import core.localization;
import core.types;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

namespace
{
	pcstr columnTitle(size_t index)
	{
		static constexpr pcstr c_titles[4]{ "str_verdict_col_valid", "str_verdict_col_check", "str_verdict_col_err", "str_verdict_col_ex" };
		return index < 4 ? c_titles[index] : "";
	}

	// Dot colour class per column (matches the design tokens).
	pcstr columnDot(size_t index)
	{
		static constexpr pcstr c_dots[4]{ "ok", "check", "warn", "bad" };
		return index < 4 ? c_dots[index] : "";
	}

	std::string toLower(std::string text)
	{
		std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}
}	 // namespace

VerdictBoard::VerdictBoard(std::string_view name) : BaseElement(name)
{
}

VerdictBoard::~VerdictBoard()
{
	// Chip tooltips live in <body>, outside _root: removing the board must take
	// them along or they stay orphaned in the document.
	for (auto& col : _chips)
		for (auto& node : col)
			node.desc.remove();

	_root.remove();
}

void VerdictBoard::create(std::string_view selector)
{
	auto parent = ui::dom::querySelector(selector);
	if (!parent.valid())
		return;

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("div");
	_root.id(_name).addClass("verdict_board").show();
	parent.append(_root);

	// Verdict banner (.note): warning icon + one sentence, mock-style.
	_banner = ui::dom::create("div");
	_banner.addClass("note");
	_root.append(_banner);

	auto ico = ui::dom::create("div");
	ico.addClass("ico");
	ico.html(
		R"(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M12 9v4M12 16.5v.5"/><path d="M10.3 3.9 2.6 17.2A2 2 0 0 0 4.3 20h15.4a2 2 0 0 0 1.7-2.8L13.7 3.9a2 2 0 0 0-3.4 0Z"/></svg>)"
	);
	_banner.append(ico);

	_banner_text = ui::dom::create("p");
	_banner.append(_banner_text);

	// Distribution bar + legend in their own card. The legend items are created
	// once and only their text is rewritten later.
	_share_card = ui::dom::create("div");
	_share_card.addClass("card").addClass("share-card");
	_root.append(_share_card);

	_share = ui::dom::create("div");
	_share.addClass("share-bar");
	_share_card.append(_share);

	for (auto& seg : _share_seg)
	{
		seg = ui::dom::create("i");
		_share.append(seg);
	}

	_legend = ui::dom::create("div");
	_legend.addClass("share-legend");
	_share_card.append(_legend);

	for (auto& item : _legend_item)
	{
		item = ui::dom::create("span");
		_legend.append(item);
	}

	_board = ui::dom::create("div");
	_board.addClass("board");
	_root.append(_board);

	// One muted line shown instead of the bar + columns when there is no live
	// data (a VPN pause or a stopped engine). Hidden by default: the visible
	// state is the `paused` class on the board root (the DOM show/hide helpers
	// only toggle a `.show` class, and this element has no `.show` rule).
	_placeholder = ui::dom::create("p");
	_placeholder.addClass("verdict_placeholder");
	_root.append(_placeholder);

	for (size_t i = 0; i < c_columns; ++i)
	{
		Column col;
		col.root = ui::dom::create("div");
		col.root.addClass("col");

		auto h3	 = ui::dom::create("h3");
		auto dot = ui::dom::create("span");
		dot.addClass("dot").addClass(columnDot(i));
		h3.append(dot);

		auto title = ui::dom::create("span");
		title.text(Localization::Str{ columnTitle(i) }());
		h3.append(title);

		col.count = ui::dom::create("span");
		col.count.addClass("n").text("0");
		h3.append(col.count);

		col.root.append(h3);

		col.chips = ui::dom::create("div");
		col.chips.addClass("chips");
		col.root.append(col.chips);

		col.more = ui::dom::create("button");
		col.more.addClass("verdict_more");
		col.root.append(col.more);
		col.more.on(
			ui::dom::Event::Click,
			[this, i](std::string, js::Value) -> bool
			{
				_shown[i] += c_batch;
				_syncChips(i);
				return false;
			},
			_name,
			{ .persist = true }
		);
		col.more.hide();

		_board.append(col.root);
		_cols.push_back(std::move(col));
	}

	_created = true;
}

std::vector<const VerdictBoard::Entry*> VerdictBoard::_filtered(size_t index) const
{
	std::vector<const Entry*> out;
	const std::string		  needle = toLower(_filter);

	for (const auto& entry : _data[index])
		if (needle.empty() || toLower(entry.host).contains(needle))
			out.push_back(&entry);

	return out;
}

void VerdictBoard::_syncChips(size_t index)
{
	if (index >= _cols.size())
		return;

	auto& col = _cols[index];

	const auto	 filtered = _filtered(index);
	const size_t shown	  = std::min(filtered.size(), _shown[index] + c_batch);

	// Reuse the existing chips by host: the page hands the same lists every
	// second, so rebuilding the nodes would flicker the whole card once a tick.
	std::unordered_map<std::string, ChipNode> pool;
	pool.reserve(_chips[index].size());
	for (auto& node : _chips[index])
		pool.emplace(node.host, std::move(node));

	std::vector<ChipNode> next;
	next.reserve(shown);

	for (size_t i = 0; i < shown; ++i)
	{
		const auto& entry = *filtered[i];
		const auto	text  = entry.note.empty() ? entry.host : entry.host + " — " + entry.note;

		ChipNode node;
		if (auto it = pool.find(entry.host); it != pool.end())
		{
			node = std::move(it->second);
			pool.erase(it);
		}
		else
		{
			node.host = entry.host;
			node.chip = ui::dom::create("span");
			node.chip.addClass("chip").addClass(columnDot(index));

			// The pop-up lives in <body>, not under the chip, so it has to be
			// remembered and dropped together with it.
			node.desc = ui::dom::create("p");
			node.desc.addClass("info_description");
			ui::dom::body().append(node.desc);
			node.chip.hoverPopup(node.desc, "info_description_active");
		}

		if (node.text != text)
		{
			node.text = text;
			node.chip.html("");
			node.chip.text(entry.host);
			node.desc.html("");
			node.desc.text(text);
		}

		next.push_back(std::move(node));
	}

	// Whatever stayed in the pool is gone from the list.
	for (auto& [host, node] : pool)
	{
		node.desc.remove();
		node.chip.remove();
	}

	// Re-append only when the order changed: appendMove() really moves a node,
	// and doing that every tick would be pointless churn.
	std::vector<std::string> order;
	order.reserve(next.size());
	for (const auto& node : next)
		order.push_back(node.host);

	if (order != _order[index])
	{
		for (auto& node : next)
			col.chips.appendMove(node.chip);
		_order[index] = std::move(order);
	}

	_chips[index] = std::move(next);

	// Empty state: one muted chip instead of the list, created once.
	if (shown == 0)
	{
		if (!_empty_node[index].valid())
		{
			_empty_node[index] = ui::dom::create("span");
			_empty_node[index].addClass("chip").addClass("mute").text(Localization::Str{ "str_verdict_empty" }());
		}

		if (!_empty_shown[index])
		{
			col.chips.appendMove(_empty_node[index]);
			_empty_shown[index] = true;
		}
	}
	else if (_empty_shown[index])
	{
		_empty_node[index].remove();
		_empty_shown[index] = false;
	}

	const std::string count =
		_filter.empty() ? std::to_string(_data[index].size()) : std::to_string(filtered.size()) + " / " + std::to_string(_data[index].size());
	if (_count_text[index] != count)
	{
		_count_text[index] = count;
		col.count.html("");
		col.count.text(count);
	}

	const bool		  more		= shown < filtered.size();
	const std::string more_text = more ? Localization::Str{ "str_verdict_more", shown, filtered.size() }() : std::string{};

	if (_more_visible[index] != more)
	{
		_more_visible[index] = more;
		if (more)
			col.more.show();
		else
			col.more.hide();
	}

	if (more && _more_text[index] != more_text)
	{
		_more_text[index] = more_text;
		col.more.html("");
		col.more.text(more_text);
	}
}

void VerdictBoard::_renderSummary()
{
	const size_t valid = _data[0].size();
	const size_t check = _data[1].size();
	const size_t err   = _data[2].size();
	const size_t ex	   = _data[3].size();
	const size_t dead  = err + ex;
	const size_t total = valid + check + dead;

	const auto percent = [total](size_t part) { return total != 0 ? static_cast<int>(part * 100 / total) : 0; };

	// The first three segments are independent roundings; the last one takes
	// the remainder so the bar always sums to exactly 100%.
	std::array<int, 4> pct{ percent(valid), percent(check), percent(err), 0 };
	pct[3] = total != 0 ? 100 - pct[0] - pct[1] - pct[2] : 0;

	const std::array<std::string, 4> legend{
		Localization::Str{ "str_verdict_legend_valid", pct[0], valid }
		  (),
		Localization::Str{ "str_verdict_legend_check", check }
		  (),
		Localization::Str{ "str_verdict_legend_err", err }
		  (),
		Localization::Str{ "str_verdict_legend_ex", ex }
		(),
	};

	for (size_t i = 0; i < c_columns; ++i)
	{
		if (_share_pct[i] != pct[i])
		{
			_share_pct[i] = pct[i];
			_share_seg[i].style("width", std::to_string(pct[i]) + "%");
		}

		if (_legend_text[i] != legend[i])
		{
			_legend_text[i] = legend[i];
			_legend_item[i].html("");
			_legend_item[i].text(legend[i]);
		}
	}
}

void VerdictBoard::setData(std::array<std::vector<Entry>, 4> data)
{
	if (!_created)
		return;

	if (data == _data)
		return;

	_data = std::move(data);
	_renderSummary();

	for (size_t i = 0; i < c_columns; ++i)
		_syncChips(i);
}

void VerdictBoard::setFilter(std::string filter)
{
	if (!_created)
		return;

	if (filter == _filter)
		return;

	_filter = std::move(filter);

	// A new query starts collapsed again.
	_shown.fill(0);

	for (size_t i = 0; i < c_columns; ++i)
		_syncChips(i);
}

void VerdictBoard::setBanner(std::string text, bool warn)
{
	if (!_banner_text.valid())
		return;

	_banner_text.html("");
	_banner_text.text(text);

	// Warning tone for a VPN pause; the plain note tone otherwise.
	if (_banner.valid())
	{
		if (warn)
			_banner.addClass("warn");
		else
			_banner.removeClass("warn");
	}
}

void VerdictBoard::setPlaceholder(std::string text)
{
	if (!_created || text == _placeholder_text)
		return;

	_placeholder_text = std::move(text);

	// The whole state lives on the root class: CSS hides the share bar and the
	// columns and shows the line. Toggling nodes individually does not work
	// here - show()/hide() only flip a `.show` class.
	if (_placeholder_text.empty())
	{
		_root.removeClass("paused");
		return;
	}

	_placeholder.html("");
	_placeholder.text(_placeholder_text);
	_root.addClass("paused");
}
