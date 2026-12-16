module;

#include "../core/macros.hpp"

module ui;

import std;
import core;
import core.localization;
import core.timer;
import core.utils;
import dom;
import dom.utils_saucer;
import ui.widget_input;
import ui.widget_text;

UiZapretHelper::UiZapretHelper(std::shared_ptr<Ui> ui, std::string_view root) : _ui(std::move(ui)), _root(root)
{
}

void UiZapretHelper::initialize()
{
	// Host lists (checking/seen/valid/error/exhausted/unjudged) belong to the
	// "Verdicts" board and are created elsewhere; here only the summary grid
	// and the settings remain.
	_initHelperSettings();
	_initHelperSummary();
	_initHelperLadder();
}

void UiZapretHelper::setVisible(bool visible)
{
	if (visible == _visible)
		return;

	_visible = visible;

	auto toggle = [visible](auto& widget)
	{
		if (!widget->isCreate())
			return;

		if (visible)
			widget->show();
		else
			widget->hide();
	};

	toggle(_helper_pool);
	toggle(_helper_recheck_min);
	toggle(_helper_errors_progress_min);
	toggle(_helper_errors_recheck_sec);
}

void UiZapretHelper::_initHelperSummary()
{
	// Only the grid handles are bound here; the orb carries the percentage and
	// the kv-grid carries the counts.
	_kv_queued	  = ui::dom::querySelector("#zapret_kv_queued");
	_kv_valid	  = ui::dom::querySelector("#zapret_kv_valid");
	_kv_error	  = ui::dom::querySelector("#zapret_kv_error");
	_kv_exhausted = ui::dom::querySelector("#zapret_kv_exhausted");
	_kv_unjudged  = ui::dom::querySelector("#zapret_kv_unjudged");
}

void UiZapretHelper::_initHelperLadder()
{
	_ladder->create("#zapret_ladder_body");
}

void UiZapretHelper::updateLadder()
{
	if (!_ladder->isCreate())
		return;

	// The macro argument must not carry commas (a std::map<...> type would
	// split it), so the body lives in _syncLadder().
	LIMIT_UPDATE(HelperLadder, 1.F, { _syncLadder(); })
}

void UiZapretHelper::_syncLadder()
{
	// The helper mirrors the label Lua sent, and with the weighted ladder that
	// label carries the weight of the moment the host was judged, e.g.
	// "strategy_1(w=10.00)". The Lua rating keys strategies by the bare name
	// ("strategy_1"), so they must be joined on it - otherwise every strategy
	// lands in the list twice: once with hosts and no weight, once the reverse.
	const auto bare = [](std::string_view strategy)
	{
		const auto cut = strategy.find('(');
		return std::string{ cut == std::string_view::npos ? strategy : strategy.substr(0, cut) };
	};

	// The badge is the strategy number, not the row order. "direct" is 0.
	const auto number_of = [](std::string_view name)
	{
		constexpr std::string_view prefix{ "strategy_" };
		if (name == "direct")
			return 0;
		if (!name.starts_with(prefix))
			return -1;

		int		   value{};
		const auto digits	 = name.substr(prefix.size());
		const auto [ptr, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
		return ec == std::errc{} && ptr == digits.data() + digits.size() ? value : -1;
	};

	// Coverage: confirmed hosts grouped by the bare strategy name (TCP).
	std::map<std::string, size_t> counts;
	for (const auto& entry : _ui->unblock()->helperValidHosts())
		++counts[bare(entry.second)];

	// Lua rating: the plan's decayed score and measured speed per strategy.
	const auto rating = _ui->unblock()->zapretLadder();

	// Quantize to what the row actually prints (w=0.01, v=0.1 KB/s): the raw
	// doubles drift on every tick, and an unchanged render must not touch the
	// DOM at all. Keep positive zero so a failed strategy rounding to zero
	// does not print "-0.00".
	const auto quant = [](double value, double step)
	{
		const double rounded = std::round(value / step) * step;
		return rounded == 0.0 ? 0.0 : rounded;
	};

	std::set<std::string> names;
	for (const auto& entry : counts)
		names.insert(entry.first);
	for (const auto& entry : rating)
		names.insert(entry.first);

	std::vector<Ladder::Row> rows;
	rows.reserve(names.size());
	for (const auto& name : names)
	{
		Ladder::Row row;
		row.label  = name;
		row.number = number_of(name);

		if (const auto it = counts.find(name); it != counts.end())
			row.hosts = it->second;

		if (const auto it = rating.find(name); it != rating.end())
		{
			row.has_weight = true;
			row.weight	   = quant(it->second.weight, 0.01);
			row.speed	   = quant(it->second.speed, 102.4);
		}

		rows.push_back(std::move(row));
	}

	// Best first: weight, then coverage, then the name. The name is not
	// cosmetic: without a total order std::ranges::sort may permute equal
	// weights on every tick, and the rows would visibly swap places. A row
	// without a Lua rating ranks as a fresh 0-score strategy above negative
	// (failed) ones.
	const auto sort_weight = [](const Ladder::Row& row) { return row.has_weight ? row.weight : 0.0; };
	std::ranges::sort(
		rows,
		[&sort_weight](const Ladder::Row& a, const Ladder::Row& b)
		{
			const double wa = sort_weight(a);
			const double wb = sort_weight(b);
			if (wa != wb)
				return wa > wb;
			if (a.hosts != b.hosts)
				return a.hosts > b.hosts;
			return a.label < b.label;
		}
	);

	if (rows == _last_ladder)
		return;

	_last_ladder = rows;
	_ladder->setRows(std::move(rows));
}

std::span<const UiZapretHelper::HelperSettingDef> UiZapretHelper::helperSettingDefs()
{
	// Defaults mirror HelperConfig::defaults() (src/helper/config.cppm).
	// Kept as literals: ui target does not link the helper parser.
	static const HelperSettingDef defs[]{
		{			 "pool_size",Input::Types::count,10, 1,64,	  "","str_helper_pool_label",				   "str_helper_pool_description",&UiZapretHelper::_helper_pool						 },
		{ "recheck_interval_min",
		 Input::Types::duration_min,
		 10, 5,
		 180, "min",
		 "str_helper_recheck_min_label",		 "str_helper_recheck_min_description",
		 &UiZapretHelper::_helper_recheck_min		 },
		{  "errors_progress_min",
		 Input::Types::duration_min,
		 2, 1,
		 30, "min",
		 "str_helper_errors_progress_min_label", "str_helper_errors_progress_min_description",
		 &UiZapretHelper::_helper_errors_progress_min },
		{	"errors_recheck_sec",
		 Input::Types::duration_sec,
		 15, 5,
		 300, "sec",
		 "str_helper_errors_recheck_sec_label",  "str_helper_errors_recheck_sec_description",
		 &UiZapretHelper::_helper_errors_recheck_sec },
	};

	return defs;
}

void UiZapretHelper::_initHelperSettings()
{
	auto submit = [this](JSArgs)
	{
		_applyHelperSettings();
		return false;
	};

	for (const auto& def : helperSettingDefs())
	{
		auto& widget = this->*def.widget;
		widget->create(
			_sel(" #zapret_helper_body"),
			def.type,
			JSValue{ static_cast<int>(_helperSettingU32(def.key, def.fallback)) },
			Localization::Str{ def.title, def.min_value, def.max_value },
			Localization::Str{ def.description },
			Input::Options{ def.min_value, def.max_value, std::string{ def.unit } }
		);
		widget->addEventSubmit(submit);
	}

	_helper_pool->addTutorialStep("str_tour_helper_settings_title", "str_tour_helper_settings_description", 12);

	// "Apply": the concept helper card keeps an explicit apply action next to
	// the settings (the inputs also commit on Enter).
	_helper_apply->create(_sel(" #zapret_helper_actions"), "str_helper_apply");
	_helper_apply->addEventClick(
		[this](JSArgs)
		{
			_applyHelperSettings();
			return false;
		}
	);

	_pushHelperSettings();
}

void UiZapretHelper::updateSummary()
{
	if (!_kv_valid.valid())
		return;

	// Live helper counts as kv rows (queued / valid / error / exhausted /
	// unjudged).
	LIMIT_UPDATE(HelperSummary, 1.F, {
		const auto valid	 = _ui->unblock()->helperValidHosts().size();
		const auto error	 = _ui->unblock()->helperErrorHosts().size();
		const auto exhausted = _ui->unblock()->helperExhaustedHosts().size();
		const auto unjudged	 = _ui->unblock()->helperUnjudgedHosts().size();

		const auto		  stats = _ui->unblock()->helperStats();
		const std::string kv	= utils::format("{}|{}|{}|{}|{}", stats.queued, valid, error, exhausted, unjudged);
		if (kv != _last_kv)
		{
			_last_kv = kv;

			const auto set_kv = [](ui::dom::Element& el, std::size_t value)
			{
				if (!el.valid())
					return;

				el.html("");
				el.text(std::to_string(value));
			};

			set_kv(_kv_queued, stats.queued);
			set_kv(_kv_valid, valid);
			set_kv(_kv_error, error);
			set_kv(_kv_exhausted, exhausted);
			set_kv(_kv_unjudged, unjudged);
		}
	})
}

u32 UiZapretHelper::_helperSettingU32(std::string_view key, u32 fallback) const
{
	return _ui->userConfig()->parameterSection<u32>("HELPER", std::string{ key }).value_or(fallback);
}

void UiZapretHelper::_applyHelperSettings()
{
	// Blocking DOM getters: never on the JS thread, always via background task.
	Core::get().addTask(
		[this]
		{
			for (const auto& def : helperSettingDefs())
			{
				auto&	  widget = this->*def.widget;
				const u32 value	 = widget->getValueU32(def.type, def.fallback, def.min_value, def.max_value);
				_ui->userConfig()->writeSectionParameter("HELPER", std::string{ def.key }, std::to_string(value));
			}

			_pushHelperSettings();
		}
	);
}

void UiZapretHelper::_pushHelperSettings() const
{
	std::string message{ "CONFIG:" };
	bool		first{ true };
	for (const auto& def : helperSettingDefs())
	{
		if (!first)
			message += ";";
		first = false;

		message += std::string{ def.key } + "=" + std::to_string(_helperSettingU32(def.key, def.fallback));
	}

	_ui->unblock()->setHelperConfigMessage(std::move(message));

	// Live push when the helper is already running; startService() repeats
	// the same message right after launch (bind-race retries inside).
	if (_ui->unblock()->activeService())
		_ui->unblock()->pushHelperConfig();
}
