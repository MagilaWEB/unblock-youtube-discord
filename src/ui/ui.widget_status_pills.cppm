export module ui.widget_status_pills;

import std;
import core.types;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

// Row of compact status pills for the topbar (Zapret / DNS / Telegram).
// One pill per service, driven purely from the live service state by the
// page controller. Colours follow the design tokens: ok / warn / bad / off.
// A pill is not interactive — the status line under the card keeps the
// click-to-report behaviour.
export class StatusPills final : public BaseElement
{
public:
	enum class State : u8
	{
		Off,
		Ok,
		Warn,
		Bad
	};

private:
	struct Pill
	{
		ui::dom::Element root;
		ui::dom::Element dot;
		ui::dom::Element label;
		State			 state{ State::Off };
		bool			 has_state{ false };
		std::string		 text;
	};

	ui::dom::Element						  _container;
	std::vector<std::pair<std::string, Pill>> _pills;

	[[nodiscard]] Pill* _find(std::string_view id);

public:
	StatusPills(std::string_view name);

	/** Binds to the pill container (the topbar .pill-set). */
	void create(std::string_view selector);

	/** Declares a pill; the call order is the on-screen order. Idempotent. */
	void add(std::string_view id);

	/** Sets the pill state and label. Touches the DOM only on a real change. */
	void set(std::string_view id, State state, std::string_view text);
};
