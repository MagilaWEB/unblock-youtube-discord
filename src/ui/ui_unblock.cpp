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
