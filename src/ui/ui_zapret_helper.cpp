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
import ui.widget_list_ul;
import ui.widget_text;

UiZapretHelper::UiZapretHelper(std::shared_ptr<Ui> ui, std::string_view root) : _ui(std::move(ui)), _root(root)
{
}

void UiZapretHelper::initialize()
{
	// Host lists (checking/seen/valid/error/exhausted/unjudged) no longer live
	// on the Zapret tab: they belong to the "Verdikty" board and are created
	// elsewhere. Here only the summary grid and the settings remain.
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

	toggle(_list_helper_checking);
	toggle(_list_helper_seen);
	toggle(_list_helper_valid);
	toggle(_list_helper_error);
	toggle(_list_helper_exhausted);
	toggle(_list_helper_unjudged);
	toggle(_helper_pool);
	toggle(_helper_recheck_min);
	toggle(_helper_errors_progress_min);
	toggle(_helper_errors_recheck_sec);
}

void UiZapretHelper::_initHelperSummary()
{
	// The numeric effectiveness line is gone: the orb carries the percentage,
	// the kv-grid carries the counts. Only the grid handles are bound here.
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
	// DOM at all.
	const auto quant = [](double value, double step) { return std::round(value / step) * step; };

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
			row.weight = quant(it->second.weight, 0.01);
			row.speed  = quant(it->second.speed, 102.4);
		}

		rows.push_back(std::move(row));
	}

	// Best first: weight, then coverage, then the name. The name is not
	// cosmetic: without a total order std::ranges::sort may permute equal
	// weights on every tick, and the rows would visibly swap places.
	std::ranges::sort(
		rows,
		[](const Ladder::Row& a, const Ladder::Row& b)
		{
			if (a.weight != b.weight)
				return a.weight > b.weight;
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

void UiZapretHelper::_initHelperChecking()
{
	_list_helper_checking->create(_sel(" #zapret_helper_lists"), Localization::Str{ "str_zapret_helper_checking_title", 0, 0 }());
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

	// "Применить": the concept helper card keeps an explicit apply action
	// next to the settings (the inputs also commit on Enter).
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

void UiZapretHelper::updateChecking()
{
	if (!_list_helper_checking->isCreate())
		return;

	// Unique among the helper lists: this one is fed by instant CHECKING/
	// DONE edges, while seen/valid/error/exhausted ride the 500ms snapshots.
	// Ui::update() ticks at ~33Hz and the in-check set rotates as workers
	// start/finish, so rebuilding the scrollable <ul> every tick made the
	// list strobe (and reset its scroll). Match the snapshot cadence: the
	// list still reads edges, but only repaints twice a second.
	LIMIT_UPDATE(HelperChecking, .5f, {
		auto hosts = _ui->unblock()->helperCheckingHosts();
		std::ranges::sort(hosts);

		// Pool load snapshot from the helper (authoritative counts): per-host
		// edges below stay truthful now that verdict snapshots no longer spam
		// O(N) datagrams per lua packet and drown them on loopback.
		const auto stats	= _ui->unblock()->helperStats();
		const bool snapshot = stats.in_check != 0 || stats.queued != 0 || stats.known != 0 || hosts.empty();
		// The macro body is a preprocessor argument: a braced initializer with
		// commas would split it, so this call keeps the utils::format form.
		const auto title	= utils::format(
			Localization::Str{ "str_zapret_helper_checking_title" }(),
			snapshot ? stats.in_check : hosts.size(),
			snapshot ? stats.queued : 0
		);

		if (title != _last_helper_checking_title)
		{
			_last_helper_checking_title = title;
			_list_helper_checking->setTitle(title);
		}

		if (hosts == _last_helper_checking)
			return;

		_last_helper_checking = hosts;

		_list_helper_checking->clear();
		for (auto& host : _last_helper_checking)
			_list_helper_checking->createLi(Localization::Str{ host });
	})
}

void UiZapretHelper::_initHelperSeen()
{
	_list_helper_seen->create(_sel(" #zapret_helper_lists"), Localization::Str{ "str_zapret_helper_seen_title", 0 }());
}

void UiZapretHelper::updateSeen()
{
	if (!_list_helper_seen->isCreate())
		return;

	auto hosts = _ui->unblock()->helperSeenHosts();
	std::ranges::sort(hosts);

	if (hosts == _last_helper_seen)
		return;

	_last_helper_seen = hosts;

	_list_helper_seen->setTitle(Localization::Str{ "str_zapret_helper_seen_title", hosts.size() }());
	_list_helper_seen->clear();
	for (auto& host : hosts)
		_list_helper_seen->createLi(Localization::Str{ host });
}

void UiZapretHelper::_initHelperValid()
{
	_list_helper_valid->create(_sel(" #zapret_helper_lists"), Localization::Str{ "str_zapret_helper_valid_title", 0 }());
}

void UiZapretHelper::updateValid()
{
	if (!_list_helper_valid->isCreate())
		return;

	auto entries = _ui->unblock()->helperValidHosts();
	std::ranges::sort(entries);

	if (entries == _last_helper_valid)
		return;

	_last_helper_valid = entries;

	_list_helper_valid->setTitle(Localization::Str{ "str_zapret_helper_valid_title", entries.size() }());
	_list_helper_valid->clear();
	for (auto& [host, strategy] : entries)
		_list_helper_valid->createLiSuccess(Localization::Str{ "str_zapret_helper_valid_item", host, strategy }(), true);
}

void UiZapretHelper::_initHelperError()
{
	_list_helper_error->create(_sel(" #zapret_helper_lists"), Localization::Str{ "str_zapret_helper_error_title", 0 }());
}

void UiZapretHelper::updateError()
{
	if (!_list_helper_error->isCreate())
		return;

	auto entries = _ui->unblock()->helperErrorHosts();
	std::ranges::sort(entries);

	if (entries == _last_helper_error)
		return;

	_last_helper_error = entries;

	_list_helper_error->setTitle(Localization::Str{ "str_zapret_helper_error_title", entries.size() }());
	_list_helper_error->clear();
	for (auto& [host, strategy] : entries)
		_list_helper_error->createLiSuccess(Localization::Str{ "str_zapret_helper_error_item", host, strategy }());
}

void UiZapretHelper::_initHelperExhausted()
{
	_list_helper_exhausted->create(_sel(" #zapret_helper_lists"), Localization::Str{ "str_zapret_helper_exhausted_title", 0 }());
}

void UiZapretHelper::updateExhausted()
{
	if (!_list_helper_exhausted->isCreate())
		return;

	auto entries = _ui->unblock()->helperExhaustedHosts();
	std::ranges::sort(entries);

	if (entries == _last_helper_exhausted)
		return;

	_last_helper_exhausted = entries;

	_list_helper_exhausted->setTitle(Localization::Str{ "str_zapret_helper_exhausted_title", entries.size() }());
	_list_helper_exhausted->clear();
	for (auto& [host, strategy] : entries)
		_list_helper_exhausted->createLiSuccess(Localization::Str{ "str_zapret_helper_exhausted_item", host, strategy }());
}

void UiZapretHelper::_initHelperUnjudged()
{
	_list_helper_unjudged->create(_sel(" #zapret_helper_lists"), Localization::Str{ "str_zapret_helper_unjudged_title", 0 }());
}

void UiZapretHelper::updateUnjudged()
{
	if (!_list_helper_unjudged->isCreate())
		return;

	auto hosts = _ui->unblock()->helperUnjudgedHosts();
	std::ranges::sort(hosts);

	if (hosts == _last_helper_unjudged)
		return;

	_last_helper_unjudged = hosts;

	_list_helper_unjudged->setTitle(Localization::Str{ "str_zapret_helper_unjudged_title", hosts.size() }());
	_list_helper_unjudged->clear();
	for (auto& host : hosts)
		_list_helper_unjudged->createLi(Localization::Str{ host });
}

void UiZapretHelper::updateSummary()
{
	if (!_kv_valid.valid())
		return;

	// Live helper counts as kv rows (queued / valid / error / exhausted /
	// unjudged). The numeric effectiveness sentence is gone — the orb shows the
	// percentage.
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
