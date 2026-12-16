module core.service_diagnostics;

import ext.windows;
import core;
import core.debug;
import core.event_log;
import core.hidden_process;
import core.localization;
import core.service;
import core.types;
import core.utils;

namespace
{
	constexpr u32 c_probe_timeout_ms = 3'000;

	// ERROR_FAILED_SERVICE_CONTROLLER_CONNECT: a service image run outside the
	// SCM exits with exactly this code, so the probe verdict would be a lie.
	constexpr u32 c_error_failed_service_controller_connect = 1'063;

	// ERROR_SERVICE_DISABLED: the SCM refused the start because the service is
	// turned off in the system.
	constexpr u32 c_error_service_disabled = 1'058;

	// ERROR_SERVICE_MARKED_FOR_DELETE: a stale registration left pending by a
	// previous install or uninstall. The SCM refuses both the start and any
	// config heal until the deletion completes.
	constexpr u32 c_error_service_marked_for_delete = 1'072;

	// ERROR_FILE_NOT_FOUND at the start stage: the SCM could not find the
	// service image itself - the registered binary is missing or its path no
	// longer resolves.
	constexpr u32 c_error_file_not_found = 2;

	std::string localized(pcstr key)
	{
		return Localization::Str{ key }();
	}

	std::string hex(u32 value)
	{
		return std::format("0x{:08X}", value);
	}

	// One line, no control characters: the value ends up in the attached report
	// (and sometimes in the UI), so it stays whole there.
	std::string flatten(std::string_view text)
	{
		std::string line;
		line.reserve(text.size());

		for (const char ch : text)
			line += (ch == '\r' || ch == '\n' || ch == '\t') ? ' ' : ch;

		while (line.contains("  "))
			line.replace(line.find("  "), 2, " ");

		while (!line.empty() && line.front() == ' ')
			line.erase(line.begin());

		return line;
	}

	// Same as flatten, but capped: only the pieces that ride a URL stay short.
	std::string clip(std::string_view text, size_t limit)
	{
		std::string line = flatten(text);
		return line.size() <= limit ? line : line.substr(0, limit) + "...";
	}

	std::string join(const std::vector<std::string>& items, std::string_view separator)
	{
		std::string out;
		for (const auto& item : items)
		{
			if (!out.empty())
				out += separator;
			out += item;
		}
		return out;
	}

	std::string toLower(std::string_view text)
	{
		std::string out{ text };
		std::ranges::transform(out, out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
		return out;
	}

	bool iContains(std::string_view haystack, std::string_view needle)
	{
		return toLower(haystack).contains(toLower(needle));
	}

	// The service a Service Control Manager record is about: its EventData
	// carries the name in param1. A substring search over the whole record is
	// not enough - "zapret2" is a substring of "zapret2_helper", so a crash of
	// the helper would be taken as evidence against the engine and blame the
	// wrong service.
	std::string scmRecordService(std::string_view xml)
	{
		constexpr std::string_view marker = "Name='param1'>";

		const size_t at = xml.find(marker);
		if (at == std::string_view::npos)
			return {};

		const size_t start = at + marker.size();
		const size_t end   = xml.find('<', start);
		return std::string{ xml.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start) };
	}

	bool recordNamesService(const EventLogRecord& record, std::string_view service)
	{
		if (const auto named = scmRecordService(record.xml); !named.empty())
			return toLower(named) == toLower(service);

		// A record shape without param1 (another provider or event id): keep a
		// substring test rather than dropping evidence we cannot read.
		return iContains(record.message, service) || iContains(record.xml, service);
	}

	std::string stageText(ServiceFailure::Stage stage)
	{
		switch (stage)
		{
		case ServiceFailure::Stage::Create:
			return localized("str_diag_stage_create");
		case ServiceFailure::Stage::Open:
			return localized("str_diag_stage_open");
		case ServiceFailure::Stage::Start:
			return localized("str_diag_stage_start");
		case ServiceFailure::Stage::WaitRunning:
			return localized("str_diag_stage_wait_running");
		case ServiceFailure::Stage::UnexpectedStop:
			return localized("str_diag_stage_unexpected_stop");
		}

		return localized("str_diag_code_unknown");
	}

	// Known failure codes from the SCM, win32 and the NT exception set. The NT
	// values are the documented exception codes, the SCM ones are the ones the
	// service manager reports in the event log and in dwWin32ExitCode.
	std::string codeText(u32 code)
	{
		switch (code)
		{
		case 0xC0'00'01'35:
			return localized("str_diag_code_dll_not_found");
		case 0xC0'00'01'42:
			return localized("str_diag_code_dll_init_failed");
		case 0xC0'00'00'05:
			return localized("str_diag_code_access_violation");
		case 0xC0'00'00'FD:
			return localized("str_diag_code_stack_overflow");
		case 1'066:
			return localized("str_diag_code_service_specific");
		case 1'053:
			return localized("str_diag_code_service_timeout");
		case 1'058:
			return localized("str_diag_code_service_disabled");
		case 1'067:
			return localized("str_diag_code_process_exited");
		case 1'069:
			return localized("str_diag_code_logon_failed");
		case 1'072:
			return localized("str_diag_code_stop_pending");
		case 1'075:
			return localized("str_diag_code_dependency_missing");
		case 1'083:
			return localized("str_diag_code_bad_account");
		case 1'084:
			return localized("str_diag_code_critical_startup");
		case 5:
			return localized("str_diag_code_access_denied");
		case 2:
			return localized("str_diag_code_file_not_found");
		default:
			return localized("str_diag_code_unknown");
		}
	}
}	 // namespace

bool DiagnosticReport::empty() const
{
	return verdict.empty() && summary.empty() && checks.empty();
}

std::string DiagnosticReport::fullText() const
{
	std::string text = verdict;

	if (!summary.empty())
		text += "\n\n" + summary;

	if (!checks.empty())
	{
		text += "\n";
		for (const auto& check : checks)
		{
			const char* tag = "SKIPPED";
			if (check.level == DiagnosticCheck::Level::Ok)
				tag = "OK";
			else if (check.level == DiagnosticCheck::Level::Warning)
				tag = "WARNING";
			else if (check.level == DiagnosticCheck::Level::Failed)
				tag = "FAILED";

			text += "\n[" + std::string{ tag } + "] " + check.text;
		}
	}

	if (!recommendations.empty())
	{
		text += "\n\n" + localized("str_diag_section_recommendations");
		for (const auto& recommendation : recommendations)
			text += "\n" + recommendation;
	}

	if (!raw.empty())
	{
		text += "\n\n" + localized("str_diag_section_raw");
		for (const auto& line : raw)
			text += "\n" + line;
	}

	return text;
}

std::string DiagnosticReport::issueText() const
{
	// Verdict, summary and the plain raw facts: readable even when the
	// reporter never attaches the report file. Noisy evidence and the
	// checklist stay in logs/service-report.txt.
	std::string text = verdict;

	if (!summary.empty())
		text += "\n\n" + summary;

	std::string facts;
	for (const auto& line : raw)
	{
		// Event log XML and the probe's stdout/stderr are long and belong to
		// one cause; everything else is what any report needs to be read.
		if (line.starts_with("scm_event") || line.starts_with("defender_event") || line.starts_with("probe_stdout")
			|| line.starts_with("probe_stderr"))
			continue;

		facts += (facts.empty() ? "" : "\n") + line;
	}

	if (!facts.empty())
		text += "\n\n```\n" + facts + "\n```";

	return text;
}

namespace
{
	// Ordered by rank: a lower value wins when competing causes are present.
	enum class Cause : u8
	{
		// A registration stuck in delete-pending outranks everything else: the
		// SCM refuses to start it and refuses every config heal, so no other
		// advice applies until the leftover registration is gone.
		DeletePending,
		// A disabled start type is a hard blocker: the SCM refuses to start the
		// service no matter how healthy the binary is. It outranks the probe,
		// which only proves the image runs outside the SCM, so the structural
		// reason must drive the verdict instead of sending the user after rights.
		Disabled,
		// The SCM could not find the service image at start (file-not-found):
		// the binary is missing or its registered path no longer resolves.
		ImageMissing,
		Probe,
		Scm,
		ExitCode,
		Antivirus,
		Registration,
		Driver,
		Conflict,
		Rights,
		Path,
		None,
	};

	// The report under construction plus the strongest cause seen so far.
	struct ReportDraft
	{
		DiagnosticReport report;
		Cause			 cause{ Cause::None };

		void promote(Cause candidate)
		{
			if (candidate < cause)
				cause = candidate;
		}

		void addCheck(DiagnosticCheck::Level level, std::string text) { report.checks.emplace_back(level, std::move(text)); }

		void addRecommendation(std::string text) { report.recommendations.push_back(std::format("{}. {}", report.recommendations.size() + 1, text)); }
	};

	bool isFileGone(const CollectedEvidence& evidence)
	{
		return !evidence.binary_exists || !evidence.missing_files.empty();
	}

	std::string probeFullText(const CollectedEvidence& evidence)
	{
		return flatten(evidence.probe_err.empty() ? evidence.probe_out : evidence.probe_err);
	}

	void appendRawFacts(DiagnosticReport& report, const ServiceFailure& failure, const CollectedEvidence& evidence)
	{
		report.raw.push_back(std::format("service={}", failure.service_name));
		report.raw.push_back(std::format("binary={}", failure.binary_path));
		report.raw.push_back(std::format("stage={}", stageText(failure.stage)));
		report.raw.push_back(std::format("win32_error={} ({})", failure.win32_error, hex(failure.win32_error)));
		report.raw.push_back(std::format("win32_exit_code={} ({})", failure.win32_exit_code, hex(failure.win32_exit_code)));
		report.raw.push_back(std::format("specific_exit_code={} ({})", failure.specific_exit_code, hex(failure.specific_exit_code)));
		report.raw.push_back(std::format("service_state={}", failure.state));
		report.raw.push_back(std::format("checkpoint={}", failure.checkpoint));
		report.raw.push_back(std::format("lived_ms={}", failure.lived_ms));
		report.raw.push_back(std::format("created_during_this_run={}", failure.created));

		if (!evidence.install_path.empty())
			report.raw.push_back(std::format("install_path={}", evidence.install_path));
		if (evidence.registration_known)
			report.raw.push_back(std::format("registered_command={}", evidence.registered_command));
		for (const auto& file : evidence.missing_files)
			report.raw.push_back(std::format("missing_file={}", file));
		for (const auto& file : evidence.blocked_files)
			report.raw.push_back(std::format("blocked_file={}", file));
		for (const auto& process : evidence.conflicting_processes)
			report.raw.push_back(std::format("conflicting_process={}", process));
		for (const auto& issue : evidence.path_issues)
			report.raw.push_back(std::format("path_issue={}", issue));
		for (const auto& event : evidence.scm_events)
			report.raw.push_back(
				std::format("scm_event id={} time={} msg={}", event.id, event.time_utc_ms, flatten(event.message.empty() ? event.xml : event.message))
			);
		for (const auto& event : evidence.defender_events)
			report.raw.push_back(
				std::format(
					"defender_event id={} time={} msg={}",
					event.id,
					event.time_utc_ms,
					flatten(event.message.empty() ? event.xml : event.message)
				)
			);
		if (evidence.probe_attempted)
		{
			report.raw.push_back(
				std::format("probe_started={} timed_out={} exit_code={}", evidence.probe_started, evidence.probe_timed_out, evidence.probe_exit_code)
			);
			if (!evidence.probe_out.empty())
				report.raw.push_back("probe_stdout=" + flatten(evidence.probe_out));
			if (!evidence.probe_err.empty())
				report.raw.push_back("probe_stderr=" + flatten(evidence.probe_err));
		}
	}

	void addCodeChecks(ReportDraft& draft, const ServiceFailure& failure)
	{
		if (failure.win32_exit_code != 0)
		{
			draft.addCheck(
				DiagnosticCheck::Level::Failed,
				utils::format(localized("str_diag_check_exit_code"), hex(failure.win32_exit_code), codeText(failure.win32_exit_code))
			);
		}
		else
		{
			draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_exit_code_ok"));
		}

		if (failure.specific_exit_code != 0)
			draft.addCheck(
				DiagnosticCheck::Level::Failed,
				utils::format(localized("str_diag_check_specific_code"), failure.specific_exit_code, codeText(failure.specific_exit_code))
			);

		if (failure.win32_error != 0)
			draft.addCheck(
				DiagnosticCheck::Level::Failed,
				utils::format(localized("str_diag_check_win32_error"), hex(failure.win32_error), codeText(failure.win32_error))
			);

		// An image-level crash code names the fault on its own (missing DLL, bad
		// DLL init, access violation, stack overflow), so it outranks the softer
		// signals below. The generic SCM codes (1067, and alike) do not: they only
		// say "the process is gone", so they stay a check.
		const bool crash_code = failure.win32_exit_code == 0xC0'00'01'35 || failure.win32_exit_code == 0xC0'00'01'42
							 || failure.win32_exit_code == 0xC0'00'00'05 || failure.win32_exit_code == 0xC0'00'00'FD;
		if (crash_code)
			draft.promote(Cause::ExitCode);

		draft.addCheck(DiagnosticCheck::Level::Warning, utils::format(localized("str_diag_check_lifetime"), failure.lived_ms));
	}

	void addProbeChecks(ReportDraft& draft, const CollectedEvidence& evidence)
	{
		// A file that is not on disk cannot be blamed by the probe: the probe ran a
		// command whose target is missing, so its exit code is noise. The
		// missing-file evidence below owns the verdict then.
		const bool file_gone = isFileGone(evidence);

		// The probe output is the only evidence that shows the actual crash text.
		// The attached report keeps it whole; only the issue summary, which has to
		// survive as a URL, is clipped.
		const std::string probe_full = probeFullText(evidence);

		// A silently dying engine is explained by another owner of what it needs - a
		// copy of the app or a driver from another build - and a probe that printed
		// nothing proves nothing about the binary. That evidence owns the verdict
		// then, the same rule as for a file that is not on disk.
		const bool structure_owns = probe_full.empty() && (!evidence.conflicting_processes.empty() || evidence.windivert_driver_foreign);
		if (evidence.probe_attempted)
		{
			if (!evidence.probe_started)
			{
				draft.addCheck(DiagnosticCheck::Level::Warning, localized("str_diag_check_probe_failed"));
			}
			else if (evidence.probe_timed_out)
			{
				draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_probe_ok"));
				if (!file_gone)
					draft.promote(Cause::Probe);
			}
			else if (evidence.probe_exit_code == c_error_failed_service_controller_connect)
			{
				// Nothing to conclude: the image is a service and refuses to run
				// outside the Service Control Manager.
				draft.addCheck(DiagnosticCheck::Level::Warning, localized("str_diag_check_probe_not_indicative"));
			}
			else if (evidence.probe_exit_code == 0)
			{
				draft.addCheck(DiagnosticCheck::Level::Warning, localized("str_diag_check_probe_zero"));
				if (!file_gone && !structure_owns)
					draft.promote(Cause::Probe);
			}
			else
			{
				draft.addCheck(DiagnosticCheck::Level::Failed, utils::format(localized("str_diag_check_probe_exit"), hex(evidence.probe_exit_code)));
				if (!file_gone && !structure_owns)
					draft.promote(Cause::Probe);
			}

			if (!probe_full.empty())
				draft.addCheck(DiagnosticCheck::Level::Warning, utils::format(localized("str_diag_check_probe_output"), probe_full));
		}
		else
		{
			draft.addCheck(DiagnosticCheck::Level::Skipped, localized("str_diag_check_probe_skipped"));
		}
	}

	// The engine's own words, recorded by SvcHost: worth showing even when the
	// probe printed nothing, because that is exactly when it matters.
	void addEngineLogCheck(ReportDraft& draft, const CollectedEvidence& evidence)
	{
		if (!evidence.engine_log_tail.empty())
			draft.addCheck(
				DiagnosticCheck::Level::Warning,
				utils::format(localized("str_diag_check_engine_log"), evidence.engine_log_path, clip(evidence.engine_log_tail, 2'000))
			);
	}

	// --- Service Control Manager log ----------------------------------------
	void addScmChecks(ReportDraft& draft, const CollectedEvidence& evidence)
	{
		if (evidence.scm_events.empty())
		{
			draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_scm_empty"));
		}
		else
		{
			draft.addCheck(DiagnosticCheck::Level::Failed, utils::format(localized("str_diag_check_scm_found"), evidence.scm_events.size()));
			for (const auto& event : evidence.scm_events)
				draft.addCheck(
					DiagnosticCheck::Level::Warning,
					utils::format(localized("str_diag_check_event"), event.id, flatten(event.message.empty() ? event.xml : event.message))
				);
			draft.promote(Cause::Scm);
		}
	}

	// --- Defender log -------------------------------------------------------
	void addDefenderChecks(ReportDraft& draft, const CollectedEvidence& evidence)
	{
		bool defender_blocked = false;
		for (const auto& event : evidence.defender_events)
			if (!evidence.install_path.empty() && (event.message.contains(evidence.install_path) || event.xml.contains(evidence.install_path)))
				defender_blocked = true;

		// Only Defender events that mention our install path count as a block; any
		// other record stays a warning in the list.
		if (evidence.defender_events.empty())
		{
			draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_defender_empty"));
		}
		else
		{
			draft.addCheck(
				defender_blocked ? DiagnosticCheck::Level::Failed : DiagnosticCheck::Level::Warning,
				utils::format(localized("str_diag_check_defender_found"), evidence.defender_events.size())
			);
			for (const auto& event : evidence.defender_events)
				draft.addCheck(
					DiagnosticCheck::Level::Warning,
					utils::format(localized("str_diag_check_event"), event.id, flatten(event.message.empty() ? event.xml : event.message))
				);

			if (defender_blocked)
			{
				draft.addCheck(DiagnosticCheck::Level::Failed, localized("str_diag_check_defender_blocked"));
				draft.promote(Cause::Antivirus);
			}
		}
	}

	// --- Files --------------------------------------------------------------
	void addFileChecks(ReportDraft& draft, const ServiceFailure& failure, const CollectedEvidence& evidence)
	{
		if (evidence.binary_exists)
			draft.addCheck(DiagnosticCheck::Level::Ok, utils::format(localized("str_diag_check_binary_exists"), failure.binary_path));
		else
			draft.addCheck(DiagnosticCheck::Level::Failed, utils::format(localized("str_diag_check_binary_missing"), failure.binary_path));

		if (evidence.missing_files.empty())
			draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_files_ok"));
		else
			draft.addCheck(
				DiagnosticCheck::Level::Failed,
				utils::format(localized("str_diag_check_files_missing"), join(evidence.missing_files, ", "))
			);

		if (evidence.binary_blocked || !evidence.blocked_files.empty())
		{
			std::vector<std::string> blocked = evidence.blocked_files;
			if (evidence.binary_blocked)
				blocked.insert(blocked.begin(), failure.binary_path);
			draft.addCheck(DiagnosticCheck::Level::Failed, utils::format(localized("str_diag_check_blocked"), join(blocked, ", ")));
		}

		if (evidence.windivert_checked)
		{
			if (evidence.windivert_dll_exists && evidence.windivert_sys_exists)
				draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_windivert_ok"));
			else if (!evidence.windivert_dll_exists)
				draft.addCheck(DiagnosticCheck::Level::Failed, utils::format(localized("str_diag_check_windivert_missing"), "WinDivert.dll"));
			else
				draft.addCheck(DiagnosticCheck::Level::Failed, utils::format(localized("str_diag_check_windivert_missing"), "WinDivert64.sys"));
		}

		draft.addCheck(
			evidence.log_dir_writable ? DiagnosticCheck::Level::Ok : DiagnosticCheck::Level::Failed,
			evidence.log_dir_writable ? localized("str_diag_check_log_dir_ok")
									  : utils::format(localized("str_diag_check_log_dir_fail"), evidence.log_dir)
		);

		// Losing the service binary, its WinDivert files or a quarantine marker is
		// the classic antivirus signature: the file was there, now it is not.
		const bool windivert_lost = evidence.windivert_checked && (!evidence.windivert_dll_exists || !evidence.windivert_sys_exists);
		if (isFileGone(evidence) || evidence.binary_blocked || !evidence.blocked_files.empty() || windivert_lost)
			draft.promote(Cause::Antivirus);
	}

	// --- Registration and driver -------------------------------------------
	void addRegistrationChecks(ReportDraft& draft, const ServiceFailure& failure, const CollectedEvidence& evidence)
	{
		// A registration left pending deletion (a botched uninstall) is the
		// strongest structural blocker: the SCM refuses the start with 1072 and
		// refuses every change of the registration, so the user cannot do anything
		// from services.msc. Only letting the deletion finish helps.
		if (failure.win32_error == c_error_service_marked_for_delete)
		{
			draft.addCheck(DiagnosticCheck::Level::Failed, localized("str_diag_check_service_delete_pending"));
			draft.promote(Cause::DeletePending);
		}

		// A disabled service is a hard blocker, and two things can prove it: the
		// live start type, or the SCM's own refusal with ERROR_SERVICE_DISABLED.
		// The error is what remains after our own repair: the start path re-asserts
		// SERVICE_AUTO_START before retrying, so by report time the registration
		// can read healthy while the start that failed was refused for being
		// disabled.
		if (evidence.registration_known && evidence.start_type == SERVICE_DISABLED)
		{
			draft.addCheck(DiagnosticCheck::Level::Failed, localized("str_diag_check_service_disabled"));
			draft.promote(Cause::Disabled);
		}
		else if (failure.win32_error == c_error_service_disabled)
		{
			draft.addCheck(DiagnosticCheck::Level::Failed, localized("str_diag_check_service_disabled_error"));
			draft.promote(Cause::Disabled);
		}

		// The SCM could not find the service image at start (ERROR_FILE_NOT_FOUND):
		// the registered binary is missing or the path no longer resolves. Only when
		// our own file check still sees the binary - when it is really gone, the
		// Antivirus cause above already owns the verdict with better advice.
		if (failure.stage == ServiceFailure::Stage::Start && failure.win32_error == c_error_file_not_found && !isFileGone(evidence))
		{
			draft.addCheck(DiagnosticCheck::Level::Failed, localized("str_diag_check_service_image_missing"));
			draft.promote(Cause::ImageMissing);
		}

		if (evidence.registration_known)
		{
			if (!evidence.expected_binary.empty() && iContains(evidence.registered_command, evidence.expected_binary))
			{
				draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_registration_ok"));
			}
			else
			{
				draft.addCheck(
					DiagnosticCheck::Level::Failed,
					utils::format(localized("str_diag_check_registration_mismatch"), flatten(evidence.registered_command))
				);
				draft.promote(Cause::Registration);
			}
		}
	}

	void addDriverChecks(ReportDraft& draft, const CollectedEvidence& evidence)
	{
		if (evidence.windivert_checked)
		{
			if (evidence.windivert_driver_foreign)
			{
				draft.addCheck(
					DiagnosticCheck::Level::Failed,
					utils::format(localized("str_diag_check_driver_foreign"), evidence.windivert_driver_path)
				);
				draft.promote(Cause::Driver);
			}
			else if (evidence.windivert_driver_running)
				draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_driver_ok"));
			else if (evidence.windivert_driver_known)
			{
				draft.addCheck(DiagnosticCheck::Level::Failed, localized("str_diag_check_driver_stopped"));
				draft.promote(Cause::Driver);
			}
			else
			{
				draft.addCheck(DiagnosticCheck::Level::Failed, localized("str_diag_check_driver_absent"));
				draft.promote(Cause::Driver);
			}
		}
	}

	// --- Environment --------------------------------------------------------
	void addEnvironmentChecks(ReportDraft& draft, const CollectedEvidence& evidence)
	{
		if (evidence.conflicting_processes.empty())
			draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_no_conflicts"));
		else
		{
			draft.addCheck(
				DiagnosticCheck::Level::Failed,
				utils::format(localized("str_diag_check_conflicts"), join(evidence.conflicting_processes, ", "))
			);
			draft.promote(Cause::Conflict);
		}

		draft.addCheck(
			evidence.elevated ? DiagnosticCheck::Level::Ok : DiagnosticCheck::Level::Failed,
			evidence.elevated ? localized("str_diag_check_elevated_ok") : localized("str_diag_check_elevated_fail")
		);
		if (!evidence.elevated)
			draft.promote(Cause::Rights);

		if (evidence.path_issues.empty())
			draft.addCheck(DiagnosticCheck::Level::Ok, localized("str_diag_check_path_ok"));
		else
		{
			draft.addCheck(DiagnosticCheck::Level::Failed, utils::format(localized("str_diag_check_path_issue"), join(evidence.path_issues, ", ")));
			draft.promote(Cause::Path);
		}
	}

	// --- Verdict, summary and recommendations ------------------------------
	void applyVerdict(ReportDraft& draft, const ServiceFailure& failure, const CollectedEvidence& evidence)
	{
		const std::string conflict_names = join(evidence.conflicting_processes, ", ");
		const std::string path_issues	 = join(evidence.path_issues, ", ");
		const std::string probe_output	 = clip(probeFullText(evidence), 400);

		draft.report.summary = utils::format(
			localized("str_diag_summary_failure"),
			failure.service_name,
			stageText(failure.stage),
			hex(failure.win32_error),
			hex(failure.win32_exit_code),
			failure.lived_ms
		);

		switch (draft.cause)
		{
		case Cause::Probe:
			if (evidence.probe_timed_out || evidence.probe_exit_code == 0)
			{
				draft.report.verdict  = localized("str_diag_verdict_probe_ok");
				draft.report.summary += "\n\n" + localized("str_diag_summary_probe_ok");
				draft.addRecommendation(localized("str_diag_rec_probe_ok_1"));
				draft.addRecommendation(localized("str_diag_rec_probe_ok_2"));
			}
			else
			{
				draft.report.verdict  = utils::format(localized("str_diag_verdict_probe_exit"), hex(evidence.probe_exit_code));
				draft.report.summary += "\n\n" + utils::format(localized("str_diag_summary_probe_exit"), hex(evidence.probe_exit_code));
				draft.report.summary += "\n"
									  + (probe_output.empty() ? localized("str_diag_summary_probe_no_output")
															  : utils::format(localized("str_diag_summary_probe_output"), probe_output));
				draft.addRecommendation(localized("str_diag_rec_probe_1"));
				draft.addRecommendation(localized("str_diag_rec_probe_2"));
			}
			break;

		case Cause::Scm:
			draft.report.verdict  = localized("str_diag_verdict_scm");
			draft.report.summary += "\n\n" + localized("str_diag_summary_scm");
			draft.addRecommendation(localized("str_diag_rec_scm_1"));
			draft.addRecommendation(localized("str_diag_rec_scm_2"));
			break;

		case Cause::ExitCode:
			draft.report.verdict =
				utils::format(localized("str_diag_verdict_exit_code"), hex(failure.win32_exit_code), codeText(failure.win32_exit_code));
			draft.report.summary +=
				"\n\n" + utils::format(localized("str_diag_summary_exit_code"), hex(failure.win32_exit_code), codeText(failure.win32_exit_code));
			draft.addRecommendation(localized("str_diag_rec_exit_1"));
			draft.addRecommendation(localized("str_diag_rec_exit_2"));
			break;

		case Cause::Antivirus:
			draft.report.verdict  = localized("str_diag_verdict_antivirus");
			draft.report.summary += "\n\n" + localized("str_diag_summary_antivirus");
			draft.addRecommendation(localized("str_diag_rec_antivirus_1"));
			draft.addRecommendation(utils::format(localized("str_diag_rec_antivirus_2"), evidence.install_path));
			draft.addRecommendation(localized("str_diag_rec_antivirus_3"));
			draft.addRecommendation(localized("str_diag_rec_antivirus_4"));
			draft.addRecommendation(localized("str_diag_rec_antivirus_5"));
			break;

		case Cause::DeletePending:
			draft.report.verdict  = localized("str_diag_verdict_delete_pending");
			draft.report.summary += "\n\n" + localized("str_diag_summary_delete_pending");
			draft.addRecommendation(localized("str_diag_rec_delete_pending_1"));
			draft.addRecommendation(utils::format(localized("str_diag_rec_delete_pending_2"), failure.service_name));
			break;

		case Cause::Disabled:
			draft.report.verdict  = localized("str_diag_verdict_disabled");
			draft.report.summary += "\n\n" + localized("str_diag_summary_disabled");
			draft.addRecommendation(localized("str_diag_rec_disabled_1"));
			break;

		case Cause::ImageMissing:
			draft.report.verdict  = localized("str_diag_verdict_image_missing");
			draft.report.summary += "\n\n" + localized("str_diag_summary_image_missing");
			draft.addRecommendation(utils::format(localized("str_diag_rec_image_missing_1"), failure.binary_path));
			draft.addRecommendation(localized("str_diag_rec_image_missing_2"));
			draft.addRecommendation(localized("str_diag_rec_image_missing_3"));
			break;

		case Cause::Registration:
			draft.report.verdict  = localized("str_diag_verdict_registration");
			draft.report.summary += "\n\n" + utils::format(localized("str_diag_summary_registration"), clip(evidence.registered_command, 300));
			draft.addRecommendation(localized("str_diag_rec_registration_1"));
			draft.addRecommendation(localized("str_diag_rec_registration_2"));
			break;

		case Cause::Driver:
			// A driver registered outside our folder belongs to another build: the
			// engine cannot open it, and the cure is to unload it, not to reinstall
			// ours.
			if (evidence.windivert_driver_foreign)
			{
				draft.report.verdict  = utils::format(localized("str_diag_verdict_driver_foreign"), evidence.windivert_driver_path);
				draft.report.summary += "\n\n" + utils::format(localized("str_diag_summary_driver_foreign"), evidence.windivert_driver_path);
				draft.addRecommendation(localized("str_diag_rec_driver_foreign_1"));
				draft.addRecommendation(localized("str_diag_rec_driver_foreign_2"));
				break;
			}

			draft.report.verdict  = localized("str_diag_verdict_driver");
			draft.report.summary += "\n\n" + localized("str_diag_summary_driver");
			draft.addRecommendation(localized("str_diag_rec_driver_1"));
			draft.addRecommendation(localized("str_diag_rec_driver_2"));
			break;

		case Cause::Conflict:
			draft.report.verdict  = utils::format(localized("str_diag_verdict_conflict"), conflict_names);
			draft.report.summary += "\n\n" + utils::format(localized("str_diag_summary_conflict"), conflict_names);
			draft.addRecommendation(utils::format(localized("str_diag_rec_conflict_1"), conflict_names));
			draft.addRecommendation(localized("str_diag_rec_conflict_2"));
			break;

		case Cause::Rights:
			draft.report.verdict  = localized("str_diag_verdict_rights");
			draft.report.summary += "\n\n" + localized("str_diag_summary_rights");
			draft.addRecommendation(localized("str_diag_rec_rights_1"));
			break;

		case Cause::Path:
			draft.report.verdict  = localized("str_diag_verdict_path");
			draft.report.summary += "\n\n" + utils::format(localized("str_diag_summary_path"), path_issues);
			draft.addRecommendation(localized("str_diag_rec_path_1"));
			draft.addRecommendation(localized("str_diag_rec_path_2"));
			break;

		case Cause::None:
			draft.report.verdict  = localized("str_diag_verdict_unknown");
			draft.report.summary += "\n\n" + localized("str_diag_summary_unknown");
			draft.addRecommendation(localized("str_diag_rec_unknown_1"));
			draft.addRecommendation(localized("str_diag_rec_unknown_2"));
			break;
		}
	}
}	 // namespace

DiagnosticReport buildReport(const ServiceFailure& failure, const CollectedEvidence& evidence)
{
	ReportDraft draft;
	draft.report.service = failure.service_name;

	appendRawFacts(draft.report, failure, evidence);
	addCodeChecks(draft, failure);
	addProbeChecks(draft, evidence);
	addEngineLogCheck(draft, evidence);
	addScmChecks(draft, evidence);
	addDefenderChecks(draft, evidence);
	addFileChecks(draft, failure, evidence);
	addRegistrationChecks(draft, failure, evidence);
	addDriverChecks(draft, evidence);
	addEnvironmentChecks(draft, evidence);
	applyVerdict(draft, failure, evidence);

	return std::move(draft.report);
}

namespace
{
	// --- Win32 helpers: they only fill CollectedEvidence, they decide nothing --
	std::string toUtf8(std::wstring_view wide)
	{
		if (wide.empty())
			return {};

		const int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
		if (length <= 0)
			return {};

		std::string out(static_cast<size_t>(length), '\0');
		WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), length, nullptr, nullptr);
		return out;
	}

	bool isElevated()
	{
		BOOL					 admin	   = FALSE;
		PSID					 admin_sid = nullptr;
		SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;

		if (!AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admin_sid))
			return false;

		const bool result = CheckTokenMembership(nullptr, admin_sid, &admin) && admin == TRUE;
		FreeSid(admin_sid);
		return result;
	}

	// A Mark-of-the-Web stream means the file came from the internet and is
	// still blocked; quarantine tools leave the same picture behind.
	bool isZoneBlocked(const std::filesystem::path& path)
	{
		return GetFileAttributesW((path.wstring() + L":Zone.Identifier").c_str()) != INVALID_FILE_ATTRIBUTES;
	}

	bool isDirectoryWritable(const std::filesystem::path& directory)
	{
		std::error_code error;
		std::filesystem::create_directories(directory, error);
		if (!std::filesystem::is_directory(directory, error))
			return false;

		const auto probe = directory / "unblock_diag_write.tmp";
		{
			std::ofstream out(probe, std::ios::binary);
			if (!out)
				return false;
			out << 'x';
		}

		std::filesystem::remove(probe, error);
		return true;
	}

	std::vector<std::string> splitArguments(std::string_view command_line)
	{
		std::vector<std::string> args;
		std::string				 current;
		bool					 quoted = false;

		for (const char ch : command_line)
		{
			if (ch == '"')
			{
				quoted = !quoted;
				continue;
			}

			if (!quoted && (ch == ' ' || ch == '\t'))
			{
				if (!current.empty())
					args.push_back(std::exchange(current, {}));
				continue;
			}

			current += ch;
		}

		if (!current.empty())
			args.push_back(std::move(current));

		return args;
	}

	// A path has a separator (or a drive prefix) plus an extension. Plain values
	// (1.2.3.4, 80,443, host names) stay out of the file checks this way.
	bool looksLikePath(const std::string& token)
	{
		const size_t name_start = token.find_last_of("\\/");
		const auto	 name		= token.substr(name_start == std::string::npos ? 0 : name_start + 1);
		const bool	 separator	= token.contains('\\') || token.contains('/');
		const bool	 drive		= token.size() > 1 && std::isalpha(static_cast<unsigned char>(token[0])) && token[1] == ':';

		return (separator || drive) && name.contains('.');
	}

	// File references in a service command line: the payload exe, --config,
	// --hostlist/--ipset/--lua-init/--blob values and any '@'-prefixed path.
	std::vector<std::string> referencedPaths(std::string_view command_line, const std::filesystem::path& base)
	{
		std::vector<std::string> paths;

		for (std::string token : splitArguments(command_line))
		{
			if (token.starts_with("--"))
			{
				const size_t equals = token.find('=');
				if (equals == std::string::npos)
					continue;
				token = token.substr(equals + 1);
			}

			if (const size_t at = token.rfind('@'); at != std::string::npos)
				token = token.substr(at + 1);
			else if (!looksLikePath(token))
				continue;

			if (token.empty())
				continue;

			std::filesystem::path path{ token };
			if (path.is_relative())
				path = base / path;

			const std::string normalized = path.lexically_normal().string();
			if (!normalized.empty() && !std::ranges::contains(paths, normalized))
				paths.push_back(normalized);
		}

		return paths;
	}

	std::string fullPathOf(u32 process_id)
	{
		HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
		if (!process)
			return {};

		std::wstring buffer(1'024, L'\0');
		DWORD		 size = static_cast<DWORD>(buffer.size());
		const bool	 ok	  = QueryFullProcessImageNameW(process, 0, buffer.data(), &size);
		CloseHandle(process);

		if (!ok)
			return {};

		buffer.resize(size);
		return toUtf8(buffer);
	}

	bool isConflictName(std::string_view lower_name)
	{
		return lower_name == "winws.exe" || lower_name == "winws2.exe" || lower_name == "goodbyedpi.exe"
			|| (lower_name.starts_with("zapret") && lower_name.ends_with(".exe"));
	}

	// Everything of ours lives under the install root: bin/ holds the helper and
	// the dns service, binaries/ the engines and the driver. A path outside the
	// root belongs to another build.
	std::string installRootPrefix()
	{
		std::string root = toLower(Core::get().binariesPath().parent_path().string());
		if (!root.empty() && root.back() != '\\')
			root.push_back('\\');
		return root;
	}

	// SCM returns a driver's path in the device namespace ("\??\C:\..."), so the
	// prefix has to go before the path can be compared with the install root -
	// otherwise our own driver reads as a foreign one. The extended-length
	// form ("\\?\") is stripped for the same reason.
	bool driverPathUnderRoot(std::string_view path, std::string_view root)
	{
		auto normalize = [](std::string_view value)
		{
			for (const std::string_view prefix : { std::string_view{ "\\??\\" }, std::string_view{ "\\\\?\\" } })
				if (value.starts_with(prefix))
					return toLower(std::string{ value.substr(prefix.size()) });

			return toLower(std::string{ value });
		};

		const std::string normalized_path = normalize(path);
		const std::string normalized_root = normalize(root);

		return !normalized_path.empty() && !normalized_root.empty() && normalized_path.starts_with(normalized_root);
	}

	std::vector<EventLogRecord> querySince(std::string_view channel, std::string_view xpath, u64 since_utc_ms, u32 max_records)
	{
		std::vector<EventLogRecord> records;
		for (auto& record : queryEventLog(channel, xpath, max_records))
		{
			// A record whose timestamp could not be parsed would slip past the
			// time filter and pull in months-old events. Drop it: unusable
			// time means unverifiable age.
			if (record.time_utc_ms == 0)
				continue;

			// Newest first: everything past the first older entry is older too.
			if (record.time_utc_ms < since_utc_ms)
				break;

			records.push_back(std::move(record));
		}
		return records;
	}

	u64 wallClockMs()
	{
		return static_cast<u64>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
	}

	void checkEventLog(const ServiceFailure& failure, CollectedEvidence& evidence)
	{
		if (!eventLogAvailable())
		{
			Debug::warning("service diagnostics: event log is not available");
			return;
		}

		// The wall time of the attempt: the start tick is anchored to the clock
		// now, the process has been alive for lived_ms at most.
		const u64 now		 = wallClockMs();
		const u64 elapsed	 = failure.start_tick_ms == 0 ? 0 : GetTickCount64() - failure.start_tick_ms;
		const u64 start_wall = elapsed < now ? now - elapsed : now;

		const u64 scm_since = start_wall > 5'000 ? start_wall - 5'000 : 0;
		evidence.scm_events = querySince(
			"System",
			"*[System[Provider[@Name='Service Control Manager'] and (EventID=7000 or EventID=7009 or EventID=7024 or EventID=7031 or "
			"EventID=7034)]]",
			scm_since,
			8
		);

		// The query window is time based, so it also catches events of every
		// other service that failed around the same moment. Keep only the
		// entries that actually name this service, otherwise an unrelated SCM
		// record would produce a false verdict.
		std::erase_if(evidence.scm_events, [&failure](const EventLogRecord& record) { return !recordNamesService(record, failure.service_name); });

		const u64 defender_since = start_wall > 60'000 ? start_wall - 60'000 : 0;
		evidence.defender_events =
			querySince("Microsoft-Windows-Windows Defender/Operational", "*[System[(EventID=1116 or EventID=1117)]]", defender_since, 8);
	}

	void checkFiles(const ServiceFailure& failure, CollectedEvidence& evidence)
	{
		const auto binaries = Core::get().binariesPath();

		evidence.log_dir		  = (Core::get().currentPath() / "logs").string();
		evidence.log_dir_writable = isDirectoryWritable(evidence.log_dir);

		evidence.binary_exists	= std::filesystem::exists(failure.binary_path);
		evidence.binary_blocked = evidence.binary_exists && isZoneBlocked(failure.binary_path);

		for (const auto& path : referencedPaths(evidence.registered_command, binaries))
			if (!std::filesystem::exists(path))
				evidence.missing_files.push_back(path);
			else if (isZoneBlocked(path))
				evidence.blocked_files.push_back(path);

		if (evidence.windivert_checked)
		{
			const auto dll = binaries / "WinDivert.dll";
			const auto sys = binaries / "WinDivert64.sys";

			evidence.windivert_dll_exists = std::filesystem::exists(dll);
			evidence.windivert_sys_exists = std::filesystem::exists(sys);

			for (const auto& file : { dll, sys })
				if (std::filesystem::exists(file) && isZoneBlocked(file))
					evidence.blocked_files.push_back(file.string());
		}
	}

	void checkRegistration(const ServiceFailure& failure, CollectedEvidence& evidence)
	{
		Service service{ std::string_view{ failure.service_name } };
		service.open();

		const Service::Config& config = service.getConfig();
		if (config.binary_path.empty())
			return;

		evidence.registration_known = true;
		evidence.registered_command = config.binary_path;
		evidence.start_type			= config.start_type;
		evidence.probe_args			= splitArguments(config.binary_path);
	}

	void checkDriver(CollectedEvidence& evidence)
	{
		Service driver{ "WinDivert" };
		driver.open();

		const Service::Config& config = driver.getConfig();
		if (config.binary_path.empty())
			return;

		evidence.windivert_driver_known	  = true;
		evidence.windivert_driver_running = config.sc_status.dwCurrentState == SERVICE_RUNNING;

		// The registered .sys is the driver the engine has to talk to: a file
		// from another build cannot be opened by our WinDivert.dll.
		evidence.windivert_driver_path	  = config.binary_path;
		evidence.windivert_driver_foreign = !driverPathUnderRoot(config.binary_path, installRootPrefix());
	}

	void checkConflicts(CollectedEvidence& evidence)
	{
		const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
		if (snapshot == INVALID_HANDLE_VALUE)
			return;

		const std::string root = installRootPrefix();

		PROCESSENTRY32W entry{};
		entry.dwSize = sizeof(entry);

		if (Process32FirstW(snapshot, &entry))
		{
			do
			{
				const std::string display = toUtf8(std::wstring_view{ entry.szExeFile });
				if (!isConflictName(toLower(display)))
					continue;

				const std::string full = fullPathOf(entry.th32ProcessID);

				// A process name alone is not proof: without the path we cannot
				// tell our own service from a foreign copy. Only a known path
				// outside the install root is a conflict.
				if (full.empty())
					continue;

				const std::string path = toLower(full);
				if (!root.empty() && path.starts_with(root))
					continue;

				// The path is what tells the user which copy to remove: a process
				// that got this far lives outside our own install folder.
				const std::string label = std::format("{} ({})", display, full);

				if (!std::ranges::contains(evidence.conflicting_processes, label))
					evidence.conflicting_processes.push_back(label);
			} while (Process32NextW(snapshot, &entry));
		}

		CloseHandle(snapshot);
	}

	void checkInstallPath(CollectedEvidence& evidence)
	{
		const std::string path	= Core::get().currentPath().string();
		const std::string lower = toLower(path);

		if (path.size() > 240)
			evidence.path_issues.push_back(localized("str_diag_path_too_long"));
		if (std::ranges::any_of(path, [](char ch) { return static_cast<unsigned char>(ch) > 0x7F; }))
			evidence.path_issues.push_back(localized("str_diag_path_non_ascii"));
		if (lower.contains("onedrive"))
			evidence.path_issues.push_back(localized("str_diag_path_onedrive"));
		if (path.starts_with("\\\\"))
			evidence.path_issues.push_back(localized("str_diag_path_unc"));
	}

	// SvcHost writes its own launch lines and the child's stdout into
	// "<payload>.exe.log" next to the payload: the engine prints its banner and
	// its errors there, while the probe captures stdout, which the engine itself
	// barely uses. The tail of that file is what explains a silent crash.
	void checkEngineLog(CollectedEvidence& evidence)
	{
		if (evidence.probe_args.size() < 2)
			return;

		const std::filesystem::path payload{ evidence.probe_args[1] };
		const std::filesystem::path log = payload.parent_path() / (payload.filename().string() + ".log");

		std::ifstream file(log, std::ios::binary);
		if (!file)
			return;

		file.seekg(0, std::ios::end);
		const std::streamoff size = file.tellg();
		if (size <= 0)
			return;

		constexpr std::streamoff c_tail_bytes = 4'096;
		const std::streamoff	 from		  = size > c_tail_bytes ? size - c_tail_bytes : 0;
		std::string				 tail(static_cast<size_t>(size - from), '\0');

		file.seekg(from);
		file.read(tail.data(), static_cast<std::streamsize>(tail.size()));
		tail.resize(static_cast<size_t>(file.gcount()));

		// Starting mid-file cuts the first line in half; drop it.
		if (from > 0)
		{
			const size_t first_newline = tail.find('\n');
			tail.erase(0, first_newline == std::string::npos ? tail.size() : first_newline + 1);
		}

		if (tail.empty())
			return;

		evidence.engine_log_path = log.string();
		evidence.engine_log_tail = std::move(tail);
	}

	void runProbe(const ServiceFailure& failure, CollectedEvidence& evidence)
	{
		std::vector<std::string> args = evidence.probe_args;
		if (args.empty())
			args.push_back(failure.binary_path);

		// SvcHost.exe is a service wrapper: as a plain process it dies with
		// ERROR_FAILED_SERVICE_CONTROLLER_CONNECT before loading its payload.
		// Probe the payload (second token onward) instead of the wrapper.
		if (args.size() > 1)
		{
			const auto		  name_start = args.front().find_last_of("\\/");
			const std::string name		 = toLower(args.front().substr(name_start == std::string::npos ? 0 : name_start + 1));
			if (name == "svchost.exe")
				args.erase(args.begin());
		}

		evidence.probe_attempted = true;

		// SvcHost launches the payload with binaries/ as its working directory
		// (see its own log), so the probe must run it the same way: otherwise it
		// tests an environment the service never lives in.
		const ProcessCaptureResult result = runHiddenProcessCapture(args, c_probe_timeout_ms, Core::get().binariesPath());
		evidence.probe_started			  = result.started;
		evidence.probe_timed_out		  = result.timed_out;
		evidence.probe_exit_code		  = result.exit_code;
		evidence.probe_out				  = result.out;
		evidence.probe_err				  = result.err;
	}

	CollectedEvidence collectEvidence(const ServiceFailure& failure, bool allow_probe)
	{
		CollectedEvidence evidence;

		evidence.install_path	   = Core::get().currentPath().string();
		evidence.expected_binary   = failure.binary_path;
		evidence.elevated		   = isElevated();
		// WinDivert is only loaded by the zapret engines.
		evidence.windivert_checked = failure.service_name.starts_with("zapret");

		// Registration goes first: the command line it returns is what the file
		// checks parse their paths from.
		if (evidence.elevated)
		{
			checkRegistration(failure, evidence);
			checkEngineLog(evidence);
			checkDriver(evidence);
		}

		checkFiles(failure, evidence);
		checkConflicts(evidence);
		checkInstallPath(evidence);
		checkEventLog(failure, evidence);

		if (allow_probe)
			runProbe(failure, evidence);

		return evidence;
	}

	// Several services can die in one run. A service that actually started and
	// died carries exit codes and log entries, a Create failure carries only an
	// error code, so the most informative one is reported.
	int scoreOf(const ServiceFailure& failure)
	{
		int score = 0;
		switch (failure.stage)
		{
		case ServiceFailure::Stage::UnexpectedStop:
			score = 4;
			break;
		case ServiceFailure::Stage::WaitRunning:
			score = 3;
			break;
		case ServiceFailure::Stage::Start:
			score = 2;
			break;
		default:
			score = 1;
			break;
		}

		if (failure.win32_exit_code != 0)
			++score;

		return score;
	}
}	 // namespace

DiagnosticReport ServiceDiagnostics::diagnose(std::span<const ServiceFailure> failures, bool allow_probe)
{
	DiagnosticReport report;
	if (failures.empty())
		return report;

	const ServiceFailure* target = &failures.front();
	for (const auto& failure : failures)
		if (scoreOf(failure) > scoreOf(*target))
			target = &failure;

	if (!target->valid())
		return report;

	const CollectedEvidence evidence = collectEvidence(*target, allow_probe);
	report							 = buildReport(*target, evidence);

	// Several services dying in the same attempt is evidence in itself: a
	// shared cause (driver, rights, antivirus) is likelier than each binary
	// breaking on its own. The single most informative failure above still
	// drives the verdict, this check only names the whole set.
	std::vector<std::string> dead_services;
	for (const auto& failure : failures)
		if (failure.valid())
			dead_services.push_back(failure.service_name);

	if (dead_services.size() > 1)
		report.checks.insert(
			report.checks.begin(),
			DiagnosticCheck{ DiagnosticCheck::Level::Failed, utils::format(localized("str_diag_check_failed_services"), join(dead_services, ", ")) }
		);

	Debug::info("service diagnostics [{}]: {}", target->service_name, report.verdict);
	return report;
}
