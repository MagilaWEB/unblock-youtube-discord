module;

#include "ui_macros.hpp"

export module ui;

import std;
import core.file_system;
import core.localization;
import core.ptr;
import core.service;
import core.types;
import dom;
import dom.utils_saucer;
import ext.saucer;
import engine.api;
import ui.widget_background_tasks;
import ui.widget_button;
import ui.widget_check_box;
import ui.widget_dns_servers;
import ui.widget_editable_list;
import ui.widget_input;
import ui.widget_list_ul;
import ui.widget_ladder;
import ui.widget_orb;
import ui.widget_progress;
import ui.widget_secondary_window;
import ui.widget_select_list;
import ui.widget_spark;
import ui.widget_status;
import ui.widget_status_pills;
import ui.widget_toggle;
import ui.widget_text;
import ui.widget_verdict_board;
import unblock;
import unblock.auto_strategy_runner;
import unblock.dns_proxy;
import unblock.tg_proxy;
import unblock.zapret_engine;

export import core.utils;
export import unblock;

export import engine.api;
export import ui.widget_background_tasks;
export import ui.widget_base_element;
export import ui.widget_button;
export import ui.widget_check_box;
export import ui.widget_dns_servers;
export import ui.widget_editable_list;
export import ui.widget_input;
export import ui.widget_list_ul;
export import ui.widget_ladder;
export import ui.widget_orb;
export import ui.widget_secondary_window;
export import ui.widget_select_list;
export import ui.widget_spark;
export import ui.widget_status;
export import ui.widget_status_pills;
export import ui.widget_toggle;
export import ui.widget_progress;
export import ui.widget_text;
export import ui.widget_verdict_board;

// The page components below hold a shared_ptr<Ui> and are the only consumers
// of Ui's private state. They live in this module (Ui's module): a class
// cannot be forward-declared across a module boundary, so the other unit's
// declaration would be a different entity — and importing them back into
// `ui` would close an import cycle CMake rejects.
export class Ui;

/** Thread-safe snapshot of a service start/stop in flight: written by the
 *  Service progress callback (worker thread), read by the page controllers on
 *  the UI thread. `seq` bumps on every report so a reader can detect a change
 *  without a DOM round trip. */
export struct ServiceProgressState
{
	std::mutex			   mutex;
	bool				   running{ false };
	bool				   finished{ false };
	bool				   error{ false };
	ServiceProgress::Stage stage{ ServiceProgress::Stage::Open };
	u32					   win32_error{ 0 };
	u32					   win32_exit_code{ 0 };
	u32					   specific_exit_code{ 0 };
	u64					   lived_ms{ 0 };
	u64					   seq{ 0 };
};

/** Binds a Service's start/stop progress to a shared snapshot and marks the
 *  call complete when the worker returns. `reset()` before an operation,
 *  `complete()` right after the blocking service call, `bind()` once per
 *  service up front. */
export struct ServiceProgressRunner
{
	std::shared_ptr<ServiceProgressState> state{ std::make_shared<ServiceProgressState>() };

	void bind(Service& service)
	{
		auto op = state;
		service.setProgressCallback(
			[op](const ServiceProgress& progress)
			{
				std::lock_guard lock{ op->mutex };
				op->stage			   = progress.stage;
				op->error			   = progress.error;
				op->win32_error		   = progress.win32_error;
				op->win32_exit_code	   = progress.win32_exit_code;
				op->specific_exit_code = progress.specific_exit_code;
				op->lived_ms		   = progress.lived_ms;
				op->finished		   = progress.error || progress.stage == ServiceProgress::Stage::Done;
				if (op->finished)
					op->running = false;
				++op->seq;
			}
		);
	}

	void reset()
	{
		std::lock_guard lock{ state->mutex };
		state->running	= true;
		state->finished = false;
		state->error	= false;
		state->seq		= 0;
	}

	/** Worker-thread completion net: a service call that reported nothing
	 *  (already running / already stopped) must still end the card progress. */
	void complete()
	{
		std::lock_guard lock{ state->mutex };
		if (!state->error)
			state->stage = ServiceProgress::Stage::Done;
		state->finished = true;
		state->running	= false;
		++state->seq;
	}
};

/** Maps a raw service stage onto a card stage index (start: 0..2, stop: 0..1,
 *  restart: 0..1). Returns the stage count for Done/unknown so the caller can
 *  treat it as "past the last stage". */
export enum class ProgressOp : u8
{
	Start,
	Stop,
	Restart
};

export inline size_t progressStageCount(ProgressOp op)
{
	return op == ProgressOp::Start ? 3 : 2;
}

export inline size_t progressStageIndex(ServiceProgress::Stage stage, ProgressOp op)
{
	if (op == ProgressOp::Stop)
	{
		if (stage == ServiceProgress::Stage::Stop)
			return 0;
		if (stage == ServiceProgress::Stage::Done)
			return 2;	 // past the last stage
		return 1;		 // waiting for the stop to finish (or any unexpected stage)
	}

	if (op == ProgressOp::Restart)
	{
		switch (stage)
		{
		case ServiceProgress::Stage::Open:
		case ServiceProgress::Stage::Create:
		case ServiceProgress::Stage::Stop:
		case ServiceProgress::Stage::WaitStopped:
			return 0;
		case ServiceProgress::Stage::Start:
		case ServiceProgress::Stage::WaitRunning:
			return 1;
		case ServiceProgress::Stage::Done:
			return 2;	 // past the last stage
		default:
			// An unexpected stage must not read as "everything is done": hold
			// the last rung instead.
			return 1;
		}
	}

	// Start. A restart-driven stop (the engine was already running) legitimately
	// reports Stop/WaitStopped here; it belongs to the first rung ("checking the
	// service"), not past the last one - otherwise the panel flashed all three
	// checkmarks before the engine even started.
	switch (stage)
	{
	case ServiceProgress::Stage::Open:
	case ServiceProgress::Stage::Create:
	case ServiceProgress::Stage::Stop:
	case ServiceProgress::Stage::WaitStopped:
		return 0;
	case ServiceProgress::Stage::Start:
		return 1;
	case ServiceProgress::Stage::WaitRunning:
		return 2;
	case ServiceProgress::Stage::Done:
		return 3;	 // past the last stage
	default:
		return 2;	 // waiting for readiness stays the last rung
	}
}

export class UiUnblock
{
	std::shared_ptr<Ui> _ui;

	CHECK_BOX(_show_console);
	CHECK_BOX(_testing_domains_startup);
	CHECK_BOX(_keep_physical_size);

	BUTTON(_stop_service_all);

	// Stop-all progress lives in the maintenance card instead of a modal wait.
	Ptr<ProgressPanel> _progress_maintenance{ "_progress_maintenance" };
	std::atomic<u32>   _maintenance_stage{ std::numeric_limits<u32>::max() };
	std::atomic<bool>  _maintenance_active{ false };
	u32				   _maintenance_seen{ std::numeric_limits<u32>::max() };

	// The verdict board lives on the Zapret tab (UiZapretPage): its card is part
	// of that article. Only the report button belongs to this page.
	BUTTON(_verdict_report);

public:
	explicit UiUnblock(std::shared_ptr<Ui> ui);

	void initialize();

	const Ptr<CheckBox>& getTestingDomainsStartup() const { return _testing_domains_startup; }
	void				 stopAllServices() const;

	/** Advances the stop-all progress in the maintenance card. Cheap, called
	 *  from Ui::update next to the verdicts. */
	void updateProgress();

private:
	void _showConsole();
	void _testDomainsStartup();
	void _keepPhysicalSize();
	void _stopService();
	void _syncVerdicts();
};

export class UiDnsProxy
{
private:
	std::shared_ptr<Ui> _ui;
	DnsProxy&			_dns_proxy;

	// Header toggle (the concept moves the enable switch out of the card) and
	// the state card's progress / counters. The running state lives in the
	// header pill; a live service-report issue shows in the progress panel's
	// error row (0 = none, 1 = operation error, 2 = service-report issue).
	BUTTON(_dns_toggle);
	Ptr<DnsServers> _upstreams{ "_dns_upstreams" };
	BUTTON(_test_button);
	BUTTON(_reset_dns);

	ui::dom::Element _bootstrap_field;
	ui::dom::Element _timeout_field;
	ui::dom::Element _test_field;

	ui::dom::Element _pill;
	ui::dom::Element _pill_text;
	ui::dom::Element _kv_q;
	ui::dom::Element _kv_cache;
	ui::dom::Element _kv_err;

	SECONDARY_WINDOW(_window_test_result);
	SECONDARY_WINDOW(_window_enable_dns_proxy);

	// In-card start/stop progress.
	Ptr<ProgressPanel>	  _progress_dns{ "_progress_dns" };
	ServiceProgressRunner _dns_runner;
	bool				  _dns_progress_active{ false };
	ProgressOp			  _dns_progress_op{ ProgressOp::Start };
	u64					  _dns_progress_seq{ 0 };

	// Which variant of the state is live (issue / vpn pause / running /
	// stopped): logged on change so the log narrates what the page reflects.
	int				 _last_variant{ -1 };
	int				 _dns_error_row{ 0 };
	// True while a start/stop task is in flight: the toggle keeps the
	// optimistic value until the live service state catches up.
	std::atomic_bool _apply_pending{ false };

public:
	UiDnsProxy(std::shared_ptr<Ui> ui, DnsProxy& dns_proxy);

	void initialize();
	void updateInfoWindow();

	/** Persists DNS/enable, syncs the toggle and applies the whole DNS
	 *  feature (proxy service + own hosts pins) in a background task. */
	void setEnabled(bool state);

private:
	void _collectUpstreams();
	void _applyUpstreams();
	void _refreshStatus();
	void _applyState(bool state);

	void _initProgress();
	void _dnsProgressBegin(ProgressOp op);
	void _updateProgress();
};

export class UiProxyTg
{
private:
	std::shared_ptr<Ui> _ui;
	TgProxy&			_tg_proxy;

	BUTTON(_proxy_tg_toggle);
	BUTTON(_proxy_link_tg);
	BUTTON(_proxy_link_tg_copy);

	INPUT(_proxy_tg_host);
	INPUT(_proxy_tg_port);
	INPUT(_proxy_tg_dc_ip_1);
	INPUT(_proxy_tg_dc_ip_2);
	INPUT(_proxy_tg_dc_ip_3);
	INPUT(_proxy_tg_dc_ip_4);
	BUTTON(_proxy_tg_apply);
	BUTTON(_reset_tg);

	// Running state: the card-head pill carries it, the toggle says what a
	// click does. A live service-report issue shows in the progress panel's
	// error row (0 = none, 1 = operation error, 2 = service-report issue).
	ui::dom::Element _tg_link;	  // readonly link field (#tg-link)
	ui::dom::Element _pill;		  // state pill in the card head
	ui::dom::Element _pill_text;
	bool			 _pill_initialized{ false };
	bool			 _last_running{ false };
	u64				 _last_report_id{ 0 };
	int				 _tg_error_row{ 0 };

	// In-card start/stop/restart progress.
	Ptr<ProgressPanel>	  _progress_tg{ "_progress_tg" };
	ServiceProgressRunner _tg_runner;
	bool				  _tg_progress_active{ false };
	ProgressOp			  _tg_progress_op{ ProgressOp::Start };
	u64					  _tg_progress_seq{ 0 };

public:
	UiProxyTg(std::shared_ptr<Ui> ui, TgProxy& tg_proxy);

	void initialize();

	// Refreshes the status line and the toggle button on state change. Cheap:
	// touches the DOM only on change, called from Ui::update.
	void updateStatus();

private:
	void		_initProgress();
	void		_tgProgressBegin(ProgressOp op);
	void		_updateProgress();
	void		_enableProxyTg();
	void		_enableProxyLinkTg();
	void		_proxySettings();
	void		_saveProxySettings();
	void		_applyProxySettings();
	std::string _settingValue(std::string_view key, std::string_view default_value);
};

export class UiZapretHelper
{
	std::shared_ptr<Ui> _ui;
	std::string			_root;

	// Strategy ladder: strategy x confirmed hosts (helperValidHosts) plus the
	// Lua rating (weight/speed).
	Ptr<Ladder>				 _ladder{ "ladder" };
	std::vector<Ladder::Row> _last_ladder;

	// Helper stat grid (.kv-grid): queued / valid / error / exhausted / unjudged.
	ui::dom::Element _kv_queued;
	ui::dom::Element _kv_valid;
	ui::dom::Element _kv_error;
	ui::dom::Element _kv_exhausted;
	ui::dom::Element _kv_unjudged;
	std::string		 _last_kv;

	// Helper runtime settings ([HELPER] section). The on-disk file is stale
	// while unblock runs, so Apply writes userConfig (memory) + pushes UDP
	// CONFIG: to the running helper + stores the message in Unblock for the
	// next startService() push.
	INPUT(_helper_pool);
	INPUT(_helper_recheck_min);
	INPUT(_helper_errors_progress_min);
	INPUT(_helper_errors_recheck_sec);

	// "Apply" for the helper settings (kept in the concept helper card).
	BUTTON(_helper_apply);

	bool _visible{ true };

	struct HelperSettingDef
	{
		std::string_view key;
		Input::Types	 type;
		u32				 fallback;
		u32				 min_value;
		u32				 max_value;
		std::string_view unit;
		std::string_view title;
		std::string_view description;
		Ptr<Input> UiZapretHelper::* widget;
	};

	static std::span<const HelperSettingDef> helperSettingDefs();

public:
	UiZapretHelper(std::shared_ptr<Ui> ui, std::string_view root);

	void initialize();

	// Shows/hides the whole helper block (only meaningful on Zapret2).
	// Cheap: touches the DOM only on change.
	void setVisible(bool visible);

	void updateSummary();
	void updateLadder();

private:
	std::string _sel(std::string_view tail) const { return _root + std::string{ tail }; }

	void _initHelperSummary();
	void _initHelperLadder();
	void _syncLadder();

	void _initHelperSettings();
	void _applyHelperSettings();
	u32	 _helperSettingU32(std::string_view key, u32 fallback) const;
	void _pushHelperSettings() const;
};

// Single bypass page with an engine selector (Zapret2 / classic Zapret1).
// All control logic is shared; engine-specific blocks (helper settings and
// lists, fake profile selector) are shown/hidden on engine switch, and the
// version/config selectors are repopulated from the active engine.
export class UiZapretPage
{
	std::shared_ptr<Ui> _ui;
	Technology			_technology{ Technology::Zapret2 };

	std::shared_ptr<File> _file_service_list;

	SELECT_LIST(_select_engine);
	SELECT_LIST(_select_version_strategy);
	SELECT_LIST(_select_config);
	// Fake profile selector (Zapret1 only).
	SELECT_LIST(_select_fake_bin);
	std::map<std::string, std::shared_ptr<Toggle>> _list_enable_services;

	// Shared custom lists: hosts, ip-set and exclusions
	EDITABLE_LIST(_list_custom_hosts);
	EDITABLE_LIST(_list_custom_ip_set);
	EDITABLE_LIST(_list_custom_domains_exclude);
	EDITABLE_LIST(_list_custom_ip_exclude);

	struct CustomListDef
	{
		std::string_view  config_key;
		std::string_view  title;
		std::string_view  description;
		std::string_view  placeholder;
		std::string_view  note;
		bool			  (*validate)(std::string_view);
		Ptr<EditableList> UiZapretPage::* widget;
	};

	static std::span<const CustomListDef> customListDefs();

	BUTTON(_start_button);
	BUTTON(_run_auto_config_zapret);
	BUTTON(_stop_zapret);

	// Windows for strategy/config selection
	SECONDARY_WINDOW(_window_continue_select_strategy);

	SECONDARY_WINDOW(_window_configuration_selection_error);
	SECONDARY_WINDOW(_window_no_bypass_targets);

	// Warns when the other technology is running and this one is started.
	SECONDARY_WINDOW(_window_warning_technology_busy);

	// In-card start/stop progress for the active engine's service.
	Ptr<ProgressPanel>	  _progress_engine{ "_progress_engine" };
	ServiceProgressRunner _engine_runner;
	bool				  _engine_progress_active{ false };
	ProgressOp			  _engine_progress_op{ ProgressOp::Start };
	bool				  _last_engine_busy{ false };
	u64					  _engine_progress_seq{ 0 };

	// Engine throughput history (chart box + legend).
	Ptr<Spark> _spark{ "_zapret_spark" };

	// Live console (engine + helper LOG feed) and its clear button.
	ui::dom::Element _log_body;
	BUTTON(_clear_log);
	std::deque<ui::dom::Element> _log_nodes;

	// Hero effectiveness orb (same widget as the verdicts tab).
	Ptr<Orb> _orb{ "_zapret_orb" };

	// Autopick card (two live stages + verdict), driven by AutoStrategyRunner.
	BUTTON(_cancel_auto_config);
	std::atomic_bool				_pick_active{ false };
	std::mutex						_config_sync_mutex;
	std::string						_config_sync_pending;
	std::vector<std::string>		_config_options_pending;
	bool							_config_sync_queued{ false };
	size_t							_pick_expected_count{ 0 };
	// Hosts the running pick judges: the card's counters are filtered to this
	// set so they agree with "Expected hosts" instead of counting hosts the
	// helper has seen from live traffic outside the enabled services.
	std::unordered_set<std::string> _pick_expected_hosts;

	// Direct handles for the mock's autopick card and hero metrics: the
	// markup is static in main.html, only the values are written from here.
	ui::dom::Element _pick_status;
	ui::dom::Element _ap_step1;
	ui::dom::Element _ap_step2;
	ui::dom::Element _ap_config;
	ui::dom::Element _ap_counters;
	ui::dom::Element _ap_fill;
	ui::dom::Element _ap_verdict;
	ui::dom::Element _ap_expected;
	ui::dom::Element _svc_count;

	ui::dom::Element _metric_uptime;
	ui::dom::Element _metric_hosts_valid;
	ui::dom::Element _metric_hosts_total;
	ui::dom::Element _metric_engine;
	ui::dom::Element _fact_config;
	ui::dom::Element _fact_version;
	ui::dom::Element _fact_best;

	// Simple-mode hero status rows (s-only).
	ui::dom::Element _s_engine;
	ui::dom::Element _s_engine_t;
	ui::dom::Element _s_engine_d;
	ui::dom::Element _s_helper;
	ui::dom::Element _s_helper_t;
	ui::dom::Element _s_helper_d;
	ui::dom::Element _s_dns;
	ui::dom::Element _s_dns_t;
	ui::dom::Element _s_dns_d;
	BUTTON(_reveal_button);

	// "Service and driver" card (diagnostics) values.
	ui::dom::Element _svc_info_service;
	ui::dom::Element _svc_info_binary;
	ui::dom::Element _svc_info_driver;
	ui::dom::Element _svc_info_report;
	std::string		 _last_svc_info;
	std::string		 _last_binary_info;
	std::string		 _last_driver_info;
	std::string		 _last_report_info;

	std::string _last_uptime;
	std::string _last_hosts;
	std::string _last_engine;
	std::string _last_fact_config;
	std::string _last_fact_version;
	std::string _last_fact_best;
	std::string _last_svc_count;
	std::string _last_ap_config;

	// Simple-mode hero rows: last rendered title/desc, written only on change.
	std::string _last_s_engine_t;
	std::string _last_s_engine_d;
	std::string _last_s_helper_t;
	std::string _last_s_helper_d;
	std::string _last_s_dns_t;
	std::string _last_s_dns_d;

	// Verdict board: lives on this tab, fed from the helper's host lists.
	Ptr<VerdictBoard>													  _verdict_board{ "_verdict_board" };
	ui::dom::Element													  _verdict_filter;
	std::array<std::vector<VerdictBoard::Entry>, VerdictBoard::c_columns> _last_verdicts;
	// Last rendered verdict mode: 0 live, 1 stopped, 2 VPN pause; -1 = never.
	int																	  _last_mode{ -1 };

	// Masonry: the two columns and the cards in their DOM order. Height packing
	// mirrors the mock's packMasonry().
	ui::dom::Element					  _mcol_a;
	ui::dom::Element					  _mcol_b;
	std::array<ui::dom::Element, 7>		  _masonry_cards;
	std::atomic_bool					  _masonry_dirty{ true };
	std::atomic_bool					  _masonry_packing{ false };
	std::chrono::steady_clock::time_point _masonry_last{};

	std::array<int, 7>	  _masonry_applied{ -1, -1, -1, -1, -1, -1, -1 };
	std::array<double, 7> _masonry_heights{};
	std::atomic_bool	  _masonry_settled{ false };

	std::atomic_bool _automatically_strategy_cancel{ false };
	std::atomic_bool _domain_testing_cancel{ false };

	// Testing
	BUTTON(_start_testing_zapret);
	SECONDARY_WINDOW(_window_wait_testing);
	SECONDARY_WINDOW(_window_info_testing);
	UL_LIST(_list_host);
	UL_LIST(_list_host_info);

	// Last known states, to touch the DOM only on change (Ui::update ticks).
	// Atomic: _buttonUpdate runs both from the UI tick and from the task
	// bodies' finish paths, so the flag is written from a worker thread too.
	std::atomic_bool _last_running{ false };

public:
	explicit UiZapretPage(std::shared_ptr<Ui> ui);

	Technology technology() const { return _technology; }

	void initialize();

	// Refreshes the start button and the status line on state change.
	// Cheap: touches the DOM only on change, called from Ui::update.
	void updateState();

	// Pulls the service checkboxes from the shared state. Cheap: touches
	// the DOM only on change, called from Ui::update.
	void updateServices();

	/** Asks for a masonry re-pack on the next tick (resize, tab activation,
	 *  mode switch). */
	void requestMasonryPack();

	/** Re-reads the expected-host count from the current domain_test set (the
	 *  service set changed or the tab was shown). */
	void refreshExpectedHosts();

	/** Refreshes the verdict board (this tab's card). Cheap: touches the DOM
	 *  only on change, called from Ui::update. */
	void updateVerdicts();

private:
	// Per-technology userConfig section for version/config/fake_bin.
	std::string_view _rememberSection() const
	{
		return _technology == Technology::Zapret1 ? "REMEMBER_CONFIGURATION_ZAPRET1" : "REMEMBER_CONFIGURATION";
	}
	// Display name of a technology for messages.
	static std::string _technologyName(Technology technology);

	void _selectEngine();
	void _applyTechnology(Technology technology);

	/** Switches the page to another engine, warning first when the other
	 *  engine is currently running (two engines cannot run at once). */
	void _requestTechnologySwitch(Technology technology);

	void _listEnableServices();
	void _listEnableServicesUpdate();

	// Resolves the wanted checkbox state (userConfig, then config defaults)
	// and applies it with an Unblock sync. With force=false it is a no-op
	// when the widget already shows the wanted state.
	void _applyServiceState(const std::string& name, const std::shared_ptr<Toggle>& check_box, bool force);

	void _initCustomLists();
	void _saveCustomLists();

	// Verdict board: create the card content and feed it per tick.
	void _initVerdicts();
	void _syncVerdicts();

	void _selectStrategyVersion();
	void _selectStrategyVersionUpdate();

	void _selectConfig();
	void _selectConfigUpdate();
	void _syncConfigSelection(std::string_view active_config, const std::vector<std::string>& strategies_list);
	void _queueConfigSelection(std::string_view active_config);
	bool _applyQueuedConfigSelection();

	// Fake profile selector (Zapret1 only).
	void _initFakeKey();
	void _selectFakeBin();
	void _selectFakeBinUpdate();

	void _initMainControls();
	void _initAutopick();
	void _runAutoPick(size_t expected);
	void _armAutoPickCard(size_t expected);
	void _pickOnProgress();
	void _pickOnIteration(std::string_view version, bool changed, Technology started_technology);
	void _pickOnFinished(const AutoStrategyResult& result);
	void _pickOnWon(const AutoStrategyResult& result);
	void _pickOnFailed();
	void _pickOnCancelled();
	void _syncPickCounters();

	/** Expected host count: the bare hosts of the current domain_test set (what
	 *  LIST: carries and the passive round judges). */
	[[nodiscard]] size_t						  _expectedHosts() const;
	[[nodiscard]] std::unordered_set<std::string> _expectedHostSet() const;

	/** Masonry: bind the columns/cards and height-pack the cards into them. */
	void _initMasonry();
	void _packMasonry();

	/** Fills the hero facts, metric row and service counter with live data
	 *  (uptime, host coverage, engine name). Touches the DOM only on change. */
	void _updateMetrics(bool running);
	void _updateHeroFacts();
	void _updateHostCoverage(size_t valid, size_t known);
	void _updateEngineFacts(bool running);
	void _updateOrb(bool running, size_t valid, size_t errors, size_t exhausted, bool vpn);
	void _updateBestFact();
	void _updateServiceInfo();
	void _updateSimpleRows(bool running, bool vpn, size_t valid, size_t known, size_t errors, size_t exhausted);

	/** Live console: appends the buffered engine/helper LOG lines. */
	void _initConsole();
	void _updateConsole();

	// Engine card progress (shown in the card instead of a modal wait window).
	void _initEngineProgress();
	void _engineProgressBegin(ProgressOp op);
	void _updateEngineProgress();
	void _pushSpark();

	void _testingInit();

	void _buttonUpdate();

	/** Something to bypass: an enabled service or a custom host / IP. */
	bool _hasBypassTargets() const;
	/** Shows the "nothing to bypass" window and returns false when there is none. */
	bool _requireBypassTargets();

	/** Runs proceed() right away, or after the user confirms stopping the
	 *  other technology when it is running. */
	void _startWithTechnologyCheck(std::function<void()>&& proceed);

	void _clickStartService();

	void _autoStart();

	// Mirrors the engine's active fake profile into the selector and the
	// saved config (Zapret1 only). The autopick loop advances profiles
	// behind the UI's back, so without this the selector would show a
	// profile that is no longer active (cancel / winning combination).
	void _syncFakeProfile();

	void _startServiceFromConfig();

	void _initTestingWindow();
	void _testingServiceDomains();
};

export class Ui final : public utils::DefaultInit,
						public std::enable_shared_from_this<Ui>
{
	IEngineAPI* _engine;

	std::shared_ptr<Unblock> _unblock;

	bool _init{ false };

	// Update unblock app
	CHECK_BOX(_enable_check_update_startup);
	BUTTON(_start_check_update_app);

	// Remove app
	BUTTON(_remove_app);
	SECONDARY_WINDOW(_window_remove_app);

	std::unique_ptr<UiDnsProxy>		   _ui_dns_proxy;
	std::unique_ptr<UiProxyTg>		   _ui_proxy_tg;
	std::unique_ptr<UiZapretPage>	   _ui_zapret;
	std::unique_ptr<UiZapretHelper>	   _ui_zapret_helper;
	std::unique_ptr<UiUnblock>		   _ui_unblock;
	std::unique_ptr<UiBackgroundTasks> _ui_background_tasks;

	// Ambient backdrop layers (#ambient_0..2) cycled by C++ via CSS crossfade.
	static constexpr size_t						   c_ambient_layers = 3;
	std::array<ui::dom::Element, c_ambient_layers> _ambient_layers;
	size_t										   _ambient_next{ 0 };
	int											   _ambient_z{ 0 };
	bool										   _ambient_ready{ false };
	std::string									   _ambient_pending;

	// Topbar status pills (Zapret / DNS / Telegram), driven from live state.
	Ptr<StatusPills> _status_pills{ "_status_pills" };

	// Root directory error
	SECONDARY_WINDOW(_window_root_directory_error);

	// Update unblock app
	SECONDARY_WINDOW(_window_update_unblock);
	SECONDARY_WINDOW(_window_wait_update_unblock);
	SECONDARY_WINDOW(_window_error_update_unblock);

	SECONDARY_WINDOW(_window_warning_conflict_service);

	SECONDARY_WINDOW(_window_warning_whitelist);
	SECONDARY_WINDOW(_window_wait_test_whitelist);
	SECONDARY_WINDOW(_window_warning_no_internet);

	// Service failure diagnostics: a single report and window for the whole
	// app, shared by every service page.
	SECONDARY_WINDOW(_window_service_report);
	u64 _last_report_id{ 0 };

	// About
	BUTTON(_link_to_github);
	BUTTON(_link_to_telegram);
	BUTTON(_link_report_issue);
	BUTTON(_button_report_issue_tutorial);
	BUTTON(_link_to_tutorial);

	// "What's new": GitHub Releases fetching + on-disk cache.
	ui::dom::Element _changelog_body;
	// Styled hover tooltip ("click to see more"), lives in <body> outside the card.
	ui::dom::Element _changelog_tooltip;
	ui::dom::Element _changelog_status;
	BUTTON(_changelog_refresh);
	std::mutex					_changelog_mutex;
	std::vector<ChangelogEntry> _changelog_entries;
	std::int64_t				_changelog_saved_at{ 0 };
	bool						_changelog_has_data{ false };
	std::atomic_bool			_changelog_dirty{ false };
	std::atomic_bool			_changelog_fetching{ false };

public:
	std::shared_ptr<Ui> self;

	explicit Ui(IEngineAPI* engine);

	void initialize();
	void postConstruct();

	void update();

	/** Applies a new ambient background gradient palette (three-layer CSS crossfade). */
	void setAmbientBackground(std::string css);

	const std::shared_ptr<File>& userConfig();
	bool						 hasCyrillicOrSpaceInBinaryPath() const { return _engine->hasCyrillicOrSpaceInBinaryPath(); }

	void		console(bool show);
	std::string langText(std::string_view text_id);

	// App termination (used when uninstalling the program).
	void onClose(saucer::application*);

	// Registers the JS bridge (expose/inject) and window subscriptions; called before navigation.
	void setup(saucer::smartview* view);

	/** Opens the shared service-failure report window when a report exists. */
	void showServiceReport();

	/** Switches the simple/expert view mode (body[data-mode]) and persists it. */
	void setMode(std::string_view mode);

	UiBackgroundTasks* backgroundTasks() { return _ui_background_tasks.get(); }

	const Ptr<CheckBox>& getTestingDomainsStartup() const { return _ui_unblock->getTestingDomainsStartup(); }

	std::unique_ptr<UiUnblock>& getUiUnblock() { return _ui_unblock; }

	// Accessors for the page components.
	const std::shared_ptr<Unblock>& unblock() const { return _unblock; }
	UiDnsProxy*						uiDnsProxy() { return _ui_dns_proxy.get(); }
	UiProxyTg*						uiProxyTg() { return _ui_proxy_tg.get(); }

private:
	void _domReady();
	void _buildUi();
	void _closeWindow();

	void _initializeAppState();

	// A page is built the first time its tab is shown, while it is on screen:
	// WebView2 never paints a subtree built under display:none and keeps the
	// stale surface once it is shown (menu.js asks through CPPActiveTab), so a
	// deferred build is the only version that paints. _resyncTab re-asserts a
	// page that was already built.
	void				  _buildTab(std::string_view tab);
	void				  _resyncTab(std::string_view tab);
	std::set<std::string> _built_tabs;

	void _initStatusPills();
	void _updateStatusPills();
	void _initMode();
	void _about();

	void _bindAmbientLayers();
	void _applyAmbientBackground(std::string_view css);

	// "What's new" card: cached GitHub releases + background refresh.
	void				  _initChangelog();
	void				  _refreshChangelog();
	void				  _updateChangelog();
	void				  _renderChangelog();
	std::filesystem::path _changelogCachePath() const;

	// Builds the shared service-failure report window (OK closes, the report
	// button opens a pre-filled issue).
	void _initServiceReport();
	// Opens a pre-filled GitHub issue with the last service report.
	void _sendServiceReport();

	void _checkConflictService();

	void _checkValidRootDirectory();

	void _removeApp();
	void _removeAppRun();

	void _checkWhitelist();

	// Update
	void _updateApp();
	void _checkAppUpdate();
	void _updateAppWindow();
	void _updateAppProgressWindowInfo();
};
