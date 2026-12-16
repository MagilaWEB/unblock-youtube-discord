module unblock.auto_strategy_runner;

import std;
import core.input_console;
import core.localization;
import core.utils;

AutoStrategyRunner::AutoStrategyRunner(Unblock& unblock) : _unblock(unblock)
{
}

void AutoStrategyRunner::run(Technology technology, std::string_view start_version, const Callbacks& callbacks)
{
	_current_version = std::string{ start_version };

	InputConsole::textOk(Localization::Str{ "str_beginning_auto_selection" }());

	// A VPN tunnel pauses the engines (the helper stops them for as long as it
	// is up): raising or cycling strategies now is pointless, the services
	// would just be swept back down.
	auto finishVpnPaused = [&]
	{
		// Name the tunnel when the helper reported one: otherwise the warning
		// cannot tell which client stopped the auto-pick.
		const auto vpn_name = _unblock.vpnTunnelName();

		InputConsole::textWarning(
			vpn_name.empty() ? Localization::Str{ "str_auto_strategy_vpn_paused" }()
							 : Localization::Str{ "str_auto_strategy_vpn_paused_name", vpn_name }()
		);

		AutoStrategyResult result{};
		result.cancelled = true;

		if (callbacks.finished)
			callbacks.finished(result);
	};

	if (_unblock.vpnPaused())
	{
		finishVpnPaused();
		return;
	}

	// The passive round judges the standard host list of the enabled services.
	// With no service checked there is nothing to judge: cycling configs would
	// just burn through them without a single verdict.
	if (technology == Technology::Zapret2 && _unblock.testHostNames().empty())
	{
		InputConsole::textWarning(Localization::Str{ "str_auto_strategy_no_hosts" }());

		AutoStrategyResult result{};
		result.cancelled = true;

		if (callbacks.finished)
			callbacks.finished(result);

		return;
	}

	while (_tryNext(technology, callbacks))
	{
		if (callbacks.cancelled && callbacks.cancelled())
			break;

		// The tunnel may have come up mid-search: stop cycling at once.
		if (_unblock.vpnPaused())
		{
			finishVpnPaused();
			return;
		}

		_unblock.startService(technology);

		// A service that failed to start is not a bad configuration. Without
		// this check the round sees a dead engine, returns "config lost" and
		// cycles through every config while nothing runs at all — the "17
		// attempts, still nothing works" reports. Stop and let the service
		// report explain the failure.
		if (!_unblock.isRun(technology))
		{
			InputConsole::textError(Localization::Str{ "str_auto_strategy_service_failed" }());

			AutoStrategyResult result{};
			result.cancelled = true;

			if (callbacks.finished)
				callbacks.finished(result);

			return;
		}

		const std::string strategy_name = _unblock.getNameStrategies(technology);

		if (callbacks.progress)
			callbacks.progress();

		if (technology == Technology::Zapret2 ? _runPassiveRound(technology, callbacks) : _runTestingRound(callbacks))
		{
			AutoStrategyResult result{};
			result.won		= true;
			result.strategy = strategy_name;
			result.version	= _current_version;
			result.fake_key = technology == Technology::Zapret1 ? _unblock.fakeBinKey(technology) : std::string{};

			if (callbacks.finished)
				callbacks.finished(result);

			return;
		}
	}

	AutoStrategyResult result{};
	result.cancelled = callbacks.cancelled && callbacks.cancelled();

	if (result.cancelled)
		_unblock.stopService();

	if (callbacks.finished)
		callbacks.finished(result);
}

bool AutoStrategyRunner::_tryNext(Technology technology, const Callbacks& callbacks)
{
	if (_unblock.automaticallyStrategy(technology))
	{
		if (callbacks.iteration)
			callbacks.iteration(_current_version, false);

		return true;
	}

	auto strategy_dirs = _unblock.listVersionStrategy(technology);
	if (strategy_dirs.empty())
		return false;

	const auto it	   = std::ranges::find(strategy_dirs, _current_version);
	const auto it_next = it + 1;

	if (it != strategy_dirs.end() && it_next != strategy_dirs.end())
	{
		_current_version = *it_next;
		_unblock.changeDirVersionStrategy(technology, _current_version);

		if (callbacks.iteration)
			callbacks.iteration(_current_version, true);

		return true;
	}

	// Wrapped around: reset to the first version and stop the search.
	_current_version = strategy_dirs.front();
	_unblock.changeDirVersionStrategy(technology, _current_version);

	if (callbacks.iteration)
		callbacks.iteration(_current_version, true);

	return false;
}

bool AutoStrategyRunner::_runPassiveRound(Technology technology, const Callbacks& callbacks)
{
	auto								  expected_hosts = _unblock.testHostNames();
	const std::unordered_set<std::string> expected(expected_hosts.begin(), expected_hosts.end());
	const size_t						  expected_count = expected.size();

	// Drop stale datagrams from previous rounds.
	_unblock.helperCheckingHosts();
	_unblock.helperSeenHosts();
	_unblock.helperUnjudgedHosts();
	_unblock.helperValidHosts();
	_unblock.helperErrorHosts();
	_unblock.helperExhaustedHosts();

	// Passive round: no curl testing here at all. The helper probes every LIST
	// host through the running desync, lua marks fully-tried hosts exhausted.
	// Verdict rule: the config is good while no more than 10% of the standard
	// host list is exhausted (every strategy in the config's plan failed).
	// ERR from Lua is a per-strategy failure: the host is still walking the
	// ladder inside this config, so error hosts are in progress and neither
	// fail the config nor let the round settle. Unjudged hosts are neither dead
	// nor alive. Fail fast once more than 10% is exhausted, wait until every
	// expected host is terminal (valid/exhausted/unjudged) otherwise. A config
	// whose efficiency (valid among judged) stays at least 92% over at least
	// 90% of the list for 5 seconds is confirmed early, without waiting for the
	// last stragglers.
	bool   settled = expected.empty();
	size_t valid_count{ 0 };
	size_t exhausted_count{ 0 };
	size_t error_count{ 0 };

	// Early confirmation: the config already works for almost everyone and
	// keeps that efficiency for a few seconds — accept it without waiting for
	// the last hosts in check or a transient error to resolve.
	constexpr auto										 c_early_win_hold = std::chrono::seconds(5);
	std::optional<std::chrono::steady_clock::time_point> win_since;

	while (!settled)
	{
		if (callbacks.cancelled && callbacks.cancelled())
			return false;

		if (!_unblock.isRun(technology))
			return false;

		std::unordered_set<std::string> valid_set;
		for (auto& [host, _] : _unblock.helperValidHosts())
			if (expected.contains(host))
				valid_set.insert(host);

		std::unordered_set<std::string> exhausted_set;
		for (auto& [host, _] : _unblock.helperExhaustedHosts())
			if (expected.contains(host))
				exhausted_set.insert(host);

		std::unordered_set<std::string> unjudged_set;
		for (auto& host : _unblock.helperUnjudgedHosts())
			if (expected.contains(host))
				unjudged_set.insert(host);

		std::unordered_set<std::string> error_set;
		for (auto& [host, _] : _unblock.helperErrorHosts())
			if (expected.contains(host))
				error_set.insert(host);

		// Unjudged hosts are not dead: the helper has no verdict for them, so
		// they count neither as a failure nor against confirmation. ERR hosts
		// are also in progress — Lua has only rejected one strategy of this
		// config's ladder for them. Only exhausted hosts (every strategy tried)
		// are dead, and the share is measured over the standard host list, not
		// the judged subset.
		valid_count		= valid_set.size();
		exhausted_count = exhausted_set.size();
		error_count		= error_set.size();

		// Early confirmation: high efficiency across enough of the tested list,
		// held for a few seconds. The hold resets as soon as the efficiency or
		// coverage drops, so a single burst of fast confirmations cannot accept
		// a config on too little data.
		const auto now = std::chrono::steady_clock::now();
		if (autoRoundConfirmed(valid_count, error_count, exhausted_count, expected_count))
		{
			if (!win_since)
				win_since = now;
			else if (now - *win_since >= c_early_win_hold)
				return true;
		}
		else
		{
			win_since.reset();
		}

		// Fail-fast: more than 10% of the standard list is already exhausted —
		// switch the config now instead of waiting for the whole list.
		if (autoRoundDeadExceeded(exhausted_count, expected_count))
			return false;

		if (!(settled = autoRoundSettled(expected, valid_set, exhausted_set, unjudged_set)))
			std::this_thread::sleep_for(std::chrono::milliseconds(500));
	}

	if (callbacks.cancelled && callbacks.cancelled())
		return false;

	if (!_unblock.isRun(technology))
		return false;

	return judgeAutoRound(exhausted_count, expected_count);
}

bool AutoStrategyRunner::_runTestingRound(const Callbacks& callbacks)
{
	_unblock.testingDomain();

	if (callbacks.cancelled && callbacks.cancelled())
		return false;

	return _unblock.validDomain();
}
