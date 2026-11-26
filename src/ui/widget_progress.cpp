module;

#include "../core/macros.hpp"

module ui.widget_progress;

import std;
import core.debug;
import core.localization;
import core.types;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

namespace
{
	pcstr stateClass(ProgressPanel::StageState state)
	{
		switch (state)
		{
		case ProgressPanel::StageState::Active:
			return "run";
		case ProgressPanel::StageState::Done:
			return "done";
		case ProgressPanel::StageState::Error:
			return "error";
		default:
			return "wait";
		}
	}
}	 // namespace

ProgressPanel::ProgressPanel(std::string_view name) : BaseElement(name)
{
	_tutorial_type = "block";
}

void ProgressPanel::create(std::string_view selector)
{
	auto parent = ui::dom::querySelector(selector);
	if (!parent.valid())
		return;

	ASSERT_ARGS(!_created, "This element has already been created; recreating it is a critical error! Element name {}.", _name);

	_root = ui::dom::create("div");
	_root.id(_name).addClass("progress_panel");
	parent.append(_root);

	_stages = ui::dom::create("div");
	_stages.addClass("progress_stages");
	_root.append(_stages);

	_error = ui::dom::create("div");
	_error.addClass("progress_error");
	_root.append(_error);

	_error_text = ui::dom::create("div");
	_error_text.addClass("progress_error_text");
	_error.append(_error_text);

	auto report = ui::dom::create("button");
	report.addClass("progress_report").text(Localization::Str{ "str_button_send_report" }());
	_error.append(report);
	report.on(
		ui::dom::Event::Click,
		[this](std::string, js::Value) -> bool
		{
			if (_on_report)
				_on_report();
			return false;
		},
		_name,
		{ .persist = true }
	);

	_created = true;
}

void ProgressPanel::begin(std::vector<Localization::Str> titles)
{
	if (!_created)
		return;

	_stages.html("");
	_rows.clear();
	_states.assign(titles.size(), StageState::Pending);
	hideError();

	for (auto& title : titles)
	{
		Stage stage;
		stage.root = ui::dom::create("div");
		stage.root.addClass("progress_stage").addClass("wait");

		stage.title = ui::dom::create("div");
		stage.title.addClass("progress_stage_title").text(title());
		stage.root.append(stage.title);

		stage.detail = ui::dom::create("div");
		stage.detail.addClass("progress_stage_detail");
		stage.root.append(stage.detail);

		_stages.append(stage.root);
		_rows.push_back(std::move(stage));
	}

	_root.addClass("show");
}

void ProgressPanel::setStage(size_t index, StageState state, std::string_view detail)
{
	if (!_created || index >= _rows.size())
		return;

	// A change writes the DOM; the shadow keeps the per-tick sync cheap.
	if (_states[index] == state && detail.empty())
		return;

	_states[index] = state;

	auto& row = _rows[index];
	row.root.removeClass("wait").removeClass("run").removeClass("done").removeClass("error").addClass(stateClass(state));

	if (!detail.empty())
	{
		row.detail.html("");
		row.detail.text(detail);
	}
}

void ProgressPanel::finish()
{
	if (!_created)
		return;

	_root.removeClass("show");
}

void ProgressPanel::showError(std::string_view text)
{
	if (!_created)
		return;

	_error_text.html("");
	_error_text.text(text);
	_error.addClass("show");
	_root.addClass("show");
}

void ProgressPanel::hideError()
{
	if (!_created)
		return;

	_error.removeClass("show");
}

void ProgressPanel::hide()
{
	if (!_created)
		return;

	_stages.html("");
	_rows.clear();
	_states.clear();
	_error.removeClass("show");
	_root.removeClass("show");
}

void ProgressPanel::addEventReport(std::function<bool()>&& callback)
{
	_on_report = std::move(callback);
}
