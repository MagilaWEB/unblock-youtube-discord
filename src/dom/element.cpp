module dom.element;

import std;
import dom.view;
import ext.coco;

namespace ui::dom
{
	namespace
	{
		std::atomic<int> s_next_handle{ 0 };

		// Visibility epochs: every show()/hide() carries a strictly
		// increasing per-handle number, JS applies max-wins only. A replayed
		// script carries a stale number and is ignored — a hidden modal
		// can never be resurrected, ordering stays causal.
		std::mutex			s_vis_mutex;
		std::map<int, long> s_vis_epoch;
	}

	// --- Classes ------------------------------------------------------

	Element& Element::addClass(std::string_view cls)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].classList.add({})", _h, cls);

		return *this;
	}

	Element& Element::removeClass(std::string_view cls)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].classList.remove({})", _h, cls);

		return *this;
	}

	Element& Element::toggleClass(std::string_view cls)
	{
		if (auto* v = view(); v && _h >= 0)
			v->execute("__dom[{}].classList.toggle({})", _h, cls);

		return *this;
	}

	bool Element::hasClass(std::string_view cls) const
	{
		auto* v = view();
		if (!v || _h < 0 || blockedOnUiThread("hasClass"))
			return false;

		return coco::await(v->evaluate<std::string>("__dom[{}] ? (__dom[{}].classList.contains({}) ? '1' : '0') : '0'", _h, _h, cls)).value_or("0")
			== "1";
	}

	// --- Visibility ----------------------------------------------------

	Element& Element::show()
	{
		if (auto* v = view(); v && _h >= 0)
		{
			long epoch = 0;
			{
				std::lock_guard lk{ s_vis_mutex };
				epoch = ++s_vis_epoch[_h];
			}
			v->execute("__dom_show({}, {})", _h, epoch);
		}

		return *this;
	}

	Element& Element::hide()
	{
		if (auto* v = view(); v && _h >= 0)
		{
			long epoch = 0;
			{
				std::lock_guard lk{ s_vis_mutex };
				epoch = ++s_vis_epoch[_h];
			}
			v->execute("__dom_hide({}, {})", _h, epoch);
		}

		return *this;
	}

	// --- Tree ---------------------------------------------------------

	Element& Element::append(const Element& child)
	{
		if (auto* v = view(); v && _h >= 0 && child._h >= 0)
			// Idempotent: a second pass only moves the node,
			// a replayed script is skipped instead of scrambling layout.
			v->execute("__dom_appendOnce({}, {})", _h, child._h);

		return *this;
	}

	Element& Element::appendMove(const Element& child)
	{
		if (auto* v = view(); v && _h >= 0 && child._h >= 0)
			// A real move: append() is idempotent and refuses to touch a child
			// that already sits under this parent, so it cannot reorder rows.
			v->execute("__dom_move({}, {})", _h, child._h);

		return *this;
	}

	Element& Element::prepend(const Element& child)
	{
		if (auto* v = view(); v && _h >= 0 && child._h >= 0)
			v->execute("__dom_prependOnce({}, {})", _h, child._h);

		return *this;
	}

	Element& Element::removeChild(const Element& child)
	{
		if (auto* v = view(); v && _h >= 0 && child._h >= 0)
			v->execute("__dom[{}].removeChild(__dom[{}])", _h, child._h);

		return *this;
	}

	Element Element::createChild(std::string_view tag)
	{
		if (auto* v = view(); v && _h >= 0)
		{
			int ch = s_next_handle++;
			v->execute("if (!__dom[{}]) {{ __dom[{}] = document.createElement({}); __dom[{}].appendChild(__dom[{}]); }}", ch, ch, tag, _h, ch);
			return Element(ch);
		}

		return Element(-1);
	}

	Element& Element::remove()
	{
		if (_h >= 0)
		{
			// Drain the C++ side of every subscription first: saucer cannot
			// enumerate its map, the registry in dom_view is the only list.
			const auto exposed = detail::takeExposed(_h);
			if (auto* v = view())
			{
				v->execute("__dom_remove({})", _h);
				for (const auto& name : exposed)
					v->unexpose(name);
			}
		}

		_h = -1;
		return *this;
	}

	Element Element::cloneFirstChild() const
	{
		if (_h < 0)
			return Element(-1);

		int h = s_next_handle++;
		if (auto* v = view())
			v->execute("__dom[{}] = __dom[{}].firstChild ? __dom[{}].firstChild.cloneNode(true) : document.createElement('span')", h, _h, _h);

		return Element(h);
	}

	// --- Navigation -----------------------------------------------------

	Element Element::query(std::string_view selector) const
	{
		return queryIn(*this, selector);
	}

	Element Element::closest(std::string_view selector) const
	{
		if (_h < 0)
			return Element(-1);

		int h = s_next_handle++;
		if (auto* v = view())
			v->execute("__dom[{}] = __dom_closest({}, {})", h, _h, selector);

		return Element(h);
	}

	// --- Factories --------------------------------------------------------

	Element create(std::string_view tag)
	{
		int h = s_next_handle++;
		if (auto* v = view())
			// Idempotent: a second pass keeps the first node.
			v->execute("if (!__dom[{}]) __dom[{}] = document.createElement({})", h, h, tag);

		return Element(h);
	}

	Element createSvg(std::string_view tag)
	{
		int h = s_next_handle++;
		if (auto* v = view())
			// SVG needs its own namespace: createElement() yields an
			// HTMLUnknownElement whose <path> never paints.
			v->execute("if (!__dom[{}]) __dom[{}] = document.createElementNS('http://www.w3.org/2000/svg', {})", h, h, tag);

		return Element(h);
	}

	Element getElementById(std::string_view id)
	{
		int h = s_next_handle++;
		if (auto* v = view())
			v->execute("__dom[{}] = document.getElementById({})", h, id);

		return Element(h);
	}

	Element querySelector(std::string_view sel)
	{
		int h = s_next_handle++;
		if (auto* v = view())
			v->execute("__dom[{}] = document.querySelector({})", h, sel);

		return Element(h);
	}

	Element queryIn(const Element& parent, std::string_view sel)
	{
		if (parent._h < 0)
			return Element(-1);

		int h = s_next_handle++;
		if (auto* v = view())
			v->execute("__dom[{}] = __dom_queryIn({}, {})", h, parent._h, sel);

		return Element(h);
	}

	Element body()
	{
		return querySelector("body");
	}

	Element main()
	{
		return querySelector("main");
	}

	Element nav()
	{
		return querySelector(".nav");
	}
}
