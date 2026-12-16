export module ui.widget_ladder;

import std;
import core.localization;
import core.types;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

// Strategy ladder: one .rung per strategy with its host coverage plus the
// Lua-reported weight (decayed score) and measured speed where available.
// Only real data — `helperValidHosts()` gives (host, strategy) for coverage,
// the Lua rating exports weight and speed. Weight/speed left unset render as
// an honest "no data"; scores are signed (a failed strategy goes negative).
//
// The rows are updated in place: weight and speed drift every second, and a
// full rebuild would make the whole card flicker and reflow on each tick.
export class Ladder final : public BaseElement
{
public:
	struct Row
	{
		std::string label;
		int			number{ -1 };	 // strategy number for the badge; -1 = show the row order
		size_t		hosts{ 0 };
		bool		has_weight{ false };	// false = Lua has no rating for this row
		double		weight{ 0.0 };			// decayed score (Lua); negative when failed
		double		speed{ 0.0 };			// measured goodput B/s (Lua); 0 = not measured

		bool operator==(const Row&) const = default;
	};

private:
	struct RowWidgets
	{
		ui::dom::Element root;
		ui::dom::Element name;
		ui::dom::Element no;
		ui::dom::Element tag;
		ui::dom::Element meta;
		ui::dom::Element count;
		ui::dom::Element fill;

		std::string label;
		// Last rendered values: a DOM write is a WebView round-trip, so only
		// touch the element when its text or width really changes.
		std::string cache_no;
		std::string cache_tag;
		std::string cache_meta;
		std::string cache_count;
		std::string cache_fill;
		bool		current{ false };
	};

	RowWidgets				 _makeRow() const;
	std::vector<RowWidgets>	 _rows;
	std::vector<std::string> _order;	// labels in the order they are rendered
	ui::dom::Element		 _empty;
	bool					 _empty_shown{ false };

public:
	Ladder(std::string_view name);

	void create(std::string_view selector);

	/** Updates the rows in place. Caller passes them already sorted (best
	 *  first); only changed texts and the bar width are written to the DOM.
	 */
	void setRows(std::vector<Row> rows);
};
