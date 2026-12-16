module;

#include "../core/macros.hpp"

module ui;

import std;
import core;
import core.debug;
import core.file_system;
import core.localization;
import core.service;
import core.service_diagnostics;
import core.timer;
import core.utils;
import dom;
import dom.utils_saucer;
import ui.widget_button;
import ui.widget_check_box;
import ui.widget_editable_list;
import ui.widget_input;
import ui.widget_list_ul;
import ui.widget_progress;
import ui.widget_secondary_window;
import ui.widget_select_list;
import ui.widget_verdict_board;
import unblock;
import unblock.auto_strategy_runner;

namespace
{
	// Service glyph for the .ico slot: an inline SVG, mirroring the concept
	// mock's serviceIcons. The localized titles hold the bare name, so the
	// icon is drawn by the widget instead of an emoji glyph in the text.
	std::string serviceIcon(std::string_view service)
	{
		static const std::map<std::string_view, std::string_view> icons{
			{		  "youtube",
			 R"svg(<path d="M21.6 7.2a2.8 2.8 0 0 0-2-2C17.9 4.8 12 4.8 12 4.8s-5.9 0-7.6.4a2.8 2.8 0 0 0-2 2A29 29 0 0 0 2 12a29 29 0 0 0 .4 4.8 2.8 2.8 0 0 0 2 2c1.7.4 7.6.4 7.6.4s5.9 0 7.6-.4a2.8 2.8 0 0 0 2-2A29 29 0 0 0 22 12a29 29 0 0 0-.4-4.8ZM10 15.2V8.8l5.3 3.2Z"/>)svg" },
			{		  "discord",
			 R"svg(<path d="M8.5 9.5a1 1 0 1 1 0 2 1 1 0 0 1 0-2Zm7 0a1 1 0 1 1 0 2 1 1 0 0 1 0-2Z"/><path d="M8 5.5c2-.5 6-.5 8 0l1.6 10.2a11 11 0 0 1-2.9 1l-.7-1.4a8 8 0 0 0-3.9 0l-.7 1.4a11 11 0 0 1-2.9-1L8 5.5Z"/>)svg"														   },
			{	   "cloudflare",																																									 R"svg(<path d="M4 15.5h13a3 3 0 0 0 .4-6A5 5 0 0 0 8 8.6 4 4 0 0 0 4 15.5Z"/>)svg" },
			{		"instagram",
			 R"svg(<rect x="3.5" y="3.5" width="17" height="17" rx="5"/><circle cx="12" cy="12" r="4"/><circle cx="17.2" cy="6.8" r="0.9"/>)svg"																																	   },
			{		 "facebook",																																						  R"svg(<path d="M14 8h2V5h-2a4 4 0 0 0-4 4v2H8v3h2v7h3v-7h2.4l.6-3H13V9a1 1 0 0 1 1-1Z"/>)svg" },
			{			"x.com",																																				 R"svg(<path d="m4 4 7.2 9.3L4.4 20h2.3l5.6-5.5L16.9 20H20l-7.4-9.6L19.4 4h-2.3l-5 4.9L8.1 4H4Z"/>)svg" },
			{ "torrent_tracers",																																							 R"svg(<path d="M12 3v13M12 21a2 2 0 1 0 0-4 2 2 0 0 0 0 4Z"/><path d="m7 9 5-6 5 6"/>)svg" },
			{		 "game_mod",																																	   R"svg(<path d="M7 10h4M9 8v4M15.5 9.5h.01M17.5 12h.01"/><rect x="2.5" y="6" width="19" height="12" rx="4"/>)svg" },
			{	   "torproject",																																			 R"svg(<circle cx="12" cy="12" r="9"/><circle cx="12" cy="12" r="5"/><circle cx="12" cy="12" r="1.4"/>)svg" },
			{		"speedtest",																																													R"svg(<path d="M4 17a8 8 0 1 1 16 0"/><path d="m12 17 4.5-6"/>)svg" },
			{		   "amazon",																																	   R"svg(<path d="M4 8h13l-1.4 7.2a2 2 0 0 1-2 1.6H8a2 2 0 0 1-2-1.6L4 8Z"/><path d="M9 8V6a2 2 0 0 1 4 0v2"/>)svg" },
			{			  "tld",																																										  R"svg(<path d="M4 6h16M4 12h10M4 18h16"/><circle cx="17" cy="12" r="2"/>)svg" },
		};

		if (const auto it = icons.find(service); it != icons.end())
			return std::string{ R"svg(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7">)svg" }
				 + std::string{ it->second } + "</svg>";

		return {};
	}

	std::string formatUptime(std::chrono::seconds total)
	{
		auto secs = total.count();
		if (secs < 0)
			secs = 0;

		const auto hours	= secs / 3'600;
		secs			   %= 3'600;
		const auto minutes	= secs / 60;
		secs			   %= 60;
		return utils::format("{:02}:{:02}:{:02}", hours, minutes, secs);
	}

	// Meaningful lines of one list file (blank and //-comment lines dropped).
	size_t countListLines(const std::filesystem::path& path)
	{
		std::ifstream in{ path };
		if (!in)
			return 0;

		size_t		count = 0;
		std::string line;
		while (std::getline(in, line))
		{
			const auto begin = line.find_first_not_of(" \t\r");
			if (begin == std::string::npos)
				continue;

			const std::string_view entry{ line.data() + begin, line.size() - begin };
			if (entry.starts_with("//"))
				continue;

			++count;
		}
		return count;
	}

	// Host count of a service = its own blacklist + ip-set lists (the files the
	// strategy generator feeds into all.list), including the user overrides.
	// Real config data, read-only.
	size_t serviceHostCount(std::string_view service)
	{
		const std::string file = std::string{ service } + ".list";

		const auto configs = Core::get().configsPath();
		const auto user	   = Core::get().userPath();

		return countListLines(configs / "blacklist" / file) + countListLines(configs / "ip-set" / file) + countListLines(user / "blacklist" / file)
			 + countListLines(user / "ip-set" / file);
	}

	// "N хост / хоста / хостов" — Russian plural picked from the count; the US
	// keys collapse _2/_5 to "hosts".
	std::string serviceHostsLabel(size_t count)
	{
		const size_t mod100 = count % 100;
		const size_t mod10	= count % 10;

		pcstr key = "str_zapret_service_hosts_5";
		if (mod100 < 11 || mod100 > 14)
		{
			if (mod10 == 1)
				key = "str_zapret_service_hosts_1";
			else if (mod10 >= 2 && mod10 <= 4)
				key = "str_zapret_service_hosts_2";
		}

		return Localization::Str{ key, count }();
	}

	// Autopick step state: exactly one of wait/run/done/error at a time.
	void setStep(ui::dom::Element& step, std::string_view state)
	{
		if (step.valid())
			step.removeClass("wait").removeClass("run").removeClass("done").removeClass("error").addClass(state);
	}

	// Writes el only on a value change (keeps the per-tick sync off the DOM).
	void setTextIfChanged(ui::dom::Element& el, std::string& cache, std::string text)
	{
		if (!el.valid() || text == cache)
			return;

		cache = std::move(text);
		el.html("");
		el.text(cache);
	}

	// Runs `fn` when the scope exits: the in-card engine progress must finish
	// even when a start/stop task body throws before its completion net.
	template<typename Fn>
	auto scopeExit(Fn fn)
	{
		struct Guard
		{
			Fn fn;
			~Guard() { fn(); }
		};

		return Guard{ std::move(fn) };
	}
}	 // namespace

UiZapretPage::UiZapretPage(std::shared_ptr<Ui> ui) : _ui(std::move(ui))
{
	_file_service_list = std::make_shared<File>();
	_file_service_list->open({ Core::get().configsPath() / "service_setting" }, ".config", true);
	_ui->unblock()->serviceConfigFile(_file_service_list);

	// Initialize services list from config
	_file_service_list->forLineParametersSection(
		"LIST",
		[this](std::string key, std::string /*value*/)
		{
			_list_enable_services.emplace(key, std::make_shared<Toggle>(std::string{ "_unblock_to_list_" } + key));
			return false;
		}
	);
}

std::string UiZapretPage::_technologyName(Technology technology)
{
	return Localization::Str{ technology == Technology::Zapret1 ? "str_h2_zapret1" : "str_h2_zapret2" }();
}

void UiZapretPage::initialize()
{
	_selectEngine();
	_initMainControls();
	_initAutopick();
	_testingInit();
	_initFakeKey();
	_selectStrategyVersion();
	_selectConfig();
	_selectFakeBin();
	_initCustomLists();
	_listEnableServices();
	_initEngineProgress();
	_initConsole();
	_initMasonry();

	// Must run after _listEnableServices(): it restores the enabled services into
	// DomainTesting, and without them the domain list is empty, so the test would
	// report 0% with no hosts. The manual button works because services are set by then.
	if (_ui->getTestingDomainsStartup()->getState())
		_testingServiceDomains();

	_initVerdicts();
	updateVerdicts();
	updateState();
}

void UiZapretPage::_initVerdicts()
{
	// The board card is part of THIS article (#verdicts_card), so the board is
	// built here, by the tab that owns it - never by another page while this one
	// is still hidden.
	_verdict_board->create("#verdict_board_body");

	_verdict_filter = ui::dom::querySelector("#host-filter");
	if (!_verdict_filter.valid())
		return;

	_verdict_filter.setAttr("placeholder", Localization::Str{ "str_verdict_filter_placeholder" }());
	// Live filter: fires on every keystroke (no Enter needed).
	_verdict_filter.on(
		ui::dom::Event::Input,
		[this](std::string, js::Value value) -> bool
		{
			_verdict_board->setFilter(value.toString());
			return false;
		},
		"verdict_filter"
	);
}

void UiZapretPage::updateVerdicts()
{
	if (!_verdict_board->isCreate())
		return;

	// The very first pass draws at once (nothing is rendered yet): a throttled
	// frame would leave the board an empty shell for up to a second.
	if (_last_mode < 0)
	{
		_syncVerdicts();
		return;
	}

	// The macro argument must not carry commas (the array type below would
	// split it), so the body lives in _syncVerdicts().
	LIMIT_UPDATE(Verdicts, 1.F, { _syncVerdicts(); })
}

void UiZapretPage::_syncVerdicts()
{
	std::array<std::vector<VerdictBoard::Entry>, VerdictBoard::c_columns> data;

	for (const auto& [host, strategy] : _ui->unblock()->helperValidHosts())
		data[0].push_back(
			VerdictBoard::Entry{
				host,
				Localization::Str{ "str_verdict_note_valid", strategy }
				   ()
		 }
		);

	for (const auto& host : _ui->unblock()->helperCheckingHosts())
		data[1].push_back(VerdictBoard::Entry{ host, {} });

	for (const auto& [host, strategy] : _ui->unblock()->helperErrorHosts())
		data[2].push_back(
			VerdictBoard::Entry{
				host,
				Localization::Str{ "str_verdict_note_err", strategy }
				 ()
		   }
		);

	for (const auto& [host, strategy] : _ui->unblock()->helperExhaustedHosts())
		data[3].push_back(
			VerdictBoard::Entry{
				host,
				Localization::Str{ "str_verdict_note_ex", strategy }
				()
		  }
		);

	// Live only while an engine runs and no VPN tunnel owns it; otherwise the
	// board shows one honest state instead of four empty columns of zeros.
	const bool paused  = _ui->unblock()->vpnPaused();
	const bool running = _ui->unblock()->isRun(Technology::Zapret1) || _ui->unblock()->isRun(Technology::Zapret2);
	const int  mode	   = paused ? 2 : (running ? 0 : 1);

	if (mode == _last_mode && data == _last_verdicts)
		return;

	_last_mode	   = mode;
	_last_verdicts = data;

	const size_t valid	  = data[0].size();
	const size_t check	  = data[1].size();
	const size_t err	  = data[2].size();
	const size_t ex		  = data[3].size();
	const size_t unjudged = _ui->unblock()->helperUnjudgedHosts().size();
	const size_t total	  = valid + check + err + ex + unjudged;
	const int	 percent  = total != 0 ? static_cast<int>((ex * 100 + total / 2) / total) : 0;

	// Pause: the helper and Lua collect no verdicts at all (a VPN tunnel owns
	// the engines). No bar, no columns - one muted line and a warning banner.
	if (paused)
	{
		_verdict_board->setPlaceholder(Localization::Str{ "str_verdict_paused" }());
		_verdict_board->setBanner(Localization::Str{ "str_verdict_banner_paused" }(), true);
		return;
	}

	// Stopped: nothing has been judged yet, so the same honest placeholder.
	if (!running)
	{
		_verdict_board->setPlaceholder(Localization::Str{ "str_verdict_nodata" }());
		_verdict_board->setBanner(Localization::Str{ "str_verdict_banner_stopped" }());
		return;
	}

	// Live: the distribution bar, the four columns and the config banner.
	_verdict_board->setPlaceholder(std::string{});
	_verdict_board->setData(std::move(data));

	// Verdict banner: the config in use plus the live counts, phrased like the
	// mock. The threshold line is the same 10% gate autopick uses.
	const std::string config = [this]
	{
		if (auto c = _ui->userConfig()->parameterSection<std::string>("REMEMBER_CONFIGURATION", "config"))
			return c.value();
		if (auto c = _ui->userConfig()->parameterSection<std::string>("REMEMBER_CONFIGURATION_ZAPRET1", "config"))
			return c.value();
		return std::string{ "—" };
	}();

	std::string banner	= utils::format(Localization::Str{ "str_verdict_banner_note" }(), config, valid, total, ex, percent, err, check);
	banner			   += " " + Localization::Str{ judgeAutoRound(ex, total) ? "str_verdict_banner_ok" : "str_verdict_banner_bad" }();
	_verdict_board->setBanner(std::move(banner));
}

void UiZapretPage::_initEngineProgress()
{
	_progress_engine->create("#zapret_engine_progress");
	_progress_engine->addEventReport(
		[this]
		{
			_ui->showServiceReport();
			return true;
		}
	);

	// One runner for both engines: the page can switch technology, so the
	// callback is bound to every engine service up front. It only writes the
	// thread-safe snapshot; the DOM is updated from updateState().
	_engine_runner.bind(_ui->unblock()->engine(Technology::Zapret1).service());
	_engine_runner.bind(_ui->unblock()->engine(Technology::Zapret2).service());
}

void UiZapretPage::_engineProgressBegin(ProgressOp op)
{
	_engine_runner.reset();

	_engine_progress_op		= op;
	_engine_progress_active = true;
	_engine_progress_seq	= 0;

	_progress_engine->hideError();

	if (op == ProgressOp::Stop)
		_progress_engine->begin(
			std::vector<Localization::Str>{ Localization::Str{ "str_progress_stage_stop" }, Localization::Str{ "str_progress_stage_wait_stop" } }
		);
	else if (op == ProgressOp::Restart)
		_progress_engine->begin(
			std::vector<Localization::Str>{ Localization::Str{ "str_progress_stage_stop" }, Localization::Str{ "str_progress_stage_start" } }
		);
	else
		_progress_engine->begin(
			std::vector<Localization::Str>{ Localization::Str{ "str_progress_stage_service" },
											Localization::Str{ "str_progress_stage_start" },
											Localization::Str{ "str_progress_stage_wait" } }
		);
}

void UiZapretPage::_updateEngineProgress()
{
	if (!_progress_engine->isCreate() || !_engine_progress_active)
		return;

	bool				   error{};
	bool				   finished{};
	ServiceProgress::Stage stage{};
	u32					   win32_error{};
	u32					   exit_code{};
	u64					   lived{};
	{
		auto&			st = *_engine_runner.state;
		std::lock_guard lock{ st.mutex };
		if (st.seq == _engine_progress_seq)
			return;	   // nothing new since the last tick

		_engine_progress_seq = st.seq;
		error				 = st.error;
		finished			 = st.finished;
		stage				 = st.stage;
		win32_error			 = st.win32_error;
		exit_code			 = st.win32_exit_code;
		lived				 = st.lived_ms;
	}

	const size_t count = progressStageCount(_engine_progress_op);
	const size_t index = progressStageIndex(stage, _engine_progress_op);

	if (error)
	{
		const size_t failed = index < count ? index : count - 1;
		_progress_engine->setStage(failed, ProgressPanel::StageState::Error);
		_progress_engine->showError(Localization::Str{ "str_progress_error", win32_error, exit_code, lived }());
		_engine_progress_active = false;
		return;
	}

	if (finished)
	{
		for (size_t i = 0; i < count; ++i)
			_progress_engine->setStage(i, ProgressPanel::StageState::Done);
		_progress_engine->finish();
		_engine_progress_active = false;
		return;
	}

	for (size_t i = 0; i < index && i < count; ++i)
		_progress_engine->setStage(i, ProgressPanel::StageState::Done);

	if (index < count)
		_progress_engine->setStage(index, ProgressPanel::StageState::Active);
}

void UiZapretPage::_selectEngine()
{
	_select_engine->create("#zapret_engine_body", "str_select_engine_title", Localization::Str{ "str_select_engine_description" });
	_select_engine->addTutorialStep("str_tour_engine_title", "str_tour_engine_description", 0);
	_select_engine->createOption(std::string{ toStringView(Technology::Zapret2) }, _technologyName(Technology::Zapret2));
	_select_engine->createOption(std::string{ toStringView(Technology::Zapret1) }, _technologyName(Technology::Zapret1));
	_select_engine->addEventChange(
		[this](JSArgs args)
		{
			_requestTechnologySwitch(technologyFromString(jsToCpp<std::string>(args[0])));
			return false;
		}
	);

	Technology saved = Technology::Zapret2;
	if (auto engine = _ui->userConfig()->parameterSection<std::string>("REMEMBER_CONFIGURATION", "engine"))
		saved = technologyFromString(engine.value());

	_applyTechnology(saved);
}

void UiZapretPage::_applyTechnology(Technology technology)
{
	_technology = technology;
	const std::string engine_name{ toStringView(technology) };
	_ui->userConfig()->writeSectionParameter("REMEMBER_CONFIGURATION", "engine", engine_name);
	_select_engine->setSelectedOptionValue(engine_name);

	// Fake profile first: it must be selected before any changeStrategy() call
	// (see _initFakeKey — %FAKE_*% expands at upload), and the version/config
	// update below uploads a strategy.
	_selectFakeBin();
	_selectStrategyVersionUpdate();
	// NOTE: no updateState() here on purpose. During initialize() this runs
	// before the widgets exist, and the change-detection cache would swallow
	// the live state — the status would then stay frozen at its initial text
	// even with an engine running. The refresh comes from the updateState()
	// at the end of initialize() and from the Ui::update() ticks.
}

void UiZapretPage::_requestTechnologySwitch(Technology technology)
{
	// The engine must stay put while an auto-pick runs: the runner writes the
	// version/config into the live _rememberSection(), so a mid-run switch would
	// corrupt the other engine's remembered configuration. The selector is
	// blocked, so any event here is stale - snap it back.
	if (_pick_active.load())
	{
		_select_engine->setSelectedOptionValue(std::string{ toStringView(_technology) });
		return;
	}

	if (technology == _technology)
	{
		_select_engine->setSelectedOptionValue(std::string{ toStringView(technology) });
		return;
	}

	const Technology other = technology == Technology::Zapret1 ? Technology::Zapret2 : Technology::Zapret1;

	// Switching the view is free, but the running bypass cannot stay up:
	// two engines never run at once, so confirm stopping it first.
	if (!_ui->unblock()->isRun(other))
	{
		_applyTechnology(technology);
		return;
	}

	_window_warning_technology_busy->setDescription(
		Localization::Str{ "str_window_warning_technology_switch_description", _technologyName(other) }()
	);
	_window_warning_technology_busy->show();
	_window_warning_technology_busy->addEventYesNo(
		[technology, this](JSArgs args)
		{
			_window_warning_technology_busy->hide();

			if (!jsToCpp<bool>(args[0]))
			{
				_select_engine->setSelectedOptionValue(std::string{ toStringView(_technology) });
				return true;
			}

			// Stopping services takes a while: show the stop progress in the
			// engine card instead of the modal wait window.
			_engineProgressBegin(ProgressOp::Stop);
			Core::get().addTask(
				[technology, this]
				{
					auto complete_guard = scopeExit([this] { _engine_runner.complete(); });

					_ui->unblock()->stopService();
					_applyTechnology(technology);
				}
			);
			return true;
		}
	);
}

void UiZapretPage::_listEnableServices()
{
	for (auto& [name, check_box] : _list_enable_services)
	{
		// The concept card carries the glyph in .ico and the name in .name.
		// The localized title is the bare name; the glyph is an SVG drawn here.
		check_box->create(
			"#services",
			Localization::Str{ std::string{ "str_unblock_enable_" + name + "_title" } },
			Localization::Str{ std::string{ "str_unblock_enable_" + name + "_description" } }
		);
		check_box->setIcon(serviceIcon(name));

		// Second line = the service's host count, straight from its own list
		// files (configs/blacklist + configs/ip-set, plus user overrides).
		// No list => no line. Logged once so a mismatch is diagnosable.
		const size_t hosts = serviceHostCount(name);
		Debug::info("zapret service[{}] hosts={}", name, hosts);
		check_box->setHint(hosts > 0 ? serviceHostsLabel(hosts) : std::string{});

		check_box->addEventClick(
			// NOLINTNEXTLINE(bugprone-exception-escape) - WebView2 callback contract
			[this, name](JSArgs args)
			{
				_ui->userConfig()->writeSectionParameter("UNBLOCK", std::string{ "enable_" } + name, jsToCpp(args[0]));

				_listEnableServicesUpdate();
				return false;
			}
		);
	}

	_listEnableServicesUpdate();
}

void UiZapretPage::_listEnableServicesUpdate()
{
	size_t enabled = 0;
	for (auto& [name, check_box] : _list_enable_services)
	{
		check_box->show();
		_applyServiceState(name, check_box, true);

		if (check_box->getState())
			++enabled;
	}

	if (_svc_count.valid())
		setTextIfChanged(_svc_count, _last_svc_count, Localization::Str{ "str_zapret_services_count", enabled, _list_enable_services.size() }());

	refreshExpectedHosts();
}

void UiZapretPage::updateServices()
{
	for (auto& [name, check_box] : _list_enable_services)
		if (check_box->isCreate())
			_applyServiceState(name, check_box, false);
}

void UiZapretPage::_applyServiceState(const std::string& name, const std::shared_ptr<Toggle>& check_box, bool force)
{
	// Falls back to the widget state itself so an unknown service keeps
	// whatever is on screen (same as the old inline logic).
	bool want = check_box->getState();
	if (auto result = _ui->userConfig()->parameterSection<bool>("UNBLOCK", "enable_" + name))
		want = result.value();
	else if (auto state = _file_service_list->parameterSection<bool>("LIST", name))
		want = state.value();
	else if (force)
		Debug::warning(state.error());

	if (!force && check_box->getState() == want)
		return;

	check_box->setState(want);

	if (want)
		_ui->unblock()->addOptionalStrategies(name);
	else
		_ui->unblock()->removeOptionalStrategies(name);
}

std::span<const UiZapretPage::CustomListDef> UiZapretPage::customListDefs()
{
	static const CustomListDef defs[]{
		{			"custom_hosts",
		 "str_zapret_list_hosts",		   "str_zapret_custom_hosts_description",
		 "str_input_zapret_custom_hosts_placeholder", "str_zapret_list_hosts_note",
		 &utils::isValidHostName,
		 &UiZapretPage::_list_custom_hosts			},
		{		   "custom_ip_set",
		 "str_zapret_list_ipset",		  "str_zapret_custom_ip_set_description",
		 "str_input_zapret_custom_ip_set_placeholder", "str_zapret_list_ipset_note",
		 &utils::isValidNetwork,
		 &UiZapretPage::_list_custom_ip_set			},
		{ "custom_domains_exclude",
		 "str_zapret_list_dex", "str_zapret_custom_domains_exclude_description",
		 "str_input_zapret_custom_domains_exclude_placeholder",   "str_zapret_list_dex_note",
		 &utils::isValidHostName,
		 &UiZapretPage::_list_custom_domains_exclude },
		{	   "custom_ip_exclude",
		 "str_zapret_list_iex",	  "str_zapret_custom_ip_exclude_description",
		 "str_input_zapret_custom_ip_exclude_placeholder",   "str_zapret_list_iex_note",
		 &utils::isValidNetwork,
		 &UiZapretPage::_list_custom_ip_exclude		},
	};

	return defs;
}

void UiZapretPage::_initCustomLists()
{
	auto on_change = [this](JSArgs)
	{
		_saveCustomLists();
		return false;
	};

	for (const auto& def : customListDefs())
	{
		auto& widget = this->*def.widget;
		widget->create(
			"#zapret_lists_body",
			Localization::Str{ def.title },
			Localization::Str{ def.description }(),
			Localization::Str{ def.placeholder }(),
			Localization::Str{ def.note }()
		);
		widget->setValidator(def.validate);
		widget->addEventChange(on_change);

		if (auto cfg = _ui->userConfig()->parameterSectionVector("ZAPRET", std::string{ def.config_key }))
			widget->setItems(std::move(cfg.value()));
	}

	_list_custom_hosts->addTutorialStep("str_tour_custom_lists_title", "str_tour_custom_lists_description", 10);

	_saveCustomLists();
}

void UiZapretPage::_saveCustomLists()
{
	for (const auto& def : customListDefs())
		_ui->userConfig()->writeSectionParameterVector("ZAPRET", std::string{ def.config_key }, (this->*def.widget)->items());

	_ui->unblock()->setCustomLists(
		_list_custom_hosts->items(),
		_list_custom_ip_set->items(),
		_list_custom_domains_exclude->items(),
		_list_custom_ip_exclude->items()
	);
}

void UiZapretPage::_selectStrategyVersion()
{
	_select_version_strategy
		->create("#zapret_engine_body", "str_select_version_strategy_title", Localization::Str{ "str_select_version_strategy_description" });
	_select_version_strategy->addTutorialStep("str_tour_version_strategy_title", "str_tour_version_strategy_description", 3);
	_select_version_strategy->addEventChange(
		[this](JSArgs args)
		{
			_ui->userConfig()->writeSectionParameter(_rememberSection(), "version_strategy", jsToCpp(args[0]));
			_selectStrategyVersionUpdate();
			return false;
		}
	);

	_selectStrategyVersionUpdate();
}

void UiZapretPage::_selectStrategyVersionUpdate()
{
	if (!_select_version_strategy->isCreate())
		return;

	_select_version_strategy->clear();

	_select_version_strategy->show();

	auto strategy_dirs = _ui->unblock()->listVersionStrategy(_technology);
	if (strategy_dirs.empty())
		return;

	for (const auto& strategy_dir : strategy_dirs)
		_select_version_strategy->createOption(strategy_dir, strategy_dir);

	// Default to the first (newest) version when the config has no valid value.
	// Without this the config selector below stays empty (changeDirVersion("")
	// yields no strategies at all).
	std::string active_version = strategy_dirs.front();
	if (auto strategy_version = _ui->userConfig()->parameterSection<std::string>(_rememberSection(), "version_strategy"))
		if (std::ranges::find(strategy_dirs, strategy_version.value()) != strategy_dirs.end())
			active_version = strategy_version.value();

	_select_version_strategy->setSelectedOptionValue(active_version);
	_ui->userConfig()->writeSectionParameter(_rememberSection(), "version_strategy", active_version);
	_ui->unblock()->changeDirVersionStrategy(_technology, active_version);

	_selectConfigUpdate();
}

void UiZapretPage::_selectConfig()
{
	_select_config->create("#zapret_engine_body", "str_select_config_title", Localization::Str{ "str_select_config_description" });
	_select_config->addTutorialStep("str_tour_config_title", "str_tour_config_description", 4);
	_select_config->addEventChange(
		[this](JSArgs args)
		{
			_ui->userConfig()->writeSectionParameter(_rememberSection(), "config", jsToCpp(args[0]));
			return false;
		}
	);

	_selectConfigUpdate();
}

void UiZapretPage::_selectConfigUpdate()
{
	if (!_select_config->isCreate())
		return;

	_select_config->clear();

	auto& strategies_list = _ui->unblock()->getStrategiesList(_technology);

	if (strategies_list.empty())
		return;

	_select_config->show();

	for (const auto& strategy : strategies_list)
		_select_config->createOption(strategy, strategy);

	// Default to the first config when the config has no valid value.
	// An empty selection would hit the assert in changeStrategy() below.
	std::string active_config = strategies_list[0];
	if (auto config = _ui->userConfig()->parameterSection<std::string>(_rememberSection(), "config"))
		if (std::ranges::find(strategies_list, config.value()) != strategies_list.end())
			active_config = config.value();

	_ui->userConfig()->writeSectionParameter(_rememberSection(), "config", active_config);
	_select_config->setSelectedOptionValue(active_config);

	_buttonUpdate();
	_ui->unblock()->changeStrategy(_technology, jsToCpp(_select_config->getSelectedOptionValue()));
}

void UiZapretPage::_initFakeKey()
{
	if (_technology != Technology::Zapret1)
		return;

	// The fake profile must be selected before any changeStrategy() call:
	// %FAKE_*% placeholders expand at upload time.
	auto keys = _ui->unblock()->fakeBinKeys(_technology);
	if (keys.empty())
		return;

	std::string active = keys.front();
	if (auto saved = _ui->userConfig()->parameterSection<std::string>(_rememberSection(), "fake_bin"))
		if (std::ranges::find(keys, saved.value()) != keys.end())
			active = saved.value();

	_ui->userConfig()->writeSectionParameter(_rememberSection(), "fake_bin", active);
	_ui->unblock()->changeFakeKey(_technology, active);
}

void UiZapretPage::_selectFakeBin()
{
	// The engine selector initializes first and already triggers an update
	// while the config selector does not exist yet; the initialize() call
	// below runs right after it, keeping the UI order: version, config, fake.
	if (!_select_config->isCreate())
		return;

	if (!_select_fake_bin->isCreate())
	{
		_select_fake_bin->create("#zapret_engine_body", "str_select_fake_bin_title", Localization::Str{ "str_select_fake_bin_description" });
		_select_fake_bin->addTutorialStep("str_tour_fake_bin_title", "str_tour_fake_bin_description", 7);
		_select_fake_bin->addEventChange(
			[this](JSArgs args)
			{
				_ui->userConfig()->writeSectionParameter(_rememberSection(), "fake_bin", jsToCpp(args[0]));
				_selectFakeBinUpdate();
				return false;
			}
		);
	}

	if (_technology == Technology::Zapret1)
	{
		_select_fake_bin->show();
		_selectFakeBinUpdate();
	}
	else
		_select_fake_bin->hide();
}

void UiZapretPage::_selectFakeBinUpdate()
{
	if (_technology != Technology::Zapret1 || !_select_fake_bin->isCreate())
		return;

	_select_fake_bin->clear();

	auto keys = _ui->unblock()->fakeBinKeys(_technology);
	if (keys.empty())
		return;

	_select_fake_bin->show();

	for (const auto& key : keys)
		_select_fake_bin->createOption(key, key);

	std::string active = keys.front();
	if (auto saved = _ui->userConfig()->parameterSection<std::string>(_rememberSection(), "fake_bin"))
		if (std::ranges::find(keys, saved.value()) != keys.end())
			active = saved.value();

	_select_fake_bin->setSelectedOptionValue(active);
	_ui->userConfig()->writeSectionParameter(_rememberSection(), "fake_bin", active);

	// The key is already applied during init (_initFakeKey); re-upload the
	// current config only when the user actually picked another profile,
	// otherwise every startup logs the strategy selection twice.
	if (_ui->unblock()->fakeBinKey(_technology) == active)
		return;

	_ui->unblock()->changeFakeKey(_technology, active);

	// Re-upload the current config so the profile takes effect immediately.
	if (auto config = _ui->userConfig()->parameterSection<std::string>(_rememberSection(), "config"))
	{
		auto& strategies_list = _ui->unblock()->getStrategiesList(_technology);
		if (std::ranges::find(strategies_list, config.value()) != strategies_list.end())
			_ui->unblock()->changeStrategy(_technology, config.value());
	}
}

void UiZapretPage::_syncFakeProfile()
{
	if (_technology != Technology::Zapret1 || !_select_fake_bin->isCreate())
		return;

	const auto active = _ui->unblock()->fakeBinKey(_technology);
	if (active.empty())
		return;

	// setSelectedOptionValue only mirrors the state, no change events.
	_select_fake_bin->setSelectedOptionValue(active);
	_ui->userConfig()->writeSectionParameter(_rememberSection(), "fake_bin", active);
}

void UiZapretPage::_initMainControls()
{
	_svc_count = ui::dom::querySelector("#zapret_svc_count");

	_metric_uptime		= ui::dom::querySelector("#zapret_metric_uptime");
	_metric_hosts_valid = ui::dom::querySelector("#zapret_metric_hosts_valid");
	_metric_hosts_total = ui::dom::querySelector("#zapret_metric_hosts_total");
	_metric_engine		= ui::dom::querySelector("#zapret_metric_engine");
	_fact_config		= ui::dom::querySelector("#zapret_fact_config");
	_fact_version		= ui::dom::querySelector("#zapret_fact_version");
	_fact_best			= ui::dom::querySelector("#zapret_fact_best");

	_svc_info_service = ui::dom::querySelector("#svc_info_service");
	_svc_info_binary  = ui::dom::querySelector("#svc_info_binary");
	_svc_info_driver  = ui::dom::querySelector("#svc_info_driver");
	_svc_info_report  = ui::dom::querySelector("#svc_info_report");

	_s_engine	= ui::dom::querySelector("#s-engine");
	_s_engine_t = ui::dom::querySelector("#s-engine-t");
	_s_engine_d = ui::dom::querySelector("#s-engine-d");
	_s_helper	= ui::dom::querySelector("#s-helper");
	_s_helper_t = ui::dom::querySelector("#s-helper-t");
	_s_helper_d = ui::dom::querySelector("#s-helper-d");
	_s_dns		= ui::dom::querySelector("#s-dns");
	_s_dns_t	= ui::dom::querySelector("#s-dns-t");
	_s_dns_d	= ui::dom::querySelector("#s-dns-d");

	_reveal_button->create("#zapret_reveal", "str_zapret_reveal");
	_reveal_button->addModifier("ghost");
	_reveal_button->addEventClick(
		[this](JSArgs)
		{
			_ui->setMode("expert");
			return false;
		}
	);

	_orb->create("#zapret_orb_anchor");

	_spark->create("#zapret_spark");
	_spark->createLegend("#zapret_spark_legend");

	_start_button->create("#zapret_engine_actions", "str_b_start_zapret");
	_start_button->addTutorialStep("str_tour_start_button_title", "str_tour_start_button_description", 1);

	_start_button->addEventClick(
		[this](JSArgs)
		{
			_clickStartService();
			return false;
		}
	);

	_window_continue_select_strategy->create(Localization::Str{ "str_window_continue_select_strategy_title" }, "");
	_window_continue_select_strategy->setType(SecondaryWindow::Type::YesNo);
	_window_continue_select_strategy->addEventYesNo(
		[this](JSArgs args)
		{
			_window_continue_select_strategy->hide();

			if (!args[0].toBoolean())
				_autoStart();

			return false;
		}
	);

	_window_configuration_selection_error->create(Localization::Str{ "str_error" }, "str_window_configuration_selection_error");
	_window_configuration_selection_error->setType(SecondaryWindow::Type::OK);

	_window_no_bypass_targets->create(Localization::Str{ "str_error" }, "str_window_no_bypass_targets");
	_window_no_bypass_targets->setType(SecondaryWindow::Type::OK);
	_window_no_bypass_targets->addEventOk(
		[this](JSArgs)
		{
			_window_no_bypass_targets->hide();
			return true;
		}
	);

	_window_warning_technology_busy->create(Localization::Str{ "str_warning" }, "str_window_warning_technology_busy_description");
	_window_warning_technology_busy->setType(SecondaryWindow::Type::YesNo);

	_stop_zapret->create("#zapret_engine_actions", "str_b_stop_zapret");
	_stop_zapret->addModifier("ghost");
	_stop_zapret->addTutorialStep("str_tour_stop_title", "str_tour_stop_description", 8);
	_stop_zapret->addEventClick(
		[this](JSArgs)
		{
			if (_engine_progress_active || _pick_active.load())
				return false;

			_engineProgressBegin(ProgressOp::Stop);
			Core::get().addTask(
				[this]
				{
					auto complete_guard = scopeExit([this] { _engine_runner.complete(); });

					_ui->unblock()->removeService();
					_buttonUpdate();
				}
			);
			return false;
		}
	);
}

void UiZapretPage::_testingInit()
{
	_start_testing_zapret->create("#zapret_engine_actions", "str_b_start_testing_zapret");
	_start_testing_zapret->addModifier("ghost");
	_start_testing_zapret->addTutorialStep("str_tour_testing_title", "str_tour_testing_description", 6);
	_start_testing_zapret->addEventClick(
		[this](JSArgs)
		{
			if (_pick_active.load())
				return false;

			if (_ui->unblock()->runTest())
				return false;

			_testingServiceDomains();
			return false;
		}
	);

	// The hint is static markup under the action row (main.html), so nothing is
	// appended here: the row keeps exactly the three buttons.

	_initTestingWindow();
}

void UiZapretPage::_buttonUpdate()
{
	// Owner of the button title and of _last_running. Called every updateState()
	// tick and right after a start/stop/auto-start, so the button always mirrors
	// the live engine state; the DOM is rewritten only on change. A change-gate
	// here would go stale: an out-of-band call can run on a transient state
	// (service mid-restart, isRun() briefly false) and freeze the title.
	if (!_start_button->isCreate())
		return;

	// "Engaged" = the engine runs or a VPN pause has taken it down. The pause is
	// a temporary state nobody asked for, not the user's stop, so the button
	// keeps offering a restart instead of pretending zapret was never started.
	const bool engaged = _ui->unblock()->isRun(_technology) || _ui->unblock()->vpnPaused();
	if (engaged == _last_running)
		return;

	_last_running = engaged;
	_start_button->setTitle(engaged ? "str_b_restart_unblock" : "str_b_start_zapret");
}

void UiZapretPage::updateState()
{
	const bool running	  = _ui->unblock()->isRun(_technology);
	const bool vpn_paused = _ui->unblock()->vpnPaused();

	// The button mirrors the live state on every tick (see _buttonUpdate).
	_buttonUpdate();
	_updateEngineProgress();

	// Block the engine controls while a start/stop runs or an auto-pick is in
	// flight; the progress panel in the card carries the feedback instead of a
	// modal wait window, and a pick must not be disturbed by a mid-run switch.
	const bool busy = _engine_progress_active || _pick_active.load();
	if (busy != _last_engine_busy)
	{
		_last_engine_busy = busy;
		if (_start_button->isCreate())
			_start_button->setEnabled(!busy);
		if (_stop_zapret->isCreate())
			_stop_zapret->setEnabled(!busy);
		if (_start_testing_zapret->isCreate())
			_start_testing_zapret->setEnabled(!busy);
	}

	if (_pick_active.load())
		LIMIT_UPDATE(AutoPickCounters, 1.F, { _syncPickCounters(); })

	// The chart follows the engine's throughput while it runs (a pause too).
	if (running || vpn_paused)
		LIMIT_UPDATE(EngineRate, 1.F, { _pushSpark(); });

	LIMIT_UPDATE(ZapretMetrics, 1.F, { _updateMetrics(running); });
	// The console drains on every tick: a mutex swap plus an early return when
	// nothing arrived, so the old four-second throttle only made the "live" log
	// lag behind the log file.
	_updateConsole();

	// Masonry: repack while the measured card heights are still settling
	// (widgets fill the cards after the first pass), then only on demand and
	// on a slow cadence. Heights are measured off-thread.
	const auto now_masonry = std::chrono::steady_clock::now();
	const auto interval	   = _masonry_settled.load() ? std::chrono::seconds{ 2 } : std::chrono::milliseconds{ 300 };
	if (_masonry_dirty.exchange(false) || now_masonry - _masonry_last >= interval)
	{
		_masonry_last = now_masonry;
		_packMasonry();
	}
}

void UiZapretPage::requestMasonryPack()
{
	_masonry_dirty	 = true;
	_masonry_settled = false;
}

void UiZapretPage::_initMasonry()
{
	_mcol_a = ui::dom::querySelector("#mcol-a");
	_mcol_b = ui::dom::querySelector("#mcol-b");

	_masonry_cards = {
		ui::dom::querySelector("#autopick-card"), ui::dom::querySelector("#zapret_services"),	  ui::dom::querySelector("#zapret_helper"),
		ui::dom::querySelector("#zapret_lists"),  ui::dom::querySelector("#zapret_service_info"), ui::dom::querySelector("#zapret_ladder"),
		ui::dom::querySelector("#zapret_log"),
	};

	_masonry_dirty = true;
}

void UiZapretPage::_packMasonry()
{
	if (!_mcol_a.valid() || !_mcol_b.valid() || _masonry_packing.exchange(true))
		return;

	// Handles are copied for the background task; the cards themselves are not
	// created or destroyed, only re-parented, so the handles stay valid.
	ui::dom::Element col_a	 = _mcol_a;
	ui::dom::Element col_b	 = _mcol_b;
	ui::dom::Element masonry = ui::dom::querySelector("#expert-masonry");

	Core::get().addTask(
		[this, cards = _masonry_cards, col_a, col_b, masonry]() mutable
		{
			// Measure every card once (blocking getter: background only). A
			// hidden card reports a zero box.
			std::array<double, 7> heights{};
			for (size_t i = 0; i < 7; ++i)
			{
				const auto size = cards[i].offsetSize();
				heights[i]		= size ? size->h : 0.0;
			}

			// The mock's packMasonry: walk the cards in DOM order, a hidden card
			// lands in the first column uncounted, the first two visible take
			// the two columns, every next one goes to the shorter column (+16px
			// gap). Three cards keep a fixed column so balancing can never drift
			// them: 4 «Служба и драйвер» right, 5 «Лестница» left, 6 «Живой
			// лог» right (the mock's last pair).
			constexpr std::array<int, 7> pinned{ -1, -1, -1, -1, 1, 0, 1 };
			constexpr double			 c_column_gap{ 16.0 };	  // px between stacked cards

			std::array<int, 7> targets{};
			double			   column[2]{ 0.0, 0.0 };
			int				   slot{ 0 };
			int				   visible{ 0 };

			for (size_t i = 0; i < 7; ++i)
			{
				if (heights[i] <= 0.0)
				{
					targets[i] = 0;
					continue;
				}

				++visible;
				int target = pinned[i] >= 0 ? pinned[i] : (slot < 2 ? slot : (column[0] <= column[1] ? 0 : 1));
				slot	   = std::min(slot + 1, 2);

				targets[i]		= target;
				column[target] += heights[i] + c_column_gap;
			}

			// Set the columns only when the split actually changed; a settled
			// layout gets no DOM write at all (no flicker, no reflow). Prepend
			// back-to-front so each column ends up in the source order: the
			// last prepended card of a column becomes its first, exactly the
			// order the mock's appendChild walk produces.
			const bool split_changed = targets != _masonry_applied;
			if (split_changed)
			{
				for (size_t k = 7; k-- > 0;)
					(targets[k] == 0 ? col_a : col_b).prepend(cards[k]);

				_masonry_applied = targets;
			}

			if (masonry.valid())
			{
				if (visible < 2)
					masonry.addClass("single");
				else
					masonry.removeClass("single");
			}

			// Settled once nothing moved and the measured heights stopped
			// changing — until then the tick re-packs on the fast cadence.
			_masonry_settled = !split_changed && heights == _masonry_heights;
			_masonry_heights = heights;
			_masonry_packing = false;
		}
	);
}

void UiZapretPage::_initConsole()
{
	_log_body = ui::dom::querySelector("#console");
	if (_log_body.valid())
		_log_body.addClass("show");

	_clear_log->create("#zapret_log_buttons", "str_zapret_log_clear");
	_clear_log->addModifier("ghost");
	_clear_log->addEventClick(
		[this](JSArgs)
		{
			if (_log_body.valid())
				_log_body.html("");

			_log_nodes.clear();
			return false;
		}
	);
}

void UiZapretPage::_updateConsole()
{
	if (!_log_body.valid())
		return;

	auto lines = _ui->unblock()->drainConsole();
	if (lines.empty())
		return;

	// Keep the console bounded; the oldest line nodes are dropped first.
	constexpr size_t c_max_lines{ 200 };

	for (auto& line : lines)
	{
		auto el = ui::dom::create("div");
		el.addClass("ln");

		std::string_view level_class = "lv-dim";
		if (line.level == "OK")
			level_class = "lv-ok";
		else if (line.level == "WARNING")
			level_class = "lv-warn";
		else if (line.level == "INFO")
			level_class = "lv-info";

		el.addClass(level_class).text(line.text);
		_log_body.append(el);
		_log_nodes.push_back(el);
	}

	// A live log follows its tail: without this the newest line lands below the
	// fold and the reader has to scroll to find it.
	_log_body.scrollToBottom();

	while (_log_nodes.size() > c_max_lines)
	{
		_log_nodes.front().remove();
		_log_nodes.pop_front();
	}
}

void UiZapretPage::_updateMetrics(bool running)
{
	// Shared inputs: read once, feed every sub-writer.
	const size_t valid	   = _ui->unblock()->helperValidHosts().size();
	const size_t known	   = _ui->unblock()->helperSeenHosts().size();
	const size_t errors	   = _ui->unblock()->helperErrorHosts().size();
	const size_t exhausted = _ui->unblock()->helperExhaustedHosts().size();
	const bool	 vpn	   = _ui->unblock()->vpnPaused();

	_updateHeroFacts();
	_updateHostCoverage(valid, known);
	_updateEngineFacts(running);
	_updateOrb(running, valid, errors, exhausted, vpn);
	_updateBestFact();
	_updateServiceInfo();
	_updateSimpleRows(running, vpn, valid, known, errors, exhausted);
}

void UiZapretPage::_updateHeroFacts()
{
	// Hero facts mirror the live selectors.
	const std::string active_config	 = jsToCpp<std::string>(_select_config->getSelectedOptionValue());
	const std::string active_version = jsToCpp<std::string>(_select_version_strategy->getSelectedOptionValue());

	setTextIfChanged(_fact_config, _last_fact_config, active_config);
	setTextIfChanged(_fact_version, _last_fact_version, active_version);

	// Autopick "config change" step: the config in use plus its strategy set.
	setTextIfChanged(_ap_config, _last_ap_config, utils::format(Localization::Str{ "str_pick_config_current" }(), active_config, active_version));
}

void UiZapretPage::_updateHostCoverage(size_t valid, size_t known)
{
	// Host coverage: live / known.
	const std::string hosts = utils::format("{}|{}", valid, known);
	if (hosts != _last_hosts)
	{
		_last_hosts = hosts;
		if (_metric_hosts_valid.valid())
		{
			_metric_hosts_valid.html("");
			_metric_hosts_valid.text(std::to_string(valid));
		}
		if (_metric_hosts_total.valid())
		{
			_metric_hosts_total.html("");
			_metric_hosts_total.text(known > 0 ? utils::format(Localization::Str{ "str_zapret_metric_hosts_alive" }(), known) : std::string{});
		}
	}
}

void UiZapretPage::_updateEngineFacts(bool running)
{
	setTextIfChanged(_metric_engine, _last_engine, running ? _technologyName(_technology) : std::string{ "—" });

	if (auto uptime = _ui->unblock()->zapretUptime())
		setTextIfChanged(_metric_uptime, _last_uptime, formatUptime(*uptime));
	else
		setTextIfChanged(_metric_uptime, _last_uptime, "—");
}

void UiZapretPage::_updateOrb(bool running, size_t valid, size_t errors, size_t exhausted, bool vpn)
{
	// Effectiveness orb: share of judged hosts that work.
	const size_t judged	 = valid + errors + exhausted;
	const int	 percent = judged != 0 ? static_cast<int>((valid * 100 + judged / 2) / judged) : 0;

	// Effectiveness orb thresholds (percent of judged hosts that work).
	constexpr int c_orb_ok_percent{ 80 };
	constexpr int c_orb_weak_percent{ 50 };

	std::string state_text;
	std::string state_class;
	if (vpn)
	{
		state_text	= Localization::Str{ "str_orb_state_paused" }();
		state_class = "warn";
	}
	else if (!running)
	{
		state_text	= Localization::Str{ "str_orb_state_none" }();
		state_class = "off";
	}
	else if (judged == 0)
	{
		state_text	= Localization::Str{ "str_orb_state_none" }();
		state_class = "off";
	}
	else if (percent >= c_orb_ok_percent)
	{
		state_text	= Localization::Str{ "str_orb_state_ok" }();
		state_class = "ok";
	}
	else if (percent >= c_orb_weak_percent)
	{
		state_text	= Localization::Str{ "str_orb_state_weak" }();
		state_class = "warn";
	}
	else
	{
		state_text	= Localization::Str{ "str_orb_state_bad" }();
		state_class = "bad";
	}

	_orb->set(percent, state_text, state_class);
}

void UiZapretPage::_updateBestFact()
{
	// "Best in use" fact: the top rung of the Lua strategy ladder.
	constexpr double c_bytes_per_kib{ 1024.0 };
	std::string		 best = Localization::Str{ "str_zapret_nodata" }();
	if (auto ladder = _ui->unblock()->zapretLadder(); !ladder.empty())
	{
		const auto& [name, rating] =
			*std::ranges::max_element(ladder, [](const auto& a, const auto& b) { return a.second.weight < b.second.weight; });
		best = rating.speed > 0.0 ? utils::format(
										"{} · w={:.2f} · v={:.1f} {}",
										name,
										rating.weight,
										rating.speed / c_bytes_per_kib,
										Localization::Str{ "str_zapret_kbps" }()
									)
								  : utils::format("{} · w={:.2f}", name, rating.weight);
	}
	setTextIfChanged(_fact_best, _last_fact_best, best);
}

void UiZapretPage::_updateServiceInfo()
{
	// "Служба и драйвер" card: real service/binary/driver/report values.
	const std::string service_name{ toStringView(_technology) };
	setTextIfChanged(_svc_info_service, _last_svc_info, service_name + " · " + Localization::Str{ "str_service_info_wrapper" }());

	const bool		  is_zapret1 = _technology == Technology::Zapret1;
	const std::string binary	 = (Core::get().binariesPath() / (is_zapret1 ? "winws.exe" : "winws2.exe")).string();
	setTextIfChanged(_svc_info_binary, _last_binary_info, binary);

	const bool driver_present = std::filesystem::exists(Core::get().binariesPath() / "WinDivert64.sys");
	setTextIfChanged(
		_svc_info_driver,
		_last_driver_info,
		std::string{ "WinDivert64.sys · " }
			+ Localization::Str{ driver_present ? "str_service_info_driver_present" : "str_service_info_driver_missing" }()
	);

	std::string report = Localization::Str{ "str_service_info_report_none" }();
	if (_ui->unblock()->hasServiceReport())
	{
		const auto r = _ui->unblock()->lastServiceReport();
		report		 = r.service;
		if (const auto nl = r.verdict.find('\n'); nl != std::string::npos)
			report += " · " + r.verdict.substr(0, nl);
	}
	setTextIfChanged(_svc_info_report, _last_report_info, report);
}

void UiZapretPage::_updateSimpleRows(bool running, bool vpn, size_t valid, size_t known, size_t errors, size_t exhausted)
{
	// Simple-mode hero status rows (s-only).
	const auto stats = _ui->unblock()->helperStats();

	// Title and desc are cached per row: this runs from a per-tick update, so a
	// DOM write must only happen when the text really changed.
	const auto set_row = [](ui::dom::Element& row,
							ui::dom::Element& title,
							std::string&	  cache_title,
							ui::dom::Element& desc,
							std::string&	  cache_desc,
							pcstr			  state,
							std::string		  t,
							std::string		  d)
	{
		if (row.valid())
			row.removeClass("ok").removeClass("warn").removeClass("bad").addClass(state);

		setTextIfChanged(title, cache_title, std::move(t));
		setTextIfChanged(desc, cache_desc, std::move(d));
	};

	// A VPN tunnel stops the engine on purpose and it comes back on its own:
	// show a pause (warn), not the stopped / red state.
	if (vpn)
		set_row(
			_s_engine,
			_s_engine_t,
			_last_s_engine_t,
			_s_engine_d,
			_last_s_engine_d,
			"warn",
			Localization::Str{ "str_simple_engine_paused_title" }(),
			Localization::Str{ "str_simple_engine_paused_desc" }()
		);
	else
		set_row(
			_s_engine,
			_s_engine_t,
			_last_s_engine_t,
			_s_engine_d,
			_last_s_engine_d,
			running ? "ok" : "bad",
			Localization::Str{ running ? "str_simple_engine_ok_title" : "str_simple_engine_off_title" }(),
			running ? Localization::Str{ "str_simple_engine_ok_desc", valid, known }() : Localization::Str{ "str_simple_engine_off_desc" }()
		);

	// While the tunnel holds the engine the helper has nothing to probe.
	const bool helper_ok = stats.known > 0 || valid > 0 || errors > 0 || exhausted > 0;
	if (vpn)
		set_row(
			_s_helper,
			_s_helper_t,
			_last_s_helper_t,
			_s_helper_d,
			_last_s_helper_d,
			"warn",
			Localization::Str{ "str_simple_helper_paused_title" }(),
			Localization::Str{ "str_simple_helper_paused_desc" }()
		);
	else
		set_row(
			_s_helper,
			_s_helper_t,
			_last_s_helper_t,
			_s_helper_d,
			_last_s_helper_d,
			helper_ok ? "ok" : "warn",
			Localization::Str{ helper_ok ? "str_simple_helper_ok_title" : "str_simple_helper_off_title" }(),
			Localization::Str{ helper_ok ? "str_simple_helper_ok_desc" : "str_simple_helper_off_desc" }()
		);

	const bool dns_ok = _ui->unblock()->dnsProxy().isRun();
	set_row(
		_s_dns,
		_s_dns_t,
		_last_s_dns_t,
		_s_dns_d,
		_last_s_dns_d,
		dns_ok ? "ok" : "warn",
		Localization::Str{ dns_ok ? "str_simple_dns_on_title" : "str_simple_dns_off_title" }(),
		Localization::Str{ dns_ok ? "str_simple_dns_on_desc" : "str_simple_dns_off_desc" }()
	);
}

void UiZapretPage::_pushSpark()
{
	if (!_spark->isCreate())
		return;

	// zapretRateBps is bytes/sec; the chart plots Mbps.
	constexpr double c_bits_per_mbit{ 1'000'000.0 };

	const auto rate = _ui->unblock()->zapretRateBps();
	_spark->push(static_cast<double>(rate.down) * 8.0 / c_bits_per_mbit, static_cast<double>(rate.up) * 8.0 / c_bits_per_mbit);
	_spark->setPing(_ui->unblock()->zapretPingMs());
}

bool UiZapretPage::_hasBypassTargets() const
{
	return _ui->unblock()->hasOptionalStrategies() || !_list_custom_hosts->items().empty() || !_list_custom_ip_set->items().empty();
}

bool UiZapretPage::_requireBypassTargets()
{
	if (_hasBypassTargets())
		return true;

	_window_no_bypass_targets->show();
	return false;
}

void UiZapretPage::_startWithTechnologyCheck(std::function<void()>&& proceed)
{
	const Technology other = _technology == Technology::Zapret1 ? Technology::Zapret2 : Technology::Zapret1;

	if (!_ui->unblock()->isRun(other))
	{
		proceed();
		return;
	}

	_window_warning_technology_busy->setDescription(
		Localization::Str{ "str_window_warning_technology_busy_description", _technologyName(other), _technologyName(_technology) }()
	);
	_window_warning_technology_busy->show();
	_window_warning_technology_busy->addEventYesNo(
		[proceed = std::move(proceed), this](JSArgs args)
		{
			_window_warning_technology_busy->hide();

			if (jsToCpp<bool>(args[0]))
				proceed();

			return true;
		}
	);
}

void UiZapretPage::_clickStartService()
{
	if (_engine_progress_active || _pick_active.load())
		return;

	if (!_requireBypassTargets())
		return;

	if (auto config = _ui->userConfig()->parameterSection<std::string>(_rememberSection(), "config"))
	{
		auto& strategy_list = _ui->unblock()->getStrategiesList(_technology);
		if (!std::ranges::contains(strategy_list, config.value()))
		{
			Debug::warning("config[{}] The specified strategy does not exist from the user's settings!", config.value());

			_ui->userConfig()->writeSectionParameter(_rememberSection(), "config", "");

			_select_config->setSelectedOptionValue(strategy_list[0]);
		}
	}

	_startWithTechnologyCheck([this] { _startServiceFromConfig(); });
}

void UiZapretPage::_initAutopick()
{
	_pick_status = ui::dom::querySelector("#zapret_pick_status");
	_ap_step1	 = ui::dom::querySelector("#ap-step-1");
	_ap_step2	 = ui::dom::querySelector("#ap-step-2");
	_ap_config	 = ui::dom::querySelector("#ap-config");
	_ap_counters = ui::dom::querySelector("#ap-counters");
	_ap_fill	 = ui::dom::querySelector("#ap-fill");
	_ap_verdict	 = ui::dom::querySelector("#ap-verdict");
	_ap_expected = ui::dom::querySelector("#ap-expected");

	_run_auto_config_zapret->create("#autopick-card .card-head", "str_b_run_auto_config_zapret");
	_run_auto_config_zapret->setIcon(
		R"(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M12 3v3M12 18v3M3 12h3M18 12h3"/><circle cx="12" cy="12" r="4.5"/></svg>)"
	);
	_run_auto_config_zapret->addTutorialStep("str_tour_auto_config_title", "str_tour_auto_config_description", 2);
	_run_auto_config_zapret->addEventClick(
		[this](JSArgs)
		{
			_autoStart();
			return false;
		}
	);

	_cancel_auto_config->create("#autopick-card .card-head", "str_b_cancel_auto_config_zapret");
	_cancel_auto_config->addModifier("ghost");
	_cancel_auto_config->addEventClick(
		[this](JSArgs)
		{
			if (!_pick_active.load())
				return false;

			_automatically_strategy_cancel.store(true);
			_ui->unblock()->testingDomainCancel();
			return false;
		}
	);
	_cancel_auto_config->hide();

	refreshExpectedHosts();

	// Initial hint text (the element is not a .text hook: C++ owns its value).
	if (_ap_verdict.valid())
		_ap_verdict.text(Localization::Str{ "str_pick_verdict_idle" }());
}

void UiZapretPage::refreshExpectedHosts()
{
	if (!_ap_expected.valid())
		return;

	// Empty set = nothing to probe (no service enabled): the mock's honest
	// "no data" instead of a misleading 0, and _autoStart refuses to start.
	const size_t hosts = _expectedHosts();
	_ap_expected.text(hosts > 0 ? std::to_string(hosts) : Localization::Str{ "str_zapret_nodata" }());
}

std::unordered_set<std::string> UiZapretPage::_expectedHostSet() const
{
	const auto hosts = _ui->unblock()->testHostNames();
	return std::unordered_set<std::string>{ hosts.begin(), hosts.end() };
}

size_t UiZapretPage::_expectedHosts() const
{
	// Bare hostnames of the current domain_test set. The passive round judges
	// distinct hosts (it builds an unordered_set), so dedupe here too: the
	// progress denominator must equal what the run counts, or a host shared by
	// two service lists would keep the bar from reaching 100%.
	return _expectedHostSet().size();
}

void UiZapretPage::_autoStart()
{
	if (!_requireBypassTargets())
		return;

	if (_pick_active.load())
		return;

	// Nothing to try: the scan does not start on an empty host list.
	const size_t expected = _expectedHosts();
	if (expected == 0)
	{
		_window_no_bypass_targets->show();
		return;
	}

	_startWithTechnologyCheck([this, expected] { _runAutoPick(expected); });
}

void UiZapretPage::_armAutoPickCard(size_t expected)
{
	// UI thread: arm the card, then run the loop off-thread. The two stages are
	// the runner's real mechanics: it switches the config (iteration) and then
	// collects verdicts on live traffic (progress).
	_automatically_strategy_cancel.store(false);
	_pick_active.store(true);
	_pick_expected_hosts = _expectedHostSet();
	_pick_expected_count = expected;
	if (_ap_expected.valid())
		_ap_expected.text(std::to_string(expected));

	setStep(_ap_step1, "run");
	setStep(_ap_step2, "wait");
	if (_ap_counters.valid())
		_ap_counters.text("—");
	if (_ap_fill.valid())
		_ap_fill.style("width", "0%");
	if (_ap_verdict.valid())
	{
		_ap_verdict.removeClass("ok").removeClass("bad");
		_ap_verdict.text(Localization::Str{ "str_pick_running" }());
	}
	if (_pick_status.valid())
	{
		_pick_status.removeClass("mute").addClass("warn");
		_pick_status.text(Localization::Str{ "str_pick_status_run" }());
	}

	_run_auto_config_zapret->setEnabled(false);
	_cancel_auto_config->show();
}

void UiZapretPage::_runAutoPick(size_t expected)
{
	_armAutoPickCard(expected);

	Core::get().addTask(
		[this]
		{
			const auto		 start_version		= jsToCpp<std::string>(_select_version_strategy->getSelectedOptionValue());
			const Technology started_technology = _technology;

			AutoStrategyRunner runner{ *_ui->unblock() };

			AutoStrategyRunner::Callbacks callbacks{};

			callbacks.cancelled = [this] { return _automatically_strategy_cancel.load(); };

			callbacks.progress = [this] { _pickOnProgress(); };

			callbacks.iteration = [this, started_technology](std::string_view version, bool changed)
			{ _pickOnIteration(version, changed, started_technology); };

			callbacks.finished = [this](const AutoStrategyResult& result) { _pickOnFinished(result); };

			runner.run(_technology, start_version, callbacks);
		}
	);
}

void UiZapretPage::_pickOnProgress()
{
	// Verdicts are arriving on live traffic: the probe stage is up. The verdict
	// line keeps the card's own running hint; the steps and counters carry the
	// live state instead of the old modal description.
	setStep(_ap_step1, "done");
	setStep(_ap_step2, "run");
}

void UiZapretPage::_pickOnIteration(std::string_view version, bool changed, Technology started_technology)
{
	// A mid-run engine switch is blocked; if it still happened, do not write
	// the version into the other engine's section.
	if (changed && _technology == started_technology)
	{
		_select_version_strategy->setSelectedOptionValue(std::string{ version });
		_ui->userConfig()->writeSectionParameter(_rememberSection(), "version_strategy", std::string{ version });
	}

	// The engine may have switched to another fake profile (Zapret1): persist
	// it and reflect it in the selector.
	_syncFakeProfile();

	// A fresh config: back to stage 0. The config/set line is owned by
	// _updateMetrics, so nothing is written here.
	setStep(_ap_step1, "run");
	setStep(_ap_step2, "wait");
	if (_ap_fill.valid())
		_ap_fill.style("width", "0%");
}

void UiZapretPage::_pickOnWon(const AutoStrategyResult& result)
{
	_ui->userConfig()->writeSectionParameter(_rememberSection(), "config", result.strategy);

	setStep(_ap_step1, "done");
	setStep(_ap_step2, "done");
	if (_ap_verdict.valid())
	{
		_ap_verdict.removeClass("bad").addClass("ok");
		_ap_verdict.text(Localization::Str{ "str_pick_verdict_won", result.strategy, result.version }());
	}
	if (_pick_status.valid())
	{
		_pick_status.removeClass("warn").addClass("ok");
		_pick_status.text(Localization::Str{ "str_pick_status_done" }());
	}

	const auto description =
		_technology == Technology::Zapret1
			? Localization::Str{ "str_window_continue_select_strategy_description_zapret1", result.strategy, result.version, result.fake_key }()
			: Localization::Str{ "str_window_continue_select_strategy_description", result.strategy, result.version }();

	_window_continue_select_strategy->setDescription(description);
	_window_continue_select_strategy->show();
}

void UiZapretPage::_pickOnFailed()
{
	setStep(_ap_step2, "error");
	if (_ap_verdict.valid())
	{
		_ap_verdict.removeClass("ok").addClass("bad");
		_ap_verdict.text(Localization::Str{ "str_pick_verdict_fail" }());
	}
	if (_pick_status.valid())
		_pick_status.text(Localization::Str{ "str_pick_status_fail" }());

	_window_configuration_selection_error->show();
	_window_configuration_selection_error->addEventOk(
		[this](JSArgs)
		{
			_window_configuration_selection_error->hide();
			Core::get().addTask([this] { _ui->unblock()->removeService(); });
			return true;
		}
	);
}

void UiZapretPage::_pickOnCancelled()
{
	if (_ap_verdict.valid())
		_ap_verdict.text(Localization::Str{ "str_pick_verdict_cancelled" }());
	if (_pick_status.valid())
		_pick_status.text(Localization::Str{ "str_pick_status_cancelled" }());
}

void UiZapretPage::_pickOnFinished(const AutoStrategyResult& result)
{
	if (result.won)
		_pickOnWon(result);
	else if (!result.cancelled)
		_pickOnFailed();
	else
		_pickOnCancelled();

	_buttonUpdate();

	_automatically_strategy_cancel.store(false);
	_pick_active.store(false);
	_run_auto_config_zapret->setEnabled(true);
	_cancel_auto_config->hide();
}

void UiZapretPage::_syncPickCounters()
{
	if (!_pick_active.load())
		return;

	// Counts are over the expected host list the round actually judges, not
	// every host the helper has ever seen: the probe card must agree with
	// "Ожидаемые хосты" and not run past it with hosts from live traffic.
	const auto in_expected = [this](const std::string& host) { return _pick_expected_hosts.contains(host); };

	const auto valid =
		static_cast<size_t>(std::ranges::count_if(_ui->unblock()->helperValidHosts(), [&](const auto& kv) { return in_expected(kv.first); }));
	const auto checking = static_cast<size_t>(std::ranges::count_if(_ui->unblock()->helperCheckingHosts(), in_expected));
	const auto errors =
		static_cast<size_t>(std::ranges::count_if(_ui->unblock()->helperErrorHosts(), [&](const auto& kv) { return in_expected(kv.first); }));
	const auto exhausted =
		static_cast<size_t>(std::ranges::count_if(_ui->unblock()->helperExhaustedHosts(), [&](const auto& kv) { return in_expected(kv.first); }));

	if (_ap_counters.valid())
		_ap_counters.text(utils::format(Localization::Str{ "str_pick_counters" }(), valid, checking, errors, exhausted));

	if (_ap_fill.valid() && _pick_expected_count > 0)
	{
		const size_t judged = valid + errors + exhausted;
		const double pct	= std::min(100.0, static_cast<double>(judged) / static_cast<double>(_pick_expected_count) * 100.0);
		_ap_fill.style("width", utils::format("{:.0f}%", pct));
	}
}

void UiZapretPage::_startServiceFromConfig()
{
	// A VPN tunnel pauses the engine by design (the helper brings it back on
	// its own), and startService is a no-op while the tunnel is up. A click is
	// then a restart: run the same stop/start path, and when the tunnel is
	// still up the engine simply stays paused - the hero and the top pill show
	// that state, so the click never looks like a failed start.
	const bool paused = _ui->unblock()->vpnPaused();

	_engineProgressBegin(paused ? ProgressOp::Restart : ProgressOp::Start);

	Core::get().addTask(
		[this]
		{
			// Completion net: a start that reports nothing (the service was
			// already up) or throws must still end the in-card progress.
			auto complete_guard = scopeExit([this] { _engine_runner.complete(); });

			_ui->unblock()->changeStrategy(_technology, jsToCpp(_select_config->getSelectedOptionValue()));

			_ui->unblock()->startService(_technology);

			_buttonUpdate();
		}
	);
}

void UiZapretPage::_initTestingWindow()
{
	_window_wait_testing->create(Localization::Str{ "str_please_wait" }, "str_secondary_window_description_wait_domain");
	_window_wait_testing->setType(SecondaryWindow::Type::Wait);

	_list_host->create("#" + std::string{ _window_wait_testing->name() } + " .description", "str_h2_verified_domains");

	_window_wait_testing->addEventCancel(
		[this](JSArgs)
		{
			_ui->unblock()->testingDomainCancel();
			_domain_testing_cancel.store(true);
			return false;
		}
	);

	_window_info_testing->create(Localization::Str{ "str_window_info_testing" }, "str_secondary_window_description_info_domain");
	_window_info_testing->setType(SecondaryWindow::Type::OK);

	_window_info_testing->addEventOk(
		[this](JSArgs)
		{
			_window_info_testing->hide();
			_list_host_info->clear();
			return false;
		}
	);

	_list_host_info->create("#" + std::string{ _window_info_testing->name() } + " .description", "");
}

void UiZapretPage::_testingServiceDomains()
{
	_window_wait_testing->show();

	const Core::TaskId testTask = Core::get().addTask(
		[this]
		{
			_ui->unblock()->testingDomain(
				[this](std::string_view url, bool state)
				{
					_list_host->createLiSuccess(url, state);
					_list_host_info->createLiSuccess(url, state);
				},
				false
			);
		}
	);

	Core::get().taskComplete(
		testTask,
		[this]
		{
			_window_wait_testing->hide();
			_list_host->clear();

			if (!_domain_testing_cancel.load())
			{
				_list_host_info->setTitle(Localization::Str{ "str_window_title_info_result", _ui->unblock()->domainSuccessRate() }());

				_window_info_testing->show();
				return;
			}

			_list_host_info->clear();

			_domain_testing_cancel.store(false);
		}
	);
}
