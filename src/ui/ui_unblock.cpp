module;

#include "../core/macros.hpp"

module ui;

import std;
import core;
import core.debug;
import core.localization;
import core.timer;
import core.utils;
import dom;
import dom.utils_saucer;
import ui.widget_button;
import ui.widget_check_box;
import ui.widget_secondary_window;
import ui.widget_verdict_board;
import unblock.tg_proxy;

#pragma clang diagnostic ignored "-Wshadow-uncaptured-local"

UiUnblock::UiUnblock(std::shared_ptr<Ui> ui) : _ui(std::move(ui))
{
}

void UiUnblock::initialize()
{
	_showConsole();
	_testDomainsStartup();
	_keepPhysicalSize();
	_stopService();

	// Verdict board + its header search and report button.
	_verdict_board->create("#verdict_board_body");

	_verdict_filter = ui::dom::querySelector("#host-filter");
	if (_verdict_filter.valid())
	{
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

	_verdict_report->create("#verdict_report_body", "str_verdict_report");
	_verdict_report->addEventClick(
		[](JSArgs)
		{
			Core::get().addTask(
				[]
				{
					Localization::Str title{ "str_issue_report_title" };
					Debug::openGitHubIssue(title(), Debug::buildReportIssueBody());
				}
			);
			return false;
		}
	);

	updateVerdicts();
}

void UiUnblock::updateVerdicts()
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

void UiUnblock::_syncVerdicts()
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

	// _last_mode starts at -1, so the very first pass always draws - the board
	// would stay an empty frame otherwise (both sides are empty then).
	if (mode == _last_mode && data == _last_verdicts)
		return;

	_last_mode	   = mode;
	_last_verdicts = data;

	const size_t valid	  = data[0].size();
	const size_t check	  = data[1].size();
	const size_t err	  = data[2].size();
	const size_t ex		  = data[3].size();
	const size_t unjudged = _ui->unblock()->helperUnjudgedHosts().size();
	const size_t dead	  = err + ex;
	const size_t total	  = valid + check + dead + unjudged;
	const int	 percent  = total != 0 ? static_cast<int>((dead * 100 + total / 2) / total) : 0;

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

	// Verdict banner: the config that is in use plus the live counts, phrased
	// like the mock. The threshold line is the same 10% gate autopick uses.
	const std::string config = [this]
	{
		if (auto c = _ui->userConfig()->parameterSection<std::string>("REMEMBER_CONFIGURATION", "config"))
			return c.value();
		if (auto c = _ui->userConfig()->parameterSection<std::string>("REMEMBER_CONFIGURATION_ZAPRET1", "config"))
			return c.value();
		return std::string{ "—" };
	}();

	std::string banner	= utils::format(Localization::Str{ "str_verdict_banner_note" }(), config, valid, total, dead, percent, err, ex, check);
	banner			   += " " + Localization::Str{ judgeAutoRound(ex, err, total) ? "str_verdict_banner_ok" : "str_verdict_banner_bad" }();
	_verdict_board->setBanner(std::move(banner));
}

void UiUnblock::_showConsole()
{
#ifndef DEBUG
	{
		_show_console
			->create("#unblock_maintenance_body", "str_checkbox_show_console_title", Localization::Str{ "str_checkbox_show_console_description" });
		_show_console->addTutorialStep("str_tour_show_console_title", "str_tour_show_console_description", 13);

		auto result = _ui->userConfig()->parameterSection<bool>("SYSTEM", "show_console");
		_show_console->setState(result ? result.value() : false);

		_show_console->addEventClick(
			[self = _ui](JSArgs args)
			{
				self->console(jsToCpp<bool>(args[0]));
				self->userConfig()->writeSectionParameter("SYSTEM", "show_console", jsToCpp(args[0]));
				return false;
			}
		);
	}
#endif
}

void UiUnblock::_keepPhysicalSize()
{
	_keep_physical_size->create(
		"#unblock_maintenance_body",
		"str_checkbox_keep_physical_size_title",
		Localization::Str{ "str_checkbox_keep_physical_size_description" }
	);
	_keep_physical_size->addTutorialStep("str_tour_keep_size_title", "str_tour_keep_size_description", 16);

	// Enabled by default; the engine reads it at startup into a window
	// property, so toggling applies on restart.
	const auto result = _ui->userConfig()->parameterSection<bool>("WINDOW", "keep_physical_size");
	_keep_physical_size->setState(!result || result.value());

	_keep_physical_size->addEventClick(
		[self = _ui](JSArgs args)
		{
			self->userConfig()->writeSectionParameter("WINDOW", "keep_physical_size", jsToCpp(args[0]));
			return false;
		}
	);
}

void UiUnblock::_testDomainsStartup()
{
	_testing_domains_startup
		->create("#unblock_maintenance_body", "str_checkbox_testing_startup_title", Localization::Str{ "str_checkbox_testing_startup_description" });
	_testing_domains_startup->addTutorialStep("str_tour_testing_startup_title", "str_tour_testing_startup_description", 14);

	const auto result = _ui->userConfig()->parameterSection<bool>("TESTING", "startup");
	_testing_domains_startup->setState(result ? result.value() : false);

	_testing_domains_startup->addEventClick(
		[self = _ui](JSArgs args)
		{
			self->userConfig()->writeSectionParameter("TESTING", "startup", jsToCpp(args[0]));
			return false;
		}
	);
}

void UiUnblock::_stopService()
{
	_progress_maintenance->create("#unblock_maintenance_body");
	_progress_maintenance->addEventReport(
		[this]
		{
			_ui->showServiceReport();
			return true;
		}
	);

	_stop_service_all->create("#unblock_actions", "str_b_stop_service_all");
	_stop_service_all->addTutorialStep("str_tour_stop_all_title", "str_tour_stop_all_description", 15);
	_stop_service_all->addEventClick(
		[this](JSArgs)
		{
			// One stop-all at a time: the button stays live but a second click
			// while the first is in flight is dropped on the floor.
			if (_maintenance_active.exchange(true))
				return false;

			_progress_maintenance->hideError();
			_progress_maintenance->begin(
				std::vector<Localization::Str>{ Localization::Str{ "str_maintenance_stage_engine" },
												Localization::Str{ "str_maintenance_stage_network" } }
			);
			_maintenance_stage = 0;

			Core::get().addTask(
				[this]
				{
					_ui->unblock()->removeService();
					_maintenance_stage = 1;

					_ui->unblock()->tgProxy().run(false);
					_ui->uiDnsProxy()->setEnabled(false);
					_maintenance_stage = 2;
				}
			);

			return false;
		}
	);
}

void UiUnblock::updateProgress()
{
	if (!_progress_maintenance->isCreate())
		return;

	// The worker bumps a plain counter; the DOM is touched here, on the UI
	// thread only, and only when the counter really moved.
	const u32 stage = _maintenance_stage.load();
	if (stage == _maintenance_seen)
		return;

	switch (stage)
	{
	case 0:
		_progress_maintenance->setStage(0, ProgressPanel::StageState::Active);
		break;
	case 1:
		_progress_maintenance->setStage(0, ProgressPanel::StageState::Done);
		_progress_maintenance->setStage(1, ProgressPanel::StageState::Active);
		break;
	case 2:
		_progress_maintenance->setStage(1, ProgressPanel::StageState::Done);
		_progress_maintenance->finish();
		_maintenance_active = false;
		break;
	default:
		break;
	}

	_maintenance_seen = stage;
}

void UiUnblock::stopAllServices() const
{
	_ui->unblock()->removeService();
	_ui->unblock()->tgProxy().run(false);
	_ui->uiDnsProxy()->setEnabled(false);
}
