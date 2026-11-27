export module ui.widget_toggle;

import std;
import core.localization;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

// Service toggle in the concept's card style (.svc): an icon, a name, an
// optional hint line and a switch. Clicking the whole card flips the state.
// The description keeps the hover pop-up (info_description).
export class Toggle final : public BaseElement
{
	ui::dom::Element _icon;
	ui::dom::Element _name_label;
	ui::dom::Element _hint_label;
	ui::dom::Element _description;	  // hover pop-up, lives in <body> (info_description)
	bool			 _state{ false };

	void _apply();

public:
	Toggle(std::string_view name);
	~Toggle() override;

	void create(std::string_view selector, Localization::Str title, Localization::Str description, bool first = false);
	void addEventClick(std::function<bool(JSArgs)>&& callback);

	/** Icon shown in the .ico square (inline SVG markup, no text glyph). */
	void setIcon(std::string svg);
	/** Optional second line under the name (a hint, a count). */
	void setHint(std::string text);

	void setState(bool state);
	bool getState();
};
