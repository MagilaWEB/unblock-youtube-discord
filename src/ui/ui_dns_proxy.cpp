module;

#include "../core/macros.hpp"

module ui;

import std;
import common.dns_config;
import core;
import core.debug;
import core.localization;
import core.service;
import core.service_diagnostics;
import core.timer;
import core.utils;
import dom;
import dom.utils_saucer;
import ui.widget_background_tasks;
import ui.widget_button;
import ui.widget_dns_servers;
import ui.widget_progress;
import ui.widget_secondary_window;
import ui.widget_status;
import unblock.dns_proxy;

UiDnsProxy::UiDnsProxy(std::shared_ptr<Ui> ui, DnsProxy& dns_proxy) : _ui(std::move(ui)), _dns_proxy(dns_proxy)
{
}

void UiDnsProxy::initialize()
{
	_window_test_result->create(Localization::Str{ "str_window_test_upstream_title" }, "");
	_window_test_result->setType(SecondaryWindow::Type::OK);
	_window_test_result->addEventOk(
		[this](JSArgs)
		{
			_window_test_result->hide();
			return false;
		}
	);

	// First-run consent: the app asks once before it starts touching the system
	// DNS. The answer is remembered by its own key, kept apart from the live
	// state, which is never persisted.
	_window_enable_dns_proxy->create(Localization::Str{ "str_warning" }, "str_window_enable_dns_proxy_description");
	_window_enable_dns_proxy->setType(SecondaryWindow::Type::YesNo);
	_window_enable_dns_proxy->addEventYesNo(
		[this](JSArgs args)
		{
			_window_enable_dns_proxy->hide();
			_ui->userConfig()->writeSectionParameter("DNS", "consent", "true");
			setEnabled(jsToCpp<bool>(args[0]));
			return false;
		}
	);

	// Header toggle: the enable switch lives in the view head (concept), the
	// label mirrors the live service state.
	_dns_toggle->create("#dns_toggle_body", "str_b_dns_enable");
	_dns_toggle->addModifier("primary");
	_dns_toggle->addTutorialStep("str_tour_dns_proxy_title", "str_tour_dns_proxy_description", 17);
	_dns_toggle->addEventClick(
		[this](JSArgs)
		{
			setEnabled(!_dns_proxy.isRun());
			return false;
		}
	);

	_pill	   = ui::dom::querySelector("#dns_state_pill");
	_pill_text = ui::dom::querySelector("#dns_state_pill_text");
	_kv_q	   = ui::dom::querySelector("#dns_q");
	_kv_cache  = ui::dom::querySelector("#dns_cache");
	_kv_err	   = ui::dom::querySelector("#dns_err");

	// No separate status line: the header pill shows the running state and the
	// counters card shows the numbers. A service-report issue surfaces in the
	// progress panel's error row (with its own report button) only while the
	// problem is live.
	_initProgress();

	// Upstream list: mock rows with a priority number, the address, a DoH/DoT/IP
	// badge and a remove button, plus the add row.
	_upstreams->create("#dns_servers_body");
	_upstreams->addTutorialStep("str_tour_dns_servers_title", "str_tour_dns_servers_description", 18);
	_upstreams->setValidator([](const std::string& value) { return isValidUpstreamAddress(trimConfigLine(value)); });
	_upstreams->addEventChange(
		[this](JSArgs)
		{
			_collectUpstreams();
			_applyUpstreams();
			return false;
		}
	);

	// Shared bootstrap: plain DNS used only to resolve the hostname of
	// DoH/DoT upstreams. Editable in case the ISP blocks the defaults.
	std::string				 bootstrap_csv;
	std::vector<std::string> bootstrap = DnsProxy::defaultBootstrap();
	if (auto cfg = _ui->userConfig()->parameterSection<std::string>("DNS", "bootstrap"))
		if (auto parsed = parseBootstrapList(trimConfigLine(cfg.value())))
			if (!parsed->empty())
				bootstrap = std::move(*parsed);
	for (const auto& b : bootstrap)
		bootstrap_csv += (bootstrap_csv.empty() ? "" : ",") + b;
	_dns_proxy.setBootstrap(bootstrap);

	_bootstrap_field = ui::dom::create("input");
	_bootstrap_field.addClass("field").addClass("show").setAttr("type", "text");
	_bootstrap_field.setAttr("placeholder", Localization::Str{ "str_dns_bootstrap_placeholder" }());
	_bootstrap_field.setAttr("value", bootstrap_csv);
	if (auto host = ui::dom::querySelector("#dns_bootstrap_body"); host.valid())
		host.append(_bootstrap_field);
	_bootstrap_field.on(
		ui::dom::Event::Submit,
		[this](std::string, js::Value value) -> bool
		{
			if (auto parsed = parseBootstrapList(trimConfigLine(value.toString())))
			{
				_dns_proxy.setBootstrap(std::move(*parsed));
				_collectUpstreams();
				_applyUpstreams();
			}
			return false;
		},
		"dns_bootstrap"
	);

	// Upstream exchange timeout (seconds): a real setting, editable in place.
	// Private resolvers stall now and then, so it is tunable without a rebuild.
	std::uint32_t timeout_sec = DnsProxy::defaultTimeout() / 1'000;
	if (const auto cfg = _ui->userConfig()->parameterSection<std::uint32_t>("DNS", "timeout"); cfg && *cfg >= 1 && *cfg <= 120)
		timeout_sec = *cfg;
	_dns_proxy.setTimeout(timeout_sec * 1'000);

	_timeout_field = ui::dom::create("input");
	_timeout_field.addClass("field").addClass("show").setAttr("type", "text");
	_timeout_field.value(std::to_string(timeout_sec));
	if (auto host = ui::dom::querySelector("#dns_timeout_body"); host.valid())
		host.append(_timeout_field);
	_timeout_field.on(
		ui::dom::Event::Submit,
		[this](std::string, js::Value value) -> bool
		{
			const std::string text = trimConfigLine(value.toString());

			std::uint32_t seconds{ 0 };
			const auto	  parsed = std::from_chars(text.data(), text.data() + text.size(), seconds);
			const bool	  valid	 = parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && seconds >= 1 && seconds <= 120;

			if (!valid)
			{
				// Out of range or not a number: do not apply, restore the value.
				_timeout_field.value(std::to_string(_dns_proxy.timeout() / 1'000));
				return false;
			}

			_dns_proxy.setTimeout(seconds * 1'000);
			_ui->userConfig()->writeSectionParameter("DNS", "timeout", std::to_string(seconds));
			_timeout_field.value(std::to_string(seconds));
			_applyUpstreams();
			return false;
		},
		"dns_timeout"
	);

	// Server test: a plain field + button in the card (concept).
	_test_field = ui::dom::create("input");
	_test_field.addClass("field").addClass("show").setAttr("type", "text");
	_test_field.setAttr("placeholder", Localization::Str{ "str_dns_test_placeholder" }());
	if (auto host = ui::dom::querySelector("#dns_test_body"); host.valid())
		host.append(_test_field);

	_test_button->create("#dns_test_body", "str_button_test_upstream_title");
	_test_button->addTutorialStep("str_tour_dns_test_title", "str_tour_dns_test_description", 21);
	_test_button->addEventClick(
		[this](JSArgs)
		{
			Core::get().addTask(
				[this]
				{
					// Blocking DOM getter: background task only, never the UI thread.
					const auto value = _test_field.valueStr();
					// Empty or invalid — the field already says so, no window.
					if (value.empty() || !isValidUpstreamAddress(trimConfigLine(value)))
						return;

					_ui->backgroundTasks()->start("dns_proxy_test", "str_task_dns_proxy_test_title");

					std::string output;
					_dns_proxy.testUpstream(value, output);

					_ui->backgroundTasks()->finish("dns_proxy_test");

					_window_test_result->setDescription(Localization::Str{ output.empty() ? std::string{ "—" } : output });
					_window_test_result->show();
				}
			);
			return false;
		}
	);

	_reset_dns->create("#dns_bootstrap_reset", "str_button_reset_defaults_title");
	_reset_dns->addModifier("ghost");
	_reset_dns->addModifier("wide");
	_reset_dns->addEventClick(
		[this](JSArgs)
		{
			// Reset the three DNS parameters to their built-in defaults: seed
			// the proxy, refresh the widgets, persist and apply. The enable
			// switch is left alone — the user asked to reset the settings,
			// not to turn the feature off.
			const auto upstreams = DnsProxy::defaultUpstreams();
			_dns_proxy.setUpstreams(upstreams);
			_dns_proxy.setBootstrap(DnsProxy::defaultBootstrap());
			_dns_proxy.setTimeout(DnsProxy::defaultTimeout());

			_upstreams->setItems(upstreams);

			std::string bootstrap_csv;
			for (const auto& b : DnsProxy::defaultBootstrap())
				bootstrap_csv += (bootstrap_csv.empty() ? "" : ",") + b;
			_bootstrap_field.setAttr("value", bootstrap_csv);
			_timeout_field.value(std::to_string(DnsProxy::defaultTimeout() / 1'000));

			_collectUpstreams();
			_applyUpstreams();
			return false;
		}
	);

	// Restore persisted servers, otherwise the built-in presets.
	std::vector<std::string> items;
	if (auto cfg = _ui->userConfig()->parameterSectionVector("DNS", "upstreams"))
		for (auto& line : cfg.value())
		{
			const std::string item = trimConfigLine(line);
			if (isValidUpstreamAddress(item))
				items.push_back(item);
		}

	if (items.empty())
		items = DnsProxy::defaultUpstreams();

	_upstreams->setItems(std::move(items));

	// Seed the proxy and persist the list.
	_collectUpstreams();

	_refreshStatus();

	// The very first decision is a one-time consent, remembered separately.
	if (!_ui->userConfig()->parameterSection<bool>("DNS", "consent").value_or(false))
	{
		// Older builds kept the decision under "enable": carry it over so an
		// upgrade does not ask again.
		if (_ui->userConfig()->parameterSection<bool>("DNS", "enable"))
			_ui->userConfig()->writeSectionParameter("DNS", "consent", "true");
		else
			_window_enable_dns_proxy->show();
	}
}

void UiDnsProxy::setEnabled(bool state)
{
	// Optimistic: the header toggle and the pill follow the intent until the
	// live service state catches up in _refreshStatus().
	_applyState(state);
}

void UiDnsProxy::_applyState(bool state)
{
	_ui->backgroundTasks()->start("dns_proxy_apply", "str_task_dns_proxy_title");
	_apply_pending = true;

	_dnsProgressBegin(state ? ProgressOp::Start : ProgressOp::Stop);

	Core::get().addTask(
		[this, state]
		{
			_ui->unblock()->setDnsEnabled(state);
			_dns_runner.complete();
			_apply_pending = false;
			_ui->backgroundTasks()->finish("dns_proxy_apply");
		}
	);
}

void UiDnsProxy::_initProgress()
{
	_progress_dns->create("#dns_state_body");
	_progress_dns->addEventReport(
		[this]
		{
			_ui->showServiceReport();
			return true;
		}
	);

	_dns_runner.bind(_dns_proxy.service());
}

void UiDnsProxy::_dnsProgressBegin(ProgressOp op)
{
	_dns_runner.reset();

	_dns_progress_op	 = op;
	_dns_progress_active = true;
	_dns_progress_seq	 = 0;
	_dns_error_row		 = 0;

	_progress_dns->hideError();

	if (op == ProgressOp::Stop)
		_progress_dns->begin(
			std::vector<Localization::Str>{ Localization::Str{ "str_progress_stage_stop" }, Localization::Str{ "str_progress_stage_wait_stop" } }
		);
	else
		_progress_dns->begin(
			std::vector<Localization::Str>{ Localization::Str{ "str_progress_stage_service" },
											Localization::Str{ "str_progress_stage_start" },
											Localization::Str{ "str_progress_stage_wait" } }
		);
}

void UiDnsProxy::_updateProgress()
{
	if (!_progress_dns->isCreate() || !_dns_progress_active)
		return;

	bool				   error{};
	bool				   finished{};
	ServiceProgress::Stage stage{};
	u32					   win32_error{};
	u32					   exit_code{};
	u64					   lived{};
	{
		auto&			st = *_dns_runner.state;
		std::lock_guard lock{ st.mutex };
		if (st.seq == _dns_progress_seq)
			return;

		_dns_progress_seq = st.seq;
		error			  = st.error;
		finished		  = st.finished;
		stage			  = st.stage;
		win32_error		  = st.win32_error;
		exit_code		  = st.win32_exit_code;
		lived			  = st.lived_ms;
	}

	const size_t count = progressStageCount(_dns_progress_op);
	const size_t index = progressStageIndex(stage, _dns_progress_op);

	if (error)
	{
		const size_t failed = index < count ? index : count - 1;
		_progress_dns->setStage(failed, ProgressPanel::StageState::Error);
		_progress_dns->showError(Localization::Str{ "str_progress_error", win32_error, exit_code, lived }());
		_dns_error_row		 = 1;
		_dns_progress_active = false;
		return;
	}

	if (finished)
	{
		for (size_t i = 0; i < count; ++i)
			_progress_dns->setStage(i, ProgressPanel::StageState::Done);
		_progress_dns->finish();
		_dns_progress_active = false;
		return;
	}

	for (size_t i = 0; i < index && i < count; ++i)
		_progress_dns->setStage(i, ProgressPanel::StageState::Done);

	if (index < count)
		_progress_dns->setStage(index, ProgressPanel::StageState::Active);
}

void UiDnsProxy::updateInfoWindow()
{
	_updateProgress();
	LIMIT_UPDATE(Description, 2.F, { _refreshStatus(); })
}

void UiDnsProxy::_collectUpstreams()
{
	std::vector<std::string> upstreams;

	for (auto& item : _upstreams->items())
	{
		const std::string address = trimConfigLine(item);
		if (isValidUpstreamAddress(address))
			upstreams.push_back(address);
	}

	_dns_proxy.setUpstreams(upstreams);
	_ui->userConfig()->writeSectionParameterVector("DNS", "upstreams", upstreams);

	// Persist the shared bootstrap alongside the servers.
	std::string bootstrap_csv;
	for (const auto& b : _dns_proxy.bootstrap())
		bootstrap_csv += (bootstrap_csv.empty() ? "" : ",") + b;
	_ui->userConfig()->writeSectionParameter("DNS", "bootstrap", bootstrap_csv);

	_ui->userConfig()->writeSectionParameter("DNS", "timeout", std::to_string(_dns_proxy.timeout() / 1'000));
}

void UiDnsProxy::_applyUpstreams()
{
	if (!_dns_proxy.isRun())
		return;

	_ui->backgroundTasks()->start("dns_proxy_apply", "str_task_dns_proxy_title");
	_apply_pending = true;
	Core::get().addTask(
		[this]
		{
			_ui->unblock()->runDnsProxy(true);
			_apply_pending = false;
			_ui->backgroundTasks()->finish("dns_proxy_apply");
		}
	);
}

void UiDnsProxy::_refreshStatus()
{
	std::string queries		   = "0";
	std::string cached		   = "0";
	std::string errors		   = "0";
	std::string vpn_paused_raw = "0";

	const std::string status = _dns_proxy.status();
	for (auto row : status | std::views::split('\n'))
	{
		const std::string line{ row.begin(), row.end() };
		if (line.starts_with("queries="))
			queries = line.substr(8);
		else if (line.starts_with("cache_hits="))
			cached = line.substr(11);
		else if (line.starts_with("errors="))
			errors = line.substr(7);
		else if (line.starts_with("vpn_paused="))
			vpn_paused_raw = line.substr(11);
	}

	const bool running = _dns_proxy.isRun();
	const bool issue   = _ui->unblock()->serviceReportCovers("unblock_dns");

	// Counters as kv rows + the read-only timeout row.
	if (_kv_q.valid())
	{
		_kv_q.html("");
		_kv_q.text(queries);
	}
	if (_kv_cache.valid())
	{
		_kv_cache.html("");
		_kv_cache.text(cached);
	}
	if (_kv_err.valid())
	{
		_kv_err.html("");
		_kv_err.text(errors);
	}

	// The service keeps running but steps aside while a VPN tunnel is up.
	const bool vpn_paused = vpn_paused_raw != "0";

	// Header toggle label mirrors the live state (unless a task is in flight).
	if (!_apply_pending.load())
		_dns_toggle->setTitle(Localization::Str{ running ? "str_b_dns_disable" : "str_b_dns_enable" });

	// Short state pill in the head: the running state lives here, not in a
	// separate status line.
	if (_pill.valid())
	{
		_pill.removeClass("ok").removeClass("warn").removeClass("bad");
		if (issue)
			_pill.addClass("bad");
		else if (vpn_paused)
			_pill.addClass("warn");
		else if (running)
			_pill.addClass("ok");
	}
	if (_pill_text.valid())
	{
		const char* state_key = issue	   ? "str_dns_pill_issue"
							  : vpn_paused ? "str_dns_pill_paused"
							  : running	   ? "str_dns_pill_running"
										   : "str_dns_pill_stopped";
		_pill_text.html("");
		_pill_text.text(Localization::Str{ state_key }());
	}

	// One line per variant change: the log narrates what the pill reflects
	// (issue / vpn pause / running / stopped). Counter-only changes stay silent.
	const int variant = issue ? 0 : (vpn_paused ? 1 : (running ? 2 : 3));
	if (variant != _last_variant)
	{
		_last_variant = variant;
		Debug::info("DNS status: variant={} vpn=[{}] service={}", variant, vpn_paused_raw, running ? "running" : "stopped");
	}

	// The failure report stays reachable: a compact error row in the card (its
	// own "send report" button) shown only while a report covers the service.
	// An operation error already using the row is left in place.
	if (issue && _dns_error_row != 2)
	{
		_progress_dns->showError(Localization::Str{ "str_status_dns_issue", _ui->unblock()->lastServiceReport().verdict }());
		_dns_error_row = 2;
	}
	else if (!issue && _dns_error_row == 2)
	{
		_progress_dns->hide();
		_dns_error_row = 0;
	}
}
