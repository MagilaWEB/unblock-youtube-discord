export module ui.widget_spark;

import std;
import core.localization;
import core.types;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

// Throughput history over a real time window: samples are timestamped and live
// exactly c_window seconds, so the chart keeps 90 seconds of history no matter
// how often the caller pushes (a second beat, a burst of ticks, a duplicate
// read). Drawn as the mockup does it - blue download line with a gradient area
// under it, dashed violet upload line, Mbps y-axis and a "seconds ago" x-axis -
// as an SVG path built in C++ (no JS, no canvas, no drawing loop).
export class Spark final : public BaseElement
{
public:
	/** History window. The x-axis labels are seconds, not sample counts. */
	static constexpr std::chrono::seconds c_window{ 90 };

private:
	struct Sample
	{
		std::chrono::steady_clock::time_point time;
		double								  down;
		double								  up;
	};

	ui::dom::Element _legend;
	ui::dom::Element _down_value;
	ui::dom::Element _up_value;
	ui::dom::Element _ping_value;
	ui::dom::Element _empty;	// "no data" overlay until the first sample

	ui::dom::Element _area;
	ui::dom::Element _down_line;
	ui::dom::Element _up_line;
	ui::dom::Element _axis_top;
	ui::dom::Element _axis_mid;
	ui::dom::Element _axis_zero;
	ui::dom::Element _down_now;
	ui::dom::Element _up_now;
	ui::dom::Element _down_dot;
	ui::dom::Element _up_dot;

	std::deque<Sample> _history;
	double			   _max{ 1.0 };
	bool			   _has_data{ false };

	void						_render();
	[[nodiscard]] std::string	_seriesPath(bool up) const;
	[[nodiscard]] static double _niceMax(double value);

public:
	Spark(std::string_view name);

	/** Creates the .spark chart box in the given container. */
	void create(std::string_view selector);

	/** Creates the .spark-legend row (labels + live values + latency). */
	void createLegend(std::string_view selector);

	/** Appends one sample (both in Mbps). A call less than 900 ms after the
	 *  previous one refreshes the newest sample instead of adding
	 * another, so
	 *  a fast caller does not compress the window. */
	void push(double down_mbps, double up_mbps);

	/** Sets the probe latency in the legend (ms). Pass < 0 when unknown. */
	void setPing(double ms);
};
