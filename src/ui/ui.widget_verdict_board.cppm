export module ui.widget_verdict_board;

import std;
import core.localization;
import core.types;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

// Verdict board: a summary line, a share bar and four columns of host chips
// (valid / checking / errors / exhausted). Each chip carries a hover pop-up with
// the verdict. Data comes from helper*Hosts().
//
// The board is live: the page hands it the same lists every second. Nothing is
// rebuilt for that - chips are reused by host name, their text is written only
// when it actually changed, the legend and the share bar keep their nodes and
// only update the values, and rows are moved only when the order really
// changed. A full rebuild would make the whole card flicker once a second.
export class VerdictBoard final : public BaseElement
{
public:
	struct Entry
	{
		std::string host;
		std::string note;	 // strategy or reason for the tooltip

		bool operator==(const Entry&) const = default;
	};

private:
	struct Column
	{
		ui::dom::Element root;
		ui::dom::Element count;
		ui::dom::Element chips;
		ui::dom::Element more;
	};

	// One rendered chip: its node, the pop-up node parked in <body> (so it must
	// be removed together with the chip) and the text last written into them.
	struct ChipNode
	{
		std::string		 host;
		std::string		 text;
		ui::dom::Element chip;
		ui::dom::Element desc;
	};

	ui::dom::Element				_banner;
	ui::dom::Element				_banner_text;
	ui::dom::Element				_share_card;
	ui::dom::Element				_share;
	std::array<ui::dom::Element, 4> _share_seg{};
	std::array<int, 4>				_share_pct{ -1, -1, -1, -1 };
	ui::dom::Element				_legend;
	std::array<ui::dom::Element, 4> _legend_item{};
	std::array<std::string, 4>		_legend_text{};
	ui::dom::Element				_board;
	ui::dom::Element				_placeholder;
	// "Nothing found" chip per column, created lazily and reused.
	std::array<ui::dom::Element, 4> _empty_node{};
	std::array<bool, 4>				_empty_shown{};

	std::vector<Column> _cols;
	// Empty = the live board is shown; otherwise the muted placeholder text.
	std::string			_placeholder_text;

	std::array<std::vector<Entry>, 4> _data;
	std::string						  _filter;

	// How many chips each column currently shows (grows by c_batch on "more").
	std::array<size_t, 4> _shown{};

	// Last rendered state per column, to keep the DOM writes to a minimum.
	std::array<std::vector<ChipNode>, 4>	_chips;
	std::array<std::vector<std::string>, 4> _order;
	std::array<std::string, 4>				_count_text{};
	std::array<std::string, 4>				_more_text{};
	std::array<bool, 4>						_more_visible{};

	[[nodiscard]] std::vector<const Entry*> _filtered(size_t index) const;
	void									_syncChips(size_t index);
	void									_renderSummary();

public:
	// 0 valid, 1 checking, 2 errors, 3 exhausted.
	static constexpr size_t c_columns{ 4 };
	// Chips revealed per column before the "show more" button appears.
	static constexpr size_t c_batch{ 200 };

	VerdictBoard(std::string_view name);
	~VerdictBoard() override;

	void create(std::string_view selector);

	void setData(std::array<std::vector<Entry>, 4> data);
	void setFilter(std::string filter);

	/** Sets the verdict banner text (built by the page from live counts).
	 *  `warn` switches the note to the warning tone (a VPN pause). */
	void setBanner(std::string text, bool warn = false);

	/** Swaps the board (share bar + columns) for one muted placeholder line.
	 *  An empty text brings the live board back. Idempotent: a no-op
	 * change. */
	void setPlaceholder(std::string text);
};
