module ui.widget_list_util;

import std;
import dom;

namespace ui::widget_list
{
	std::optional<int> removeHandle(std::string_view action)
	{
		constexpr std::string_view c_prefix{ "remove:" };
		if (!action.starts_with(c_prefix))
			return std::nullopt;

		const auto number = action.substr(c_prefix.size());
		int		   handle = -1;

		const auto [ptr, ec] = std::from_chars(number.data(), number.data() + number.size(), handle);
		if (ec != std::errc{} || ptr != number.data() + number.size())
			return std::nullopt;

		return handle;
	}

	std::optional<std::size_t> buttonIndex(std::span<const ui::dom::Element> buttons, int handle)
	{
		const auto it = std::ranges::find_if(buttons, [&](const auto& btn) { return btn.handle() == handle; });
		if (it == buttons.end())
			return std::nullopt;

		return static_cast<std::size_t>(std::distance(buttons.begin(), it));
	}
}	 // namespace ui::widget_list
