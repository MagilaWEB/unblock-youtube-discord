module;

#include "../core/macros.hpp"

module ui.widget_orb;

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
	struct Band
	{
		pcstr c1;
		pcstr c2;
	};

	Band bandFor(std::string_view state_class)
	{
		if (state_class == "warn")
			return { "#fdba74", "#fbbf24" };
		if (state_class == "bad")
			return { "#fca5a5", "#f87171" };
		if (state_class == "off")
			return { "#94a3b8", "#64748b" };
		return { "#22d3ee", "#4f7dff" };
	}
}	 // namespace

Orb::Orb(std::string_view name) : BaseElement(name)
{
}

void Orb::create(std::string_view selector)
{
	auto parent = ui::dom::querySelector(selector);
	if (!parent.valid())
		return;

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("div");
	_root.id(_name).addClass("orb").show();
	parent.append(_root);

	auto core = ui::dom::create("div");
	core.addClass("orb-core");
	_root.append(core);

	_state = ui::dom::create("span");
	_state.addClass("state");
	core.append(_state);

	_pct = ui::dom::create("span");
	_pct.addClass("pct");
	core.append(_pct);

	_meta = ui::dom::create("span");
	_meta.addClass("meta").text(Localization::Str{ "str_orb_meta" }());
	core.append(_meta);

	_created = true;
}

void Orb::_applyBackground(int percent)
{
	const Band band = bandFor(_last_class);
	const int  pct	= std::clamp(percent, 0, 100);

	// Two layers like the mock: a dark radial mask keeps the ring reading as a
	// ring, so the core label sits on the dark inner disc instead of the fill.
	_root.style(
		"background",
		utils::format(
			"radial-gradient(closest-side, rgba(7,9,15,0.92) 68%, transparent 69%), conic-gradient(from 210deg, {} 0%, {} {}%, "
			"rgba(120,150,255,0.16) {}%, rgba(120,150,255,0.16) 100%)",
			band.c1,
			band.c2,
			pct,
			pct
		)
	);
}

void Orb::set(int percent, std::string_view state_text, std::string_view state_class)
{
	if (!_created)
		return;

	if (state_class != _last_class)
	{
		_last_class = std::string{ state_class };
		_root.removeClass("band-warn").removeClass("band-bad").removeClass("paused");
		if (state_class == "warn")
			_root.addClass("band-warn");
		else if (state_class == "bad")
			_root.addClass("band-bad");
		else if (state_class == "off")
			_root.addClass("paused");

		_state.removeClass("ok").removeClass("off");
		if (state_class == "ok")
			_state.addClass("ok");
		else if (state_class == "off")
			_state.addClass("off");

		_applyBackground(percent);	  // band colours changed
	}

	if (percent != _last_pct)
	{
		_last_pct = percent;
		_pct.html("");
		_pct.text(std::to_string(percent) + "%");
		_applyBackground(percent);
	}

	// "No data" shows only the state text: the mock hides the percentage then.
	if (state_class == "off")
		_pct.hide();
	else
		_pct.show();

	if (state_text != _last_state)
	{
		_last_state = std::string{ state_text };
		_state.html("");
		_state.text(state_text);
	}
}
