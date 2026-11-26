export module ui.widget_button;

import std;
import core.localization;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

export class Button final : public BaseElement
{
	ui::dom::Element _inner;		 // the clickable <button class="btn"> (== root)
	ui::dom::Element _title_node;	 // the title's own node, kept apart from the icon
	std::string		 _title;
	bool			 _enabled{ true };

public:
	Button(std::string_view name);

	void create(std::string_view selector, Localization::Str title, bool first = false);
	void addEventClick(std::function<bool(JSArgs)>&& callback);
	void setTitle(Localization::Str title);
	void setEnabled(bool state);

	/** Variant/modifier class on the root (ghost / primary / wide / danger). */
	void addModifier(std::string_view modifier);
	/** Prepends an inline SVG icon ahead of the title. */
	void setIcon(std::string_view svg);
};
