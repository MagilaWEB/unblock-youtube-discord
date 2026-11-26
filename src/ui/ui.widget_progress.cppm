export module ui.widget_progress;

import std;
import core.localization;
import core.types;
import dom;
import dom.utils_saucer;
import ui.widget_base_element;

// In-card progress for a service start/stop. A column of stages, each
// pending / active / done / error, plus an optional error block (message and
// a "report" button). The page controller drives it; the widget owns the DOM
// and renders the stage marks in CSS from the state classes.
export class ProgressPanel final : public BaseElement
{
public:
	enum class StageState : u8
	{
		Pending,
		Active,
		Done,
		Error
	};

private:
	struct Stage
	{
		ui::dom::Element root;
		ui::dom::Element title;
		ui::dom::Element detail;
	};

	ui::dom::Element _stages;
	ui::dom::Element _error;
	ui::dom::Element _error_text;

	std::vector<Stage>		_rows;
	std::vector<StageState> _states;
	std::function<bool()>	_on_report;

public:
	ProgressPanel(std::string_view name);

	void create(std::string_view selector);

	/** Rebuilds the panel with the given stage titles and shows it, every
	 *  stage pending. Call order is the on-screen order. */
	void begin(std::vector<Localization::Str> titles);

	/** Sets one stage state and, optionally, its detail line. */
	void setStage(size_t index, StageState state, std::string_view detail = {});

	/** Hides the panel (the operation finished). */
	void finish();

	/** Shows the error block (message under the stages). */
	void showError(std::string_view text);
	void hideError();

	/** Hides the whole panel: error block, stages and the panel itself. Used
	 *  to drop an idle issue row that is no longer relevant. */
	void hide();

	/** "Report" button inside the error block (opens the service report). */
	void addEventReport(std::function<bool()>&& callback);
};
