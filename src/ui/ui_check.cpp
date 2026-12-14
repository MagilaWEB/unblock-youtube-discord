module ui;

import std;
import core;
import core.localization;
import core.utils;
import dom.utils_saucer;
import ui.widget_secondary_window;

void Ui::_checkValidRootDirectory()
{
	const auto show_error = [this](std::string_view key, const std::filesystem::path& path)
	{
		_window_root_directory_error->create(Localization::Str{ "str_error" }, Localization::Str{ key, path.string() }());
		_window_root_directory_error->setType(SecondaryWindow::Type::OK);

		_window_root_directory_error->addEventOk(
			[ui_self = self](JSArgs)
			{
				ui_self->console(false);
				ui_self->onClose(nullptr);
				return false;
			}
		);

		_window_root_directory_error->show();
	};

	const auto install_root = Core::get().currentPath();

	// A service registered from %TEMP% (or a WinRAR preview folder) dies as
	// soon as Windows cleans it up: ask for a permanent folder up front.
	if (utils::isTemporaryPath(install_root, Core::get().tempPath()))
	{
		show_error("str_root_directory_temp", install_root);
		return;
	}

	if (hasCyrillicOrSpaceInBinaryPath())
		show_error("str_root_directory_error", install_root);
}
