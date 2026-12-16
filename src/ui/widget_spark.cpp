module;

#include "../core/macros.hpp"

module ui.widget_spark;

import std;
import core.debug;
import core.localization;
import core.types;
import core.utils;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

Spark::Spark(std::string_view name) : BaseElement(name)
{
}

void Spark::create(std::string_view selector)
{
	auto parent = ui::dom::querySelector(selector);

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("div");
	_root.id(_name).addClass("spark").show();
	parent.append(_root);

	auto plot = ui::dom::create("div");
	plot.addClass("spark-plot");
	_root.append(plot);

	// Y axis: the unit caption plus top/middle/zero marks, all text set on
	// every render because the scale follows the visible history.
	auto y_axis = ui::dom::create("div");
	y_axis.addClass("spark-y");
	_axis_top	= ui::dom::create("span");
	_axis_mid	= ui::dom::create("span");
	_axis_zero	= ui::dom::create("span");
	auto y_unit = ui::dom::create("span");
	y_unit.addClass("spark-y-title").text(Localization::Str{ "str_spark_unit" }());
	y_axis.append(_axis_top);
	y_axis.append(_axis_mid);
	y_axis.append(_axis_zero);
	y_axis.append(y_unit);
	plot.append(y_axis);

	// The chart itself: one stretched viewBox, three painted paths. Strokes use
	// non-scaling-stroke so the non-uniform scale keeps them 2 px, not smeared.
	auto svg = ui::dom::createSvg("svg");
	svg.addClass("spark-svg");
	svg.setAttr("viewBox", "0 0 100 100");
	svg.setAttr("preserveAspectRatio", "none");

	auto defs = ui::dom::createSvg("defs");
	auto grad = ui::dom::createSvg("linearGradient");
	grad.id("spark-grad");
	grad.setAttr("x1", "0").setAttr("y1", "0").setAttr("x2", "0").setAttr("y2", "1");
	auto stop_top = ui::dom::createSvg("stop");
	stop_top.addClass("spark-grad-top").setAttr("offset", "0");
	auto stop_bottom = ui::dom::createSvg("stop");
	stop_bottom.addClass("spark-grad-bottom").setAttr("offset", "1");
	grad.append(stop_top);
	grad.append(stop_bottom);
	defs.append(grad);
	svg.append(defs);

	_area = ui::dom::createSvg("path");
	_area.addClass("spark-area");
	_up_line = ui::dom::createSvg("path");
	_up_line.addClass("spark-up");
	_down_line = ui::dom::createSvg("path");
	_down_line.addClass("spark-line");
	svg.append(_area);
	svg.append(_up_line);
	svg.append(_down_line);
	plot.append(svg);

	// Current values sit next to the right end of their line; a dot marks the
	// exact end on the plot and a short dash ties the value to it.
	_down_now = ui::dom::create("span");
	_down_now.addClass("spark-now").addClass("down").text("0.0");
	_up_now = ui::dom::create("span");
	_up_now.addClass("spark-now").addClass("up").text("0.0");
	plot.append(_down_now);
	plot.append(_up_now);

	_down_dot = ui::dom::create("i");
	_down_dot.addClass("spark-dot").addClass("down");
	_up_dot = ui::dom::create("i");
	_up_dot.addClass("spark-dot").addClass("up");
	plot.append(_down_dot);
	plot.append(_up_dot);

	auto x_axis = ui::dom::create("div");
	x_axis.addClass("spark-x");
	auto x_left = ui::dom::create("span");
	x_left.text(utils::format(Localization::Str{ "str_spark_seconds_ago" }(), c_window.count()));
	auto x_mid = ui::dom::create("span");
	x_mid.text(utils::format(Localization::Str{ "str_spark_seconds_ago" }(), c_window.count() / 2));
	auto x_now = ui::dom::create("span");
	x_now.addClass("spark-x-now").text(Localization::Str{ "str_spark_now" }());
	x_axis.append(x_left);
	x_axis.append(x_mid);
	x_axis.append(x_now);
	plot.append(x_axis);

	// Hover readout: a cursor line and a compact tooltip with the nearest
	// recorded sample. Both stay hidden until the pointer moves over the plot.
	_hover_line = ui::dom::create("div");
	_hover_line.addClass("spark-hover-line");
	plot.append(_hover_line);

	_hover_tip = ui::dom::create("div");
	_hover_tip.addClass("spark-tip");
	_hover_time = ui::dom::create("span");
	_hover_time.addClass("spark-tip-time");
	_hover_tip.append(_hover_time);

	const auto tip_row = [this](bool up) -> ui::dom::Element
	{
		auto row = ui::dom::create("div");
		row.addClass("spark-tip-row");

		auto dot = ui::dom::create("i");
		dot.addClass("spark-tip-dot").addClass(up ? "up" : "down");
		row.append(dot);

		auto label = ui::dom::create("span");
		label.text(up ? Localization::Str{ "str_spark_up" }() : Localization::Str{ "str_spark_down" }());
		row.append(label);

		auto value = ui::dom::create("b");
		value.text("0.0");
		row.append(value);

		auto unit = ui::dom::create("span");
		unit.text(" " + Localization::Str{ "str_spark_unit" }());
		row.append(unit);

		_hover_tip.append(row);
		return value;
	};
	_hover_down = tip_row(false);
	_hover_up	= tip_row(true);
	plot.append(_hover_tip);

	plot.on(
		ui::dom::Event::MouseMove,
		[this](std::string, js::Value value) -> bool
		{
			_onHoverMove(value.toString());
			return false;
		},
		_name,
		{ .persist = true }
	);
	plot.on(
		ui::dom::Event::MouseLeave,
		[this](std::string, js::Value) -> bool
		{
			_hideHover();
			return false;
		},
		_name,
		{ .persist = true }
	);

	// Honest empty state: shown until a real sample arrives, so the chart is
	// never a bare rectangle.
	_empty = ui::dom::create("span");
	_empty.addClass("spark-empty").text(Localization::Str{ "str_zapret_spark_nodata" }());
	_root.append(_empty);
	_empty.show();

	_created = true;
}

void Spark::createLegend(std::string_view selector)
{
	auto parent = ui::dom::querySelector(selector);

	_legend = ui::dom::create("div");
	_legend.addClass("spark-legend").show();
	parent.append(_legend);

	auto series = [this](bool up, std::string_view label)
	{
		auto item = ui::dom::create("span");

		auto swatch = ui::dom::create("i");
		swatch.addClass("lg").addClass(up ? "lg-up" : "lg-down");
		item.append(swatch);

		auto label_el = ui::dom::create("span");
		label_el.text(std::string{ label } + " ");
		item.append(label_el);

		auto value = ui::dom::create("b");
		value.text("0.0");
		item.append(value);

		auto unit = ui::dom::create("span");
		unit.text(" " + Localization::Str{ "str_spark_unit" }());
		item.append(unit);

		_legend.append(item);
		return value;
	};

	_down_value = series(false, Localization::Str{ "str_spark_down" }());
	_up_value	= series(true, Localization::Str{ "str_spark_up" }());

	auto ping_item	= ui::dom::create("span");
	auto ping_label = ui::dom::create("span");
	ping_label.text(std::string{ Localization::Str{ "str_zapret_spark_ping" }() } + " ");
	ping_item.append(ping_label);

	_ping_value = ui::dom::create("b");
	_ping_value.text("—");
	ping_item.append(_ping_value);

	auto ping_unit = ui::dom::create("span");
	ping_unit.text(" " + Localization::Str{ "str_zapret_spark_ping_unit" }());
	ping_item.append(ping_unit);

	_legend.append(ping_item);
}

void Spark::push(double down_mbps, double up_mbps)
{
	if (!_created)
		return;

	const auto now = std::chrono::steady_clock::now();

	// The window is a time window, not a sample count: drop everything older
	// than c_window, so a fast caller (or a burst of duplicates) can never
	// compress the visible history.
	while (!_history.empty() && now - _history.front().time > c_window)
		_history.pop_front();

	const double down = std::max(0.0, down_mbps);
	const double up	  = std::max(0.0, up_mbps);

	// Two reads inside the same 900 ms slot describe the same second of
	// traffic: refresh that point instead of stacking another one next to it.
	if (!_history.empty() && now - _history.back().time < std::chrono::milliseconds(900))
	{
		_history.back().down = down;
		_history.back().up	 = up;
	}
	else
		_history.push_back(Sample{ now, down, up });

	if (down > 0.0 || up > 0.0)
		_has_data = true;

	_render();
}

void Spark::setPing(double ms)
{
	if (!_ping_value.valid())
		return;

	_ping_value.html("");
	_ping_value.text(ms < 0.0 ? std::string{ "—" } : utils::format("{:.0f}", ms));
}

void Spark::_hideHover()
{
	if (!_hover_active)
		return;

	_hover_active = false;
	if (_hover_line.valid())
		_hover_line.removeClass("active");
	if (_hover_tip.valid())
		_hover_tip.removeClass("active");
}

void Spark::_onHoverMove(std::string_view detail)
{
	if (!_has_data || _history.empty() || !_hover_tip.valid())
	{
		_hideHover();
		return;
	}

	std::array<double, 2> coords{};
	size_t				  count = 0;
	for (auto token_range : detail | std::views::split(','))
	{
		if (count >= coords.size())
		{
			_hideHover();
			return;
		}

		const std::string_view token{ std::ranges::data(token_range), std::ranges::size(token_range) };
		const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), coords[count]);
		if (ec != std::errc{} || ptr != token.data() + token.size())
		{
			_hideHover();
			return;
		}
		++count;
	}
	if (count != coords.size())
	{
		_hideHover();
		return;
	}

	_hover_x	  = std::clamp(coords[0], 0.0, 1.0);
	_hover_y	  = std::clamp(coords[1], 0.0, 1.0);
	_hover_active = true;
	_updateHover();
}

void Spark::_updateHover()
{
	if (!_hover_active || !_has_data || _history.empty() || !_hover_tip.valid())
	{
		_hideHover();
		return;
	}

	const auto	 now	  = std::chrono::steady_clock::now();
	const double window	  = static_cast<double>(c_window.count());
	const auto	 sample_x = [&now, window](const Sample& sample)
	{
		const double age = std::chrono::duration<double>(now - sample.time).count();
		return 1.0 - std::min(1.0, age / window);
	};

	// The drawn history starts at its oldest sample: the area to the left of
	// it is empty, so hovering there hides the readout instead of inventing
	// values.
	const Sample& oldest   = _history.front();
	const double  oldest_x = sample_x(oldest);
	if (_hover_x < oldest_x)
	{
		_hideHover();
		return;
	}

	const Sample* nearest	   = &oldest;
	double		  nearest_dist = std::abs(_hover_x - oldest_x);
	for (const auto& sample : _history | std::views::drop(1))
	{
		const double dist = std::abs(_hover_x - sample_x(sample));
		if (dist < nearest_dist)
		{
			nearest		 = &sample;
			nearest_dist = dist;
		}
	}

	const double age	 = std::chrono::duration<double>(now - nearest->time).count();
	const s64	 seconds = static_cast<s64>(std::lround(age));
	if (_hover_time.valid())
		_hover_time.text(
			seconds <= 0 ? Localization::Str{ "str_spark_now" }() : utils::format(Localization::Str{ "str_spark_seconds_ago" }(), seconds)
		);

	if (_hover_down.valid())
		_hover_down.text(utils::format("{:.1f}", nearest->down));
	if (_hover_up.valid())
		_hover_up.text(utils::format("{:.1f}", nearest->up));

	const std::string left = utils::format("{:.2f}%", _hover_x * 100.0);
	_hover_line.style("left", left).addClass("active");

	const double tip_y = std::clamp(_hover_y, 0.10, 0.90);
	_hover_tip.style("left", left).style("top", utils::format("{:.2f}%", tip_y * 100.0));
	if (_hover_x > 0.5)
		_hover_tip.addClass("right");
	else
		_hover_tip.removeClass("right");
	_hover_tip.addClass("active");
}

double Spark::_niceMax(double value)
{
	if (value <= 1.0)
		return 1.0;

	// 1 / 2 / 5 x 10^n: the axis then reads 0 / half / ceiling, never 0.83.
	const double power = std::pow(10.0, std::floor(std::log10(value)));
	const double norm  = value / power;
	const double step  = norm <= 1.0 ? 1.0 : norm <= 2.0 ? 2.0 : norm <= 5.0 ? 5.0 : 10.0;
	return step * power;
}

std::string Spark::_seriesPath(bool up) const
{
	const auto now = std::chrono::steady_clock::now();

	// Age maps to x: the newest sample sits at the right edge, the oldest one
	// in the window at the left, so the axis labels are real seconds.
	std::vector<std::pair<double, double>> points;
	points.reserve(_history.size());
	for (const auto& sample : _history)
	{
		const double age   = std::chrono::duration<double>(now - sample.time).count();
		const double x	   = 100.0 - std::min(100.0, age / static_cast<double>(c_window.count()) * 100.0);
		const double value = up ? sample.up : sample.down;
		points.emplace_back(x, 100.0 - std::min(100.0, value / _max * 100.0));
	}

	if (points.empty())
		return {};

	// 1-2-1 kernel over the samples: the curve stays calm without hiding dips.
	std::vector<std::pair<double, double>> smooth = points;
	for (size_t i = 0; i < points.size(); ++i)
	{
		const double prev = points[i > 0 ? i - 1 : 0].second;
		const double next = points[i + 1 < points.size() ? i + 1 : points.size() - 1].second;
		smooth[i].second  = (prev + 2.0 * points[i].second + next) / 4.0;
	}

	// Quadratic segments through the midpoints, same shape as the mockup.
	std::string d = utils::format("M {:.2f} {:.2f}", smooth.front().first, smooth.front().second);
	for (size_t i = 1; i + 1 < smooth.size(); ++i)
		d += utils::format(
			" Q {:.2f} {:.2f} {:.2f} {:.2f}",
			smooth[i].first,
			smooth[i].second,
			(smooth[i].first + smooth[i + 1].first) / 2.0,
			(smooth[i].second + smooth[i + 1].second) / 2.0
		);
	const auto& last  = smooth.back();
	d				 += utils::format(" Q {:.2f} {:.2f} {:.2f} {:.2f}", last.first, last.second, last.first, last.second);
	return d;
}

void Spark::_render()
{
	if (_history.empty())
	{
		_hideHover();
		return;
	}

	// Ceiling: the maximum of the visible history. No decay of its own - a
	// burst stays on the same scale while it is inside the window, and the
	// scale changes only when the burst actually leaves it.
	double history_max = 0.0;
	for (const auto& sample : _history)
		history_max = std::max({ history_max, sample.down, sample.up });
	_max = _niceMax(history_max);

	const std::string down = _seriesPath(false);
	_area.setAttr("d", down + " L 100 100 L 0 100 Z");
	_down_line.setAttr("d", down);
	_up_line.setAttr("d", _seriesPath(true));

	const auto	 percent_of = [this](double v) { return std::min(100.0, v / _max * 100.0); };
	const double down_true	= percent_of(_history.back().down);
	const double up_true	= percent_of(_history.back().up);

	// The dots mark the exact line ends; the labels beside them may be nudged
	// apart when the values are close, and each label carries a dash back to
	// the plot so it is obvious which value belongs to which series.
	_down_dot.style("bottom", utils::format("{:.2f}%", down_true));
	_up_dot.style("bottom", utils::format("{:.2f}%", up_true));

	double down_pct = down_true;
	double up_pct	= up_true;

	if (std::abs(down_pct - up_pct) < 16.0)
	{
		if (down_pct >= up_pct)
			down_pct = std::min(100.0, up_pct + 16.0);
		else
			up_pct = std::min(100.0, down_pct + 16.0);
	}

	_down_now.style("bottom", utils::format("{:.2f}%", down_pct));
	_up_now.style("bottom", utils::format("{:.2f}%", up_pct));

	_down_now.html("");
	_down_now.text(utils::format("{:.1f}", _history.back().down));
	_up_now.html("");
	_up_now.text(utils::format("{:.1f}", _history.back().up));

	const auto label = [](ui::dom::Element& node, double v)
	{
		// 0/2.5/5 reads as a scale; 0/2/5 does not.
		const double rounded = std::round(v);
		node.html("");
		node.text(std::abs(v - rounded) < 0.05 ? utils::format("{:.0f}", rounded) : utils::format("{:.1f}", v));
	};
	label(_axis_top, _max);
	label(_axis_mid, _max / 2.0);
	label(_axis_zero, 0.0);

	if (_empty.valid())
	{
		if (_has_data)
			_empty.hide();
		else
			_empty.show();
	}

	if (_down_value.valid())
	{
		_down_value.html("");
		_down_value.text(utils::format("{:.1f}", _history.back().down));
	}

	if (_up_value.valid())
	{
		_up_value.html("");
		_up_value.text(utils::format("{:.1f}", _history.back().up));
	}

	if (_hover_active)
		_updateHover();
}
