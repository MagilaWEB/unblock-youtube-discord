export module unblock;

import std;
import core.file_system;
import core.lock_thread;
import core.service;
import core.service_diagnostics;
import core.types;

export import unblock.app_update;
export import unblock.changelog;
export import unblock.dns_host;
export import unblock.dns_proxy;
export import unblock.domain_testing;
export import unblock.helper_state;
export import unblock.tg_proxy;
export import unblock.zapret1_engine;
export import unblock.zapret2_engine;
export import unblock.zapret_engine;

/** Engine throughput split by direction, bytes/sec. */
export struct ZapretRate
{
	float down{ 0.F };
	float up{ 0.F };
};

/** Lua-reported rating of one strategy (the ladder's w= / v= columns).
 *  weight is the decayed success score, speed the measured goodput in B/s;
 *  both are 0 until Lua has measured the strategy. */
export struct StrategyRating
{
	double weight{ 0.0 };
	double speed{ 0.0 };
};

/** One live-console line (LOG signal) from the engine or its helper. */
export struct EngineConsoleLine
{
	std::string level;	  // OK / WARNING / INFO
	std::string text;
};

/** Parses the Lua strategy-ladder payload "N=w,v;N=w,v;..." into
 *  "strategy_N" -> {weight, speed}. Free function so it is unit-testable. */
export std::map<std::string, StrategyRating> parseStrategyLadder(std::string_view payload);

/** Passive autopick round (Zapret2): pure rules over helper verdict sets.
 *  No curl here — verdicts arrive from live traffic (helper probes
 * every

 * *  LIST host through the running desync, lua marks fully-tried hosts
 *  exhausted). Header-inline so unit tests link without the engine.
 *
 *  A host with an ERR verdict is still walking this config's internal strategy
 *  ladder: Lua sends ERR on every failed strategy and EXHAUSTED only after all
 *  of them, so an error host is in progress, not terminal — the round waits
 *  until it becomes valid, exhausted or (after a fresh probe with no verdict)
 *  unjudged. */
export inline bool autoRoundSettled(
	const std::unordered_set<std::string>& expected, const std::unordered_set<std::string>& valid, const std::unordered_set<std::string>& exhausted,
	const std::unordered_set<std::string>& unjudged
)
{
	if (expected.empty())
		return false;
	for (const auto& h : expected)
		if (!valid.contains(h) && !exhausted.contains(h) && !unjudged.contains(h))
			return false;
	return true;
}

/** Share of the standard host list (the hosts of the enabled services) that
 *  may be dead before the config counts as broken. */
export constexpr size_t autoRoundDeadPercent{ 10 };

/** Confirmed effective when no more than 10% of the standard host list is
 *  dead (exhausted: every strategy in this config's plan was tried and none
 *  worked). Unjudged hosts are neither alive nor dead: the helper has no
 *  verdict for them, so they never sink a working config. ERR hosts are still
 *  walking the ladder and do not count as dead either. The share is taken
 *  over the whole list, not the judged subset — one dead host among three
 *  judged ones must not look like 33%. Empty list never wins. */
export inline bool judgeAutoRound(size_t dead, size_t expected)
{
	return expected > 0 && dead * 100 <= expected * autoRoundDeadPercent;
}

/** Fail-fast: more than 10% of the standard list is already exhausted —
 *  switch the config immediately instead of waiting for the rest of the list. */
export inline bool autoRoundDeadExceeded(size_t dead, size_t expected)
{
	return expected > 0 && dead * 100 > expected * autoRoundDeadPercent;
}

/** Early confirmation: the config holds a high share of working hosts among
 *  the judged ones — the same efficiency the status orb shows: valid / (valid
 *  + errors + exhausted) — while the judged part covers almost the whole
 *  standard list. The caller has to see this hold for a few seconds before
 *  accepting, so a burst of quick confirmations cannot outvote the untested
 *  rest. */
export constexpr size_t autoRoundWinPercent{ 92 };
export constexpr size_t autoRoundWinCoveragePercent{ 90 };

export inline bool autoRoundConfirmed(size_t valid, size_t errors, size_t exhausted, size_t expected)
{
	const size_t judged = valid + errors + exhausted;
	return expected > 0 && judged > 0 && judged * 100 >= expected * autoRoundWinCoveragePercent && valid * 100 >= judged * autoRoundWinPercent;
}

/** Hostnames the helper can verdict (mirrors helper _isValidHost). */
export inline bool isHelperHostName(std::string_view host)
{
	return std::ranges::any_of(host, [](char ch) { return std::isalpha(static_cast<unsigned char>(ch)); });
}

/** True when any strategy line toggles TCP timestamps: zapret1 `fooling=ts`
 *  or zapret2 `tcp_ts`/`tcp_ts_up`. Windows disables timestamps by
 * default,
 *  so such strategies silently degrade unless the system enables them.
 *  Header-inline so unit tests link without the engine. */
export inline bool strategyUsesTcpTimestamps(const std::vector<std::string>& strategies)
{
	for (const auto& line : strategies)
	{
		if (line.contains("tcp_ts"))
			return true;

		const auto pos = line.find("fooling=");
		if (pos == std::string::npos)
			continue;

		const auto value_begin = pos + 8;
		auto	   value_end   = line.find_first_of(" \t", value_begin);
		if (value_end == std::string::npos)
			value_end = line.size();

		const std::string_view value{ line.data() + value_begin, value_end - value_begin };

		if (std::ranges::any_of(
				value | std::views::split(','),
				[](auto token_range) { return std::string_view{ std::ranges::data(token_range), std::ranges::size(token_range) } == "ts"; }
			))
			return true;
	}

	return false;
}

export class Unblock final : public std::enable_shared_from_this<Unblock>
{
private:
	std::unique_ptr<Zapret1Engine> _zapret1_engine;
	std::unique_ptr<Zapret2Engine> _zapret2_engine;

	Service _zapret_helper{ "zapret2_helper", "SvcHost.exe" };
	Service _win_divert{ "WinDivert" };

	DnsProxy _dns_proxy;

	// Guards "we enabled TCP timestamps" across start/stop worker threads.
	std::mutex _tcp_timestamp_lock;
	bool	   _tcp_timestamps_owned{ false };

	// Self-update: version check + download orchestration.
	AppUpdater _updater;

	std::unique_ptr<DomainTesting> _domain_testing;
	std::unique_ptr<DNSHost>	   _dns_hosts;

	std::list<std::string> _section_opt_service_names{};

	// Start timestamp of the currently applied bypass (the "Работает уже"
	// metric). Set by startService(), cleared by stop/remove.
	std::optional<std::chrono::steady_clock::time_point> _zapret_started;

	TgProxy _tg_proxy;

	// Helper IPC aggregation: host verdict sets rebuilt from the snapshots
	// plus the CONFIG:/LIST: pushes to the helper process.
	HelperState _helper;

	// Report of the last failed service start, built on the start worker
	// thread and read as a copy by the UI thread.
	std::optional<DiagnosticReport> _service_report;
	// Bumped on every new report, reset to 0 by clearServiceReport(): the UI
	// opens the report window once per id change.
	u64								_service_report_id{ 0 };
	// Names of the services the current report covers, so a page shows the
	// verdict only when the failure belongs to one of its own services.
	std::vector<std::string>		_service_report_names;
	mutable CriticalSection			_service_report_lock;

	/** Enables TCP timestamps when the strategy needs ts/tcp_ts and they are
	 *  off, remembering that we changed the system. */
	void _tcpTimestampSync(Technology technology);
	/** Reverts TCP timestamps if this run enabled them. */
	void _tcpTimestampRestore();

	/** Drops the helper's VPN-pause signal (zapret.vpn_paused / zapret.vpn_name).
	 *  The helper is its only writer, so once it is gone the last value keeps
	 *  looking fresh for the whole freshness window and the engine status stays
	 *  on "VPN paused". Both stop paths call this right after stopping it. */
	void _clearVpnPauseSignal();

	/** Builds the diagnostic report from the failures of the given
	 *  just-started services (skipping the ones that are running), logs it,
	 *  writes logs/service-report.txt and stores it. Clears the report when
	 *  there is nothing to diagnose. Shared by every service start path. */
	void _buildServiceReport(std::initializer_list<Service*> services);

	/** True when the stored report was built for at least one of the given
	 *  services. The caller must hold _service_report_lock. */
	[[nodiscard]] bool _reportCoversAnyLocked(std::initializer_list<Service*> services) const;

	/** Drops the stored report (verdict, covered-service names and id). The
	 *  caller must hold _service_report_lock; this does not lock itself. */
	void _resetServiceReportLocked();

	/** Thin wrapper over _buildServiceReport() for the engine start path: the
	 *  active engine plus zapret-helper on Zapret2. */
	void _refreshServiceReport(Technology technology);

public:
	Unblock();
	~Unblock();

	bool testUrl(std::string_view str_url);

	ZapretEngine& engine(Technology technology);

	bool automaticallyStrategy(Technology technology);

	void serviceConfigFile(const std::shared_ptr<File>& config);

	void changeStrategy(Technology technology, std::string_view name_config);
	void changeDirVersionStrategy(Technology technology, std::string_view dir_version);

	void					 changeFakeKey(Technology technology, std::string_view key);
	std::vector<std::string> fakeBinKeys(Technology technology);
	std::string				 fakeBinKey(Technology technology);

	void addOptionalStrategies(std::string_view name);
	void removeOptionalStrategies(std::string_view name);
	void clearOptionalStrategies();

	/** True when at least one service is enabled (something to bypass). */
	bool hasOptionalStrategies() const { return !_section_opt_service_names.empty(); }

	void setCustomLists(
		std::vector<std::string> hosts, std::vector<std::string> ip_set, std::vector<std::string> domains_exclude, std::vector<std::string> ip_exclude
	);

	bool runTest();

	std::string						getNameStrategies(Technology technology);
	const std::vector<std::string>& getStrategies(Technology technology);

	const std::vector<std::string>& getStrategiesList(Technology technology);
	std::list<Service>				getConflictingServices();

	void					  startService(Technology technology);
	void					  stopService();
	void					  removeService();
	bool					  activeService();
	bool					  isRun(Technology technology);
	std::optional<Technology> runningTechnology();

	/** True while the zapret helper has the engines paused because a VPN
	 *  tunnel is up. The key is dropped when the helper itself is not
	 *  running, so a dead helper cannot leave a stale pause behind. */
	[[nodiscard]] bool vpnPaused();

	/** Name of the adapter the VPN pause belongs to (zapret.vpn_name), empty
	 *  when no fresh pause is reported. Shown in the status line so the user
	 *  sees which client took the engines down. */
	[[nodiscard]] std::string vpnTunnelName();

	/** True when the last failed start produced a diagnostic report. */
	[[nodiscard]] bool			   hasServiceReport() const;
	/** Copy of the last diagnostic report: the reader is another thread. */
	[[nodiscard]] DiagnosticReport lastServiceReport() const;
	/** Id of the current report: changes on every new report and resets to 0
	 *  when it is cleared. The UI opens the report window once per id. */
	[[nodiscard]] u64			   lastServiceReportId() const;
	void						   clearServiceReport();
	/** True when the current report was produced by a service with this
	 *  name. The UI shows the verdict only on the owning page. */
	[[nodiscard]] bool			   serviceReportCovers(std::string_view service_name) const;

	/** Fresh [HELPER] payload from the UI (in-memory userConfig, not the
	 *  stale on-disk file). Sent as UDP CONFIG: right after the helper is
	 *
	 * launched and on Apply while it is running. */
	void setHelperConfigMessage(std::string message) { _helper.setConfigMessage(std::move(message)); }
	void pushHelperConfig() const;

	std::vector<std::string>						 helperCheckingHosts();
	std::vector<std::string>						 helperSeenHosts();
	std::vector<std::string>						 helperUnjudgedHosts();
	std::vector<std::pair<std::string, std::string>> helperErrorHosts();
	std::vector<std::pair<std::string, std::string>> helperValidHosts();
	/** Fully-tried hosts: every strategy failed, nothing left to attempt. */
	std::vector<std::pair<std::string, std::string>> helperExhaustedHosts();

	/** Last helper pool load snapshot (zeros when the helper is silent). */
	HelperStats helperStats();

	/** Last reported throughput of the traffic passing through the applied
	 *  strategies, split by direction, bytes/sec (zeros when silent). */
	ZapretRate zapretRateBps();

	/** Uptime of the currently applied bypass: time since startService()
	 *  brought an engine up. nullopt when nothing is running. */
	[[nodiscard]] std::optional<std::chrono::seconds> zapretUptime();

	/** Probe latency in ms as measured by the helper's HTTP probe (time to
	 *  first byte). Negative when unknown/stale. */
	[[nodiscard]] double zapretPingMs();

	/** Lua strategy ladder: "strategy_N" -> {weight, speed}. Empty until the
	 *  running engine reports it. */
	[[nodiscard]] std::map<std::string, StrategyRating> zapretLadder();

	/** Live console: drains the buffered LOG lines from the engine/helper. */
	[[nodiscard]] std::vector<EngineConsoleLine> drainConsole();

	/** Bare hostnames of the current domain_test lists (what LIST: carries).
	 *  Filtered to helper-verdictable names. */
	std::vector<std::string> testHostNames();

	std::vector<std::string> listVersionStrategy(Technology technology);

	/** Own-hosts-pins subsystem. Consumers talk to it directly. */
	DNSHost& dnsHosts();

	/** DNS proxy subsystem (unblock_dns.exe). Consumers talk to it directly. */
	DnsProxy& dnsProxy() { return _dns_proxy; }

	/** Enables/disables the whole DNS feature: the unblock_dns proxy service
	 *  plus Unblock's own domain->IP pins in the system hosts file. */
	void setDnsEnabled(bool state);

	/** Starts/stops the unblock_dns proxy and refreshes the service report:
	 *  the proxy also starts outside Unblock::startService. */
	void runDnsProxy(bool state);

	/** Starts/stops the local Telegram proxy and refreshes the service report. */
	void runTgProxy(bool state);

	/** Local Telegram WS proxy subsystem. Consumers talk to it directly. */
	TgProxy& tgProxy() { return _tg_proxy; }

	void testingDomain(std::function<void(std::string_view, bool)>&& callback = [](std::string_view, bool) {}, bool base_test = true);
	void testingDomainCancel();

	/** Self-update subsystem (version check + download). Consumers talk to it directly. */
	AppUpdater& updater() { return _updater; }

	u32	 domainSuccessRate() const;
	bool validDomain() const;
};
