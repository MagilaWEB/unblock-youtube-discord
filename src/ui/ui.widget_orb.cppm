export module ui.widget_orb;

import std;
import core.localization;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

// Effectiveness orb: a CSS conic-gradient ring with the percentage in the
// middle. The fill is computed in C++ and written as an inline background (no
// CSS custom property round trip, no JS). State buckets colour the ring and
// the label: ok / warn / bad / off.
export class Orb final : public BaseElement
{
	ui::dom::Element _state;
	ui::dom::Element _pct;
	ui::dom::Element _meta;

	int			_last_pct{ -1 };
	std::string _last_state;
	std::string _last_class;
	bool		_pct_shown{ false };	// .pct is display:none until shown (concept.css)

	void _applyBackground(int percent);

public:
	Orb(std::string_view name);

	void create(std::string_view selector);

	/** percent 0..100; state_text is the big label; state_class is one of
	 *  ok / warn / bad / off. */
	void set(int percent, std::string_view state_text, std::string_view state_class);
};
