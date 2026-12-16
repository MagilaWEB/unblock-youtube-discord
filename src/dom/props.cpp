module dom.element;

import std;
import dom.view;
import ext.coco;

namespace ui::dom
{
	// --- Text -----------------------------------------------------------

	Element& Element::text(std::string_view value)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].textContent = {}", _h, value);

		return *this;
	}

	Element& Element::html(std::string_view value)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].innerHTML = {}", _h, value);

		return *this;
	}

	// --- Styles ------------------------------------------------------------

	Element& Element::style(std::string_view prop, int value)
	{
		if (auto* v = view(); v && _h >= 0)
			// Bracket notation: execute() JSON-quotes the string args, so a dot
			// would yield __dom[h].style."width" — a SyntaxError that kills the
			// whole script (the property was never applied).
			v->execute("__dom[{}].style[{}] = {}", _h, prop, value);

		return *this;
	}

	Element& Element::style(std::string_view prop, std::string_view value)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].style[{}] = {}", _h, prop, value);

		return *this;
	}

	Element& Element::removeStyle(std::string_view prop)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].style.removeProperty({})", _h, prop);

		return *this;
	}

	Element& Element::reflow()
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("void __dom[{}].offsetWidth", _h);

		return *this;
	}

	Element& Element::cssText(std::string_view css)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].style.cssText = {}", _h, css);

		return *this;
	}

	// --- Attributes ----------------------------------------------------------

	Element& Element::id(std::string_view value)
	{
		return setAttr("id", value);
	}

	Element& Element::setAttr(std::string_view attr, std::string_view value)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].setAttribute({}, {})", _h, attr, value);

		return *this;
	}

	std::string Element::getAttr(std::string_view attr) const
	{
		auto* v = view();
		if (!v || _h < 0 || blockedOnUiThread("getAttr"))
			return {};

		return coco::await(v->evaluate<std::string>("__dom_getAttr({}, {})", _h, attr)).value_or("");
	}

	bool Element::hasAttr(std::string_view attr) const
	{
		auto* v = view();
		if (!v || _h < 0 || blockedOnUiThread("hasAttr"))
			return false;

		return coco::await(v->evaluate<std::string>("__dom[{}] ? (__dom[{}].hasAttribute({}) ? '1' : '0') : '0'", _h, _h, attr)).value_or("0") == "1";
	}

	Element& Element::removeAttr(std::string_view attr)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].removeAttribute({})", _h, attr);

		return *this;
	}

	// --- Forms --------------------------------------------------------------

	Element& Element::value(std::string_view val)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].value = {}", _h, val);

		return *this;
	}

	std::string Element::valueStr() const
	{
		auto* v = view();
		if (!v || _h < 0 || blockedOnUiThread("valueStr"))
			return {};

		return coco::await(v->evaluate<std::string>("(__dom[{}] && __dom[{}].value) || ''", _h, _h)).value_or("");
	}

	void Element::bindStep(const Element& target, int delta) const
	{
		if (auto* v = view(); v && _h >= 0 && target._h >= 0)
			v->execute("__dom_bind_step({}, {}, {})", _h, target._h, delta);
	}

	Element& Element::checked(bool state)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].checked = {}", _h, state);

		return *this;
	}

	bool Element::isChecked() const
	{
		auto* v = view();
		if (!v || _h < 0 || blockedOnUiThread("isChecked"))
			return false;

		return coco::await(v->evaluate<std::string>("__dom[{}] ? (__dom[{}].checked ? '1' : '0') : '0'", _h, _h)).value_or("0") == "1";
	}
}
