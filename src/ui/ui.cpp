module ui;

import ext.windows;
import core;
import core.debug;
import core.file_system;
import core.localization;
import core.service;
import core.service_diagnostics;
import core.utils;
import dom;
import dom.utils_saucer;
import engine.version;
import ext.saucer;
import engine.api;
import ui.tutorial;
import ui.widget_background_tasks;
import ui.widget_base_element;
import ui.widget_button;
import ui.widget_check_box;
import ui.widget_secondary_window;
import ui.widget_status;
import ui.widget_status_pills;
import unblock;
import unblock.http_load_content;

Ui::Ui(IEngineAPI* engine) : _engine(engine)
{
	_unblock = std::make_shared<Unblock>();
}

namespace
{
	std::string reportIssueBody()
	{
		return Debug::buildReportIssueBody();
	}

	// Verdict, summary, the checklist with markers, numbered recommendations
	// and the raw data, all as one pre-line block for the report window.
	std::string serviceReportText(const DiagnosticReport& report)
	{
		std::string text = report.verdict;

		if (!report.summary.empty())
			text += "\n\n" + report.summary;

		if (!report.checks.empty())
		{
			text += "\n\n" + Localization::Str{ "str_diag_section_checks" }();
			for (const auto& check : report.checks)
			{
				std::string_view marker{ "–" };
				switch (check.level)
				{
				case DiagnosticCheck::Level::Ok:
					marker = "✓";
					break;
				case DiagnosticCheck::Level::Warning:
					marker = "⚠";
					break;
				case DiagnosticCheck::Level::Failed:
					marker = "✗";
					break;
				default:
					break;
				}

				text += "\n" + std::string{ marker } + " " + check.text;
			}
		}

		if (!report.recommendations.empty())
		{
			text += "\n\n" + Localization::Str{ "str_diag_section_recommendations" }();
			for (const auto& recommendation : report.recommendations)
				text += "\n" + recommendation;
		}

		if (!report.raw.empty())
		{
			text += "\n\n" + Localization::Str{ "str_diag_section_raw" }();
			for (const auto& line : report.raw)
				text += "\n" + line;
		}

		return text;
	}
}	 // namespace

void Ui::postConstruct()
{
	self = shared_from_this();

	_ui_dns_proxy		 = std::make_unique<UiDnsProxy>(self, _unblock->dnsProxy());
	_ui_proxy_tg		 = std::make_unique<UiProxyTg>(self, _unblock->tgProxy());
	_ui_zapret			 = std::make_unique<UiZapretPage>(self);
	_ui_zapret_helper	 = std::make_unique<UiZapretHelper>(self, "#zapret");
	_ui_unblock			 = std::make_unique<UiUnblock>(self);
	_ui_background_tasks = std::make_unique<UiBackgroundTasks>();
}

// ------------------ Setup (JS bridge + window subscriptions) ------------------
void Ui::setup(saucer::smartview* view)
{
	if (!view)
		return;

	ui::dom::bind(view);

	// Global variables for the UI page (injected before the scripts load).
	view->inject({ .code = "window.RUN_CPP = true; window.VERSION_APP = " + jsQuote(VERSION_STR) + ";", .run_at = saucer::script::time::creation });

	// JS -> CPP: translate a string by language key.
	view->expose("CPPLangText", [this](std::string text_id) { return langText(std::move(text_id)); });

	// JS -> CPP: the tab script reports an activation so the status lines can
	// re-assert themselves. A line written while its tab was hidden is not
	// repainted by WebView2, so it must be written again once it is visible.
	view->expose(
		"CPPActiveTab",
		[this](std::string tab)
		{
			// The first show builds the page while its tab is on screen; a
			// later show re-asserts the dynamic content. See _buildTab.
			if (_built_tabs.insert(tab).second)
				_buildTab(tab);
			else
				_resyncTab(tab);

			return true;
		}
	);

	// Window geometry is persisted by the engine with a debounce — never
	// run config regex/normalize on the resize hot path (DPI transitions
	// fire a storm of these while WebView2 recreates its surface).
	view->parent().on<saucer::window::event::resize>(
		[this](int, int)
		{
			_engine->markWindowGeometryDirty();
			if (_ui_zapret)
				_ui_zapret->requestMasonryPack();
		}
	);

	// Window close — full UI reset (the engine shuts itself down on the last closed window).
	view->parent().on<saucer::window::event::closed>([this] { _closeWindow(); });

	// JS -> CPP: the page reports that its DOM is parsed and its own scripts
	// have finished mutating it. The widget tree is built on THIS signal, not
	// on the backend's dom-ready: building on dom-ready raced the page scripts
	// (the localization pass mutates the DOM after it) and could silently drop
	// part of the render — the C++ handles stay "valid" while the nodes never
	// reached the document (see ui/scripts/lang_text.js).
	view->expose(
		"CPPDomReady",
		[this]
		{
			_buildUi();
			return true;
		}
	);

	// Bind as soon as the document exists; the build itself waits for the
	// page's own CPPDomReady signal above.
	view->once<saucer::webview::event::dom_ready>([this] { _domReady(); });
}

void Ui::_closeWindow()
{
	// Fires on the UI thread while the loop is alive: last chance to persist
	// geometry (pure moves report through nothing else).
	_engine->flushWindowGeometry();
	Tutorial::release();
	BaseElement::release();
}

void Ui::_domReady()
{
	// Only binds early: the widget tree is built later, on the page's own
	// CPPDomReady signal (see setup()), so no DOM write can race a document
	// that is still being parsed/scripted.
	ui::dom::bind(_engine->webview());
}

void Ui::_buildUi()
{
	if (_init)
		return;

	auto* view = _engine->webview();
	if (!view)
		return;

	ui::dom::bind(view);
	_bindAmbientLayers();

	// Page title shown in Task Manager for the WebView2 process: "Unblock <version>".
	view->execute("document.title = {}", jsQuote("Unblock"));

	BaseElement::initializeAll(view);
	initialize();
	Tutorial::initializeAll(view);
}

void Ui::onClose(saucer::application*)
{
	Tutorial::release();
	BaseElement::release();
	_engine->quit();
}

// ------------------ Config ------------------
const std::shared_ptr<File>& Ui::userConfig()
{
	return _engine->userConfig();
}

void Ui::console(bool show)
{
	show ? _engine->showConsole() : _engine->hideConsole();
}

std::string Ui::langText(std::string_view text_id)
{
	if (text_id.empty())
	{
		Debug::warning("The passed argument in LANG_TEXT is empty");
		return "";
	}

	return Localization::Str{ text_id }();
}

void Ui::_initializeAppState()
{
	_checkValidRootDirectory();

	//_checkWhitelist();

	_updateApp();
	_checkConflictService();
}

void Ui::_buildTab(std::string_view tab)
{
	// Built while the tab is on screen: see the note in CPPActiveTab.
	if (tab == "#zapret")
	{
		if (_ui_zapret)
			_ui_zapret->initialize();
		if (_ui_zapret_helper)
		{
			_ui_zapret_helper->initialize();
			if (_ui_zapret)
				_ui_zapret_helper->setVisible(_ui_zapret->technology() == Technology::Zapret2);
		}
	}
	else if (tab == "#unblock")
		_ui_unblock->initialize();
	else if (tab == "#dns")
		_ui_dns_proxy->initialize();
	else if (tab == "#tg_ws_proxy")
		_ui_proxy_tg->initialize();
	else if (tab == "#about")
	{
		_about();
		_changelog_dirty = true;	// fill the freshly built changelog card
	}
}

void Ui::_resyncTab(std::string_view tab)
{
	StatusIndicator::repaintAll();

	// The masonry packs to the real card heights; a tab that was hidden
	// measured as a zero box, so re-pack when Zapret becomes visible. The
	// expected-host count is re-read too: the service set may have changed
	// while the tab was away.
	if (tab == "#zapret" && _ui_zapret)
	{
		_ui_zapret->requestMasonryPack();
		_ui_zapret->refreshExpectedHosts();
	}
}

void Ui::_initStatusPills()
{
	_status_pills->create("#status_pills");
	_status_pills->add("zapret");
	_status_pills->add("dns");
	_status_pills->add("telegram");
}

void Ui::_updateStatusPills()
{
	if (!_status_pills->isCreate())
		return;

	// A VPN pause outranks stopped/running: the helper took the engines down,
	// not the user. No separate VPN pill — the state changes in place.
	const bool vpn = _unblock->vpnPaused();

	if (vpn)
		_status_pills->set("zapret", StatusPills::State::Warn, Localization::Str{ "str_pill_engine_vpn_paused" }());
	else if (_unblock->runningTechnology().has_value())
		_status_pills->set("zapret", StatusPills::State::Ok, Localization::Str{ "str_pill_engine_running" }());
	else
		_status_pills->set("zapret", StatusPills::State::Off, Localization::Str{ "str_pill_engine_stopped" }());

	if (_unblock->dnsProxy().isRun())
		_status_pills->set(
			"dns",
			vpn ? StatusPills::State::Warn : StatusPills::State::Ok,
			vpn ? Localization::Str{ "str_pill_dns_vpn_paused" }() : Localization::Str{ "str_pill_dns_running" }()
		);
	else
		_status_pills->set("dns", StatusPills::State::Off, Localization::Str{ "str_pill_dns_stopped" }());

	if (_unblock->tgProxy().isRun())
		_status_pills->set("telegram", StatusPills::State::Ok, Localization::Str{ "str_pill_tg_running" }());
	else
		_status_pills->set("telegram", StatusPills::State::Off, Localization::Str{ "str_pill_tg_stopped" }());
}

void Ui::_initMode()
{
	// The two segmented buttons are static markup; both are wired here (the
	// click carries no value, so each handler knows its own mode).
	if (auto simple = ui::dom::querySelector("#mode_simple"); simple.valid())
		simple.on(
			ui::dom::Event::Click,
			[this](std::string, js::Value) -> bool
			{
				setMode("simple");
				return false;
			},
			"mode_simple",
			{ .persist = true }
		);

	if (auto expert = ui::dom::querySelector("#mode_expert"); expert.valid())
		expert.on(
			ui::dom::Event::Click,
			[this](std::string, js::Value) -> bool
			{
				setMode("expert");
				return false;
			},
			"mode_expert",
			{ .persist = true }
		);

	// Default is expert; the saved choice wins when present.
	std::string saved = "expert";
	if (auto mode = userConfig()->parameterSection<std::string>("UI", "mode"); mode && (*mode == "simple" || *mode == "expert"))
		saved = *mode;

	setMode(saved);
}

void Ui::setMode(std::string_view mode)
{
	const std::string value = mode == "simple" ? "simple" : "expert";

	ui::dom::body().setAttr("data-mode", value);

	if (auto simple = ui::dom::querySelector("#mode_simple"); simple.valid())
		value == "simple" ? simple.addClass("active") : simple.removeClass("active");

	if (auto expert = ui::dom::querySelector("#mode_expert"); expert.valid())
		value == "expert" ? expert.addClass("active") : expert.removeClass("active");

	userConfig()->writeSectionParameter("UI", "mode", value);

	// Card visibility changed: re-pack the masonry on the next tick.
	if (_ui_zapret)
		_ui_zapret->requestMasonryPack();
}

void Ui::_initServiceReport()
{
	_window_service_report->create(Localization::Str{ "str_window_service_report_title" }, "");
	_window_service_report->setType(SecondaryWindow::Type::Report);
	_window_service_report->addEventOk(
		[this](JSArgs)
		{
			_window_service_report->hide();
			return true;
		}
	);
	_window_service_report->addEventReport(
		[this](JSArgs)
		{
			_sendServiceReport();
			return false;
		}
	);
}

void Ui::showServiceReport()
{
	if (!_unblock->hasServiceReport())
		return;

	_window_service_report->setDescription(serviceReportText(_unblock->lastServiceReport()));
	_window_service_report->show();
}

void Ui::_sendServiceReport()
{
	const auto report = _unblock->lastServiceReport();

	Core::get().addTask(
		[report]
		{
			const std::string title = Localization::Str{ "str_issue_service_title", report.service }();

			// The user is about to attach logs/log.txt, and the log reaches the
			// disk from memory at close alone: flush the running session first,
			// or the attachment would miss the failure it is being sent for.
			Debug::flushLogFile();
			Debug::openGitHubIssue(title, Debug::buildServiceIssueBody(report.issueText()));
		}
	);
}

void Ui::initialize()
{
	if (_init)
		return;

	_initServiceReport();
	_ui_background_tasks->initialize();
	_initializeAppState();
	_initStatusPills();

	// Only the startup tab is on screen now; the rest build on their first show
	// (CPPActiveTab), each while visible. The About tab carries the changelog
	// card, so its build re-renders the fetched releases too.
	_built_tabs.insert("#zapret");
	_buildTab("#zapret");
	_initMode();
	_initChangelog();
	_removeApp();

	_init = true;
}

void Ui::update()
{
	// Ticks start with the message loop, before initialize() finishes building
	// the widgets (strategy builds take a while). Letting them through would
	// consume the one-shot state caches (updateState/updateButton) while there
	// is nothing to update yet, freezing the initial visuals even though the
	// live state differs. The explicit updateState() at the end of each page's
	// initialize() performs the first real sync.
	if (!_init)
		return;

	_ui_dns_proxy->updateInfoWindow();
	_ui_proxy_tg->updateStatus();
	_ui_zapret_helper->updateSummary();
	_ui_zapret_helper->updateLadder();
	_ui_zapret->updateState();
	_ui_zapret->updateServices();
	_ui_zapret_helper->setVisible(_ui_zapret->technology() == Technology::Zapret2);
	_updateStatusPills();
	_ui_zapret->updateVerdicts();
	_ui_unblock->updateProgress();

	// The report window shows up on its own once per report, not on every
	// tick, whichever page produced the failure.
	if (const u64 report_id = _unblock->lastServiceReportId(); report_id != _last_report_id)
	{
		_last_report_id = report_id;
		if (report_id != 0)
			showServiceReport();
	}

	_updateAppProgressWindowInfo();
	_updateChangelog();
	_ui_background_tasks->update();
}

void Ui::setAmbientBackground(std::string css)
{
	if (css.empty())
		return;

	if (!_ambient_ready)
	{
		_ambient_pending = std::move(css);
		return;
	}

	_applyAmbientBackground(css);
}

void Ui::_bindAmbientLayers()
{
	if (_ambient_ready)
		return;

	for (size_t i = 0; i < _ambient_layers.size(); ++i)
		_ambient_layers[i] = ui::dom::querySelector(std::format("#ambient_{}", i));

	_ambient_ready = true;
	if (auto css = std::move(_ambient_pending); !css.empty())
		_applyAmbientBackground(css);
}

void Ui::_applyAmbientBackground(std::string_view css)
{
	auto& layer	  = _ambient_layers[_ambient_next];
	_ambient_next = (_ambient_next + 1) % _ambient_layers.size();

	const auto z_index = std::to_string(++_ambient_z);
	layer.style("transition", "none")
		.style("opacity", "0")
		.style("z-index", z_index)
		.style("background", css)
		.reflow()
		.style("transition", "")
		.style("opacity", "1");
}

void Ui::_about()
{
	_link_to_github->create("#about_actions", "str_link_to_github");
	_link_to_github->addEventClick(
		[](JSArgs)
		{
			Core::get().addTask(
				[] { ShellExecuteA(nullptr, "open", "https://github.com/MagilaWEB/unblock-youtube-discord", nullptr, nullptr, SW_SHOWNORMAL); }
			);
			return false;
		}
	);

	_link_to_telegram->create("#about_actions", "str_link_to_telegram");
	_link_to_telegram->addEventClick(
		[](JSArgs)
		{
			Core::get().addTask([] { ShellExecuteA(nullptr, "open", "https://t.me/+OqRXcWFw4kpmMTcy", nullptr, nullptr, SW_SHOWNORMAL); });
			return false;
		}
	);

	_link_report_issue->create("#about_actions", "str_link_report_issue");
	_link_report_issue->addEventClick(
		[](JSArgs)
		{
			Core::get().addTask(
				[]
				{
					Localization::Str title{ "str_issue_report_title" };
					Debug::openGitHubIssue(title(), reportIssueBody());
				}
			);
			return false;
		}
	);

	// "Обучение" — a shortcut to the tutorial tab (menu.js handles the click).
	_link_to_tutorial->create("#about_actions", "str_link_to_tutorial");
	_link_to_tutorial->addEventClick(
		[](JSArgs)
		{
			ui::dom::querySelector(".nav a[href=\"#tutorial\"]").click();
			return false;
		}
	);

	_button_report_issue_tutorial->create("#tutorial_issue_container", "str_link_report_issue");
	_button_report_issue_tutorial->addEventClick(
		[](JSArgs)
		{
			Core::get().addTask(
				[]
				{
					Localization::Str title{ "str_issue_report_title" };
					Debug::openGitHubIssue(title(), reportIssueBody());
				}
			);
			return false;
		}
	);
}

std::filesystem::path Ui::_changelogCachePath() const
{
	return Core::get().currentPath() / "logs" / "changelog.cache";
}

void Ui::_initChangelog()
{
	_changelog_body	  = ui::dom::querySelector("#about_new_body");
	_changelog_status = ui::dom::querySelector("#about_new_status");

	_changelog_refresh->create("#about_new_buttons", "str_about_new_refresh");
	_changelog_refresh->addEventClick(
		[this](JSArgs)
		{
			_refreshChangelog();
			return false;
		}
	);

	// Load the cache first: a fresh copy is shown without touching the network.
	std::ifstream in(_changelogCachePath(), std::ios::binary);
	if (in)
	{
		const std::string text{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
		if (auto parsed = parseChangelogCache(text))
		{
			_changelog_entries	= std::move(parsed->second);
			_changelog_saved_at = parsed->first;
			_changelog_has_data = !_changelog_entries.empty();
		}
	}

	const auto now	 = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	const bool fresh = _changelog_has_data && now >= _changelog_saved_at && (now - _changelog_saved_at) < c_changelogCacheTtlSeconds;

	_changelog_dirty = true;
	if (!fresh)
		_refreshChangelog();
}

void Ui::_refreshChangelog()
{
	if (_changelog_fetching.exchange(true))
		return;

	_changelog_dirty = true;
	_ui_background_tasks->start("changelog", "str_task_changelog_title");

	Core::get().addTask(
		[this]
		{
			try
			{
				HttpsLoad load{ "https://api.github.com/repos/MagilaWEB/unblock-youtube-discord/releases" };
				auto	  lines = load.run();

				std::string json;
				for (const auto& line : lines)
				{
					json += line;
					json += '\n';
				}

				std::vector<ChangelogEntry> entries;
				if (load.codeResult() == 200)
					entries = parseReleases(json, 5);

				std::string cache_text;
				{
					std::lock_guard lock{ _changelog_mutex };
					if (!entries.empty())
					{
						_changelog_entries = std::move(entries);
						_changelog_saved_at =
							std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
						_changelog_has_data = true;
						cache_text			= serializeChangelog(_changelog_saved_at, _changelog_entries);
					}
					_changelog_dirty = true;
				}

				if (!cache_text.empty())
				{
					std::error_code ec;
					std::filesystem::create_directories(_changelogCachePath().parent_path(), ec);
					if (std::ofstream out{ _changelogCachePath(), std::ios::binary | std::ios::trunc })
						out << cache_text;
				}
			}
			catch (const std::exception& e)
			{
				Debug::warning("Changelog refresh failed: {}", e.what());
			}
			catch (...)
			{
				Debug::warning("Changelog refresh failed with an unknown error.");
			}

			// Release the slot no matter how the load ended: otherwise the pool
			// task sticks forever and the refresh button stays dead.
			_ui_background_tasks->finish("changelog");
			_changelog_fetching = false;
		}
	);
}

void Ui::_updateChangelog()
{
	if (!_changelog_dirty)
		return;

	_changelog_dirty = false;

	// The styled tooltip lives in <body>, outside the card: drop the previous
	// one before the card is rebuilt (every fetch repeats this).
	if (_changelog_tooltip.valid())
	{
		_changelog_tooltip.remove();
		_changelog_tooltip = {};
	}

	std::vector<ChangelogEntry> entries;
	{
		std::lock_guard lock{ _changelog_mutex };
		entries = _changelog_entries;
	}

	if (_changelog_body.valid())
	{
		_changelog_body.html("");
		if (entries.empty())
		{
			auto empty = ui::dom::create("p");
			empty.addClass("meta").text(Localization::Str{ "str_about_new_none" }());
			_changelog_body.append(empty);
		}
		else
		{
			// One shared styled tooltip for every release card (see hoverPopup).
			_changelog_tooltip = ui::dom::create("p");
			_changelog_tooltip.addClass("info_description").text(Localization::Str{ "str_about_new_click_hint" }());
			ui::dom::body().append(_changelog_tooltip);

			for (const auto& entry : entries)
			{
				auto release = ui::dom::create("div");
				release.addClass("release");

				// The card keeps only the release headline; the full note lives on
				// GitHub (sections, assets, links) - a click opens that page, and a
				// styled tooltip points at it on hover.
				if (!entry.tag.empty())
				{
					const std::string url = "https://github.com/MagilaWEB/unblock-youtube-discord/releases/tag/" + entry.tag;
					release.addClass("release-link").hoverPopup(_changelog_tooltip, "info_description_active");
					release.on(
						ui::dom::Event::Click,
						[url](std::string, js::Value) -> bool
						{
							// A separate task: the browser is launched on a worker,
							// the click handler only returns.
							Core::get().addTask([url] { ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
							return false;
						},
						"release",
						{ .persist = true }
					);
				}

				auto head = ui::dom::create("div");
				head.addClass("release-head");

				auto name = ui::dom::create("span");
				name.addClass("release-name").text(entry.name.empty() ? entry.tag : entry.name);
				head.append(name);

				if (!entry.tag.empty())
				{
					auto tag = ui::dom::create("span");
					tag.addClass("release-tag").text(entry.tag);
					head.append(tag);
				}

				if (!entry.date.empty())
				{
					auto date = ui::dom::create("span");
					date.addClass("release-date").text(entry.date.substr(0, 10));
					head.append(date);
				}

				release.append(head);

				if (!entry.body.empty())
				{
					auto body = ui::dom::create("p");
					body.addClass("release-body").text(entry.body);
					release.append(body);
				}

				_changelog_body.append(release);
			}
		}
	}

	if (_changelog_status.valid())
	{
		std::string status;
		if (!entries.empty() && !entries.front().date.empty())
			status = Localization::Str{ "str_about_new_fresh", entries.front().date.substr(0, 10) }();
		else if (_changelog_fetching.load())
			status = Localization::Str{ "str_about_new_loading" }();
		else
			status = Localization::Str{ "str_about_new_none" }();

		_changelog_status.html("");
		_changelog_status.text(status);
	}
}

void Ui::_checkConflictService()
{
	// Guard against re-entry (startup only for now, but the list is static).
	if (_ui_background_tasks->exists("conflict_service"))
		return;

	_window_warning_conflict_service->create(Localization::Str{ "str_warning" }, "");
	_window_warning_conflict_service->setType(SecondaryWindow::Type::YesNo);

	// Enumerating every service on the machine and reading its config is a
	// multi-second scan at startup. Run it off the edge/main thread so the
	// window stays movable, and surface it in the background tasks indicator.
	_ui_background_tasks->start("conflict_service", "str_task_conflict_service_title");

	Core::get().addTask(
		[self = self]
		{
			auto conflict_service = std::make_shared<std::list<Service>>(self->_unblock->getConflictingServices());
			self->_ui_background_tasks->finish("conflict_service");

			if (conflict_service->empty())
				return;

			std::string names_services;
			for (auto& service : *conflict_service)
				names_services.append(service.getName()).append(",");
			names_services.pop_back();

			self->_window_warning_conflict_service->setDescription(Localization::Str{ "str_window_warning_conflict_service", names_services }());
			self->_window_warning_conflict_service->show();

			// The list is move-only (Service holds a lock), so it is kept alive
			// by the shared_ptr captured in the handler below.
			self->_window_warning_conflict_service->addEventYesNo(
				[self = self, conflict_service](JSArgs args)
				{
					if (jsToCpp<bool>(args[0]))
					{
						// Removing a service stops it first, which holds the
						// service lock for seconds — off the edge/main thread so
						// the window keeps moving while it runs.
						Core::get().addTask(
							[conflict_service]
							{
								for (auto& service : *conflict_service)
									service.remove();

								conflict_service->clear();
							}
						);
					}
					else
						conflict_service->clear();

					self->_window_warning_conflict_service->hide();

					return true;
				}
			);
		}
	);
}

void Ui::_checkWhitelist()
{
	if (!_window_wait_test_whitelist->isCreate())
	{
		_window_wait_test_whitelist->create(Localization::Str{ "str_please_wait" }, "str_window_wait_test_whitelist_description");
		_window_wait_test_whitelist->setType(SecondaryWindow::Type::Wait);
	}

	_window_wait_test_whitelist->show();

	if (!_window_warning_whitelist->isCreate())
	{
		_window_warning_whitelist->create(Localization::Str{ "str_warning" }, "str_window_whitelist_description");
		_window_warning_whitelist->setType(SecondaryWindow::Type::OK);
	}

	if (!_window_warning_no_internet->isCreate())
	{
		_window_warning_no_internet->create(Localization::Str{ "str_warning" }, "str_window_warning_no_internet_description");
		_window_warning_no_internet->setType(SecondaryWindow::Type::OK);
	}

	Core::get().addTask(
		[ui_self = self]
		{
			if (ui_self->_unblock->testUrl("https://yandex.ru") || ui_self->_unblock->testUrl("https://vk.com"))
			{
				const bool state_block = ui_self->_unblock->testUrl("https://google.com") || ui_self->_unblock->testUrl("https://2ip.ru")
									  || ui_self->_unblock->testUrl("https://github.com");

				ui_self->_window_wait_test_whitelist->hide();

				if (!state_block)
				{
					ui_self->_window_warning_whitelist->show();
					ui_self->_window_warning_whitelist->addEventOk(
						[inner_self = ui_self](JSArgs)
						{
							inner_self->_window_warning_whitelist->hide();
							return true;
						}
					);
				}
			}
			else
			{
				ui_self->_window_wait_test_whitelist->hide();
				ui_self->_window_warning_no_internet->show();
				ui_self->_window_warning_no_internet->addEventOk(
					[inner_self = ui_self](JSArgs)
					{
						inner_self->_window_warning_no_internet->hide();
						return true;
					}
				);
			}
		}
	);
}
