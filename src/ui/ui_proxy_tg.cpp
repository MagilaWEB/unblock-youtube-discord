module;

#include "../core/macros.hpp"

module ui;

import std;
import core;
import core.localization;
import core.service;
import core.service_diagnostics;
import core.utils;
import dom;
import dom.utils_saucer;
import ui.widget_button;
import ui.widget_input;
import ui.widget_progress;
import unblock.tg_proxy;

UiProxyTg::UiProxyTg(std::shared_ptr<Ui> ui, TgProxy& tg_proxy) : _ui(std::move(ui)), _tg_proxy(tg_proxy)
{
}

void UiProxyTg::initialize()
{
	_pill	   = ui::dom::querySelector("#tg_state_pill");
	_pill_text = ui::dom::querySelector("#tg_state_pill_text");
	_tg_link   = ui::dom::querySelector("#tg-link");

	_enableProxyTg();
	_enableProxyLinkTg();
	_proxySettings();

	// No separate status line: the card-head pill shows the running state and
	// the toggle says what the click does. A service-report issue surfaces in
	// the progress panel's error row (with its own report button) only while
	// the problem is live.
	_initProgress();

	if (_tg_link.valid())
		_tg_link.setAttr("value", _tg_proxy.link());

	updateStatus();
}

void UiProxyTg::updateStatus()
{
	// Ui::update() ticks every frame even before this tab is built; do not
	// poison the one-shot state caches while the DOM handles are still invalid.
	if (!_pill.valid() || !_pill_text.valid() || !_progress_tg->isCreate())
		return;

	_updateProgress();

	const bool running	 = _tg_proxy.isRun();
	const bool issue	 = _ui->unblock()->serviceReportCovers("TgWsProxy");
	const u64  report_id = issue ? _ui->unblock()->lastServiceReportId() : 0;

	// Short state pill in the card head: the running state lives here, not in
	// a separate status line.
	if (!_pill_initialized || running != _last_running || report_id != _last_report_id)
	{
		_pill_initialized = true;
		_last_running	  = running;
		_last_report_id	  = report_id;

		if (_pill.valid())
		{
			_pill.removeClass("ok").removeClass("warn").removeClass("bad");
			if (issue)
				_pill.addClass("bad");
			else if (running)
				_pill.addClass("ok");
		}
		if (_pill_text.valid())
		{
			_pill_text.html("");
			_pill_text.text(Localization::Str{ issue ? "str_tg_pill_issue" : (running ? "str_tg_pill_on" : "str_tg_pill_off") }());
		}
	}

	// The failure report stays reachable: a compact error row in the card (its
	// own "send report" button) shown only while a report covers the proxy. An
	// operation error already using the row is left in place.
	if (issue && _tg_error_row != 2)
	{
		_progress_tg->showError(Localization::Str{ "str_status_tg_issue", _ui->unblock()->lastServiceReport().verdict }());
		_tg_error_row = 2;
	}
	else if (!issue && _tg_error_row == 2)
	{
		_progress_tg->hide();
		_tg_error_row = 0;
	}

	// The toggle mirrors the live state and is blocked while an op runs.
	if (_proxy_tg_toggle->isCreate())
	{
		_proxy_tg_toggle->setTitle(running ? Localization::Str{ "str_button_proxy_tg_disable" } : Localization::Str{ "str_button_proxy_tg_enable" });
		_proxy_tg_toggle->setEnabled(!_tg_progress_active);
	}
}

void UiProxyTg::_initProgress()
{
	_progress_tg->create("#tg_proxy_progress");
	_progress_tg->addEventReport(
		[this]
		{
			_ui->showServiceReport();
			return true;
		}
	);

	_tg_runner.bind(_tg_proxy.service());
}

void UiProxyTg::_tgProgressBegin(ProgressOp op)
{
	_tg_runner.reset();

	_tg_progress_op		= op;
	_tg_progress_active = true;
	_tg_progress_seq	= 0;
	_tg_error_row		= 0;

	_progress_tg->hideError();

	if (op == ProgressOp::Stop)
		_progress_tg->begin(
			std::vector<Localization::Str>{ Localization::Str{ "str_progress_stage_stop" }, Localization::Str{ "str_progress_stage_wait_stop" } }
		);
	else if (op == ProgressOp::Restart)
		_progress_tg->begin(
			std::vector<Localization::Str>{ Localization::Str{ "str_progress_stage_stop" }, Localization::Str{ "str_progress_stage_start" } }
		);
	else
		_progress_tg->begin(
			std::vector<Localization::Str>{ Localization::Str{ "str_progress_stage_service" },
											Localization::Str{ "str_progress_stage_start" },
											Localization::Str{ "str_progress_stage_wait" } }
		);
}

void UiProxyTg::_updateProgress()
{
	if (!_progress_tg->isCreate() || !_tg_progress_active)
		return;

	bool				   error{};
	bool				   finished{};
	ServiceProgress::Stage stage{};
	u32					   win32_error{};
	u32					   exit_code{};
	u64					   lived{};
	{
		auto&			st = *_tg_runner.state;
		std::lock_guard lock{ st.mutex };
		if (st.seq == _tg_progress_seq)
			return;

		_tg_progress_seq = st.seq;
		error			 = st.error;
		finished		 = st.finished;
		stage			 = st.stage;
		win32_error		 = st.win32_error;
		exit_code		 = st.win32_exit_code;
		lived			 = st.lived_ms;
	}

	const size_t count = progressStageCount(_tg_progress_op);
	const size_t index = progressStageIndex(stage, _tg_progress_op);

	if (error)
	{
		const size_t failed = index < count ? index : count - 1;
		_progress_tg->setStage(failed, ProgressPanel::StageState::Error);
		_progress_tg->showError(Localization::Str{ "str_progress_error", win32_error, exit_code, lived }());
		_tg_error_row		= 1;
		_tg_progress_active = false;
		return;
	}

	if (finished)
	{
		for (size_t i = 0; i < count; ++i)
			_progress_tg->setStage(i, ProgressPanel::StageState::Done);
		_progress_tg->finish();
		_tg_progress_active = false;
		return;
	}

	for (size_t i = 0; i < index && i < count; ++i)
		_progress_tg->setStage(i, ProgressPanel::StageState::Done);

	if (index < count)
		_progress_tg->setStage(index, ProgressPanel::StageState::Active);
}

void UiProxyTg::_enableProxyTg()
{
	// A button, not a checkbox: the label says what the click will do, and the
	// start/stop progress shows in the card.
	_proxy_tg_toggle->create("#tg_proxy_actions", "str_button_proxy_tg_enable");
	_proxy_tg_toggle->addModifier("primary");
	_proxy_tg_toggle->addTutorialStep("str_tour_proxy_tg_title", "str_tour_proxy_tg_description", 22);
	_proxy_tg_toggle->addEventClick(
		[this](JSArgs)
		{
			if (_tg_progress_active)
				return false;

			const bool state = !_tg_proxy.isRun();
			_tgProgressBegin(state ? ProgressOp::Start : ProgressOp::Stop);
			Core::get().addTask(
				[this, state]
				{
					_ui->unblock()->runTgProxy(state);
					_tg_runner.complete();
				}
			);
			return false;
		}
	);
}

void UiProxyTg::_enableProxyLinkTg()
{
	_proxy_link_tg->create("#tg_proxy_actions", "str_button_proxy_link_tg_title");
	_proxy_link_tg->addModifier("ghost");
	_proxy_link_tg->addTutorialStep("str_tour_proxy_link_title", "str_tour_proxy_link_description", 23);

	_proxy_link_tg->addEventClick(
		[this](JSArgs)
		{
			_tg_proxy.linkRun();
			return false;
		}
	);

	// Fallback for setups where the tg:// handoff does not open Telegram
	// (for example a Store build, or no registered handler): copy the link so
	// the user can paste it into Telegram's Saved Messages and tap it.
	_proxy_link_tg_copy->create("#tg_proxy_actions", "str_button_proxy_copy_link_tg_title");
	_proxy_link_tg_copy->addModifier("ghost");
	_proxy_link_tg_copy->addTutorialStep("str_tour_proxy_copy_title", "str_tour_proxy_copy_description", 24);
	_proxy_link_tg_copy->addEventClick(
		[this](JSArgs)
		{
			_tg_proxy.copyLink();
			return false;
		}
	);
}

std::string UiProxyTg::_settingValue(std::string_view key, std::string_view default_value)
{
	if (auto result = _ui->userConfig()->parameterSection<std::string>("TG_WS_PROXY", std::string{ key }))
		return result.value();

	return std::string{ default_value };
}

void UiProxyTg::_proxySettings()
{
	auto host	 = _settingValue("host", _tg_proxy.host());
	auto port	 = _settingValue("port", _tg_proxy.port());
	auto cfproxy = _settingValue("cfproxy_worker_domain", _tg_proxy.cfproxyDomain());
	auto dc_ip	 = _tg_proxy.dcIp();

	std::array<std::string, 4> dc_settings;
	for (const auto& [i, ip] : std::views::enumerate(dc_ip))
		dc_settings[i] = _settingValue(utils::format("dc_ip_{}", i + 1), ip);

	_proxy_tg_host->create(
		"#tg_settings_body",
		Input::Types::ip,
		JSValue{ host.c_str() },
		Localization::Str{ "str_tg_host" },
		Localization::Str{ "str_proxy_tg_host_description", TgProxy::defaultHost() }
	);
	_proxy_tg_host->addTutorialStep("str_tour_proxy_settings_title", "str_tour_proxy_settings_description", 25);
	_proxy_tg_port->create(
		"#tg_settings_body",
		Input::Types::port,
		JSValue{ port.c_str() },
		Localization::Str{ "str_tg_port" },
		Localization::Str{ "str_proxy_tg_port_description", TgProxy::defaultPort() }
	);
	_proxy_tg_dc_ip_1->create(
		"#tg_settings_body",
		Input::Types::ip,
		JSValue{ dc_settings[0].c_str() },
		Localization::Str{ "str_tg_dc_ip", 1 },
		Localization::Str{ "str_proxy_tg_dc_ip_1_description" }
	);
	_proxy_tg_dc_ip_2->create(
		"#tg_settings_body",
		Input::Types::ip,
		JSValue{ dc_settings[1].c_str() },
		Localization::Str{ "str_tg_dc_ip", 2 },
		Localization::Str{ "str_proxy_tg_dc_ip_2_description" }
	);
	_proxy_tg_dc_ip_3->create(
		"#tg_settings_body",
		Input::Types::ip,
		JSValue{ dc_settings[2].c_str() },
		Localization::Str{ "str_tg_dc_ip", 3 },
		Localization::Str{ "str_proxy_tg_dc_ip_3_description" }
	);
	_proxy_tg_dc_ip_4->create(
		"#tg_settings_body",
		Input::Types::ip,
		JSValue{ dc_settings[3].c_str() },
		Localization::Str{ "str_tg_dc_ip", 4 },
		Localization::Str{ "str_proxy_tg_dc_ip_4_description" }
	);

	_tg_proxy.setParams(host, port, dc_settings, cfproxy);

	_proxy_tg_apply->create("#tg_settings_actions", "str_b_proxy_tg_apply");
	_proxy_tg_apply->addTutorialStep("str_tour_proxy_apply_title", "str_tour_proxy_apply_description", 26);
	_proxy_tg_apply->addEventClick(
		[this](JSArgs)
		{
			_applyProxySettings();
			return false;
		}
	);

	// Reset the proxy settings to the built-in defaults. Like the DNS page,
	// the enable switch is not touched, and the service is restarted only when
	// it is already running (otherwise the reset would silently start it).
	_reset_tg->create("#tg_settings_actions", "str_button_reset_defaults_title");
	_reset_tg->addModifier("ghost");
	_reset_tg->addEventClick(
		[this](JSArgs)
		{
			_proxy_tg_host->setValue(JSValue{ TgProxy::defaultHost() });
			_proxy_tg_port->setValue(JSValue{ TgProxy::defaultPort() });
			const auto dc_ip = TgProxy::defaultDcIp();
			_proxy_tg_dc_ip_1->setValue(JSValue{ dc_ip[0] });
			_proxy_tg_dc_ip_2->setValue(JSValue{ dc_ip[1] });
			_proxy_tg_dc_ip_3->setValue(JSValue{ dc_ip[2] });
			_proxy_tg_dc_ip_4->setValue(JSValue{ dc_ip[3] });

			const bool running = _tg_proxy.isRun();
			if (running && !_tg_progress_active)
				_tgProgressBegin(ProgressOp::Restart);

			Core::get().addTask(
				[this, running]
				{
					if (running)
						_ui->unblock()->runTgProxy(false);

					_saveProxySettings();

					if (running)
						_ui->unblock()->runTgProxy(true);

					if (running)
						_tg_runner.complete();
				}
			);
			return false;
		}
	);
}

void UiProxyTg::_saveProxySettings()
{
	const auto				   host = jsToCpp<std::string>(_proxy_tg_host->getValue());
	const auto				   port = jsToCpp<std::string>(_proxy_tg_port->getValue());
	std::array<std::string, 4> dc_ip{ jsToCpp<std::string>(_proxy_tg_dc_ip_1->getValue()),
									  jsToCpp<std::string>(_proxy_tg_dc_ip_2->getValue()),
									  jsToCpp<std::string>(_proxy_tg_dc_ip_3->getValue()),
									  jsToCpp<std::string>(_proxy_tg_dc_ip_4->getValue()) };

	_ui->userConfig()->writeSectionParameter("TG_WS_PROXY", "host", host);
	_ui->userConfig()->writeSectionParameter("TG_WS_PROXY", "port", port);
	for (const auto& [i, ip] : std::views::enumerate(dc_ip))
		_ui->userConfig()->writeSectionParameter("TG_WS_PROXY", utils::format("dc_ip_{}", i + 1), ip);

	_tg_proxy.setParams(host, port, dc_ip, "");	   // cfproxy
	if (_tg_link.valid())
		_tg_link.setAttr("value", _tg_proxy.link());
}

void UiProxyTg::_applyProxySettings()
{
	if (_tg_progress_active)
		return;

	_tgProgressBegin(ProgressOp::Restart);
	Core::get().addTask(
		[this]
		{
			_ui->unblock()->runTgProxy(false);
			_saveProxySettings();
			_ui->unblock()->runTgProxy(true);
			_tg_runner.complete();
		}
	);
}
