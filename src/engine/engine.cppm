export module engine;

import ext.windows;
import core.file_system;
import engine.ambient;
import engine.api;
import engine.window_geometry;
import ext.coco;
import ext.saucer;
import ui;

// CALLBACK is a calling-convention macro from <windows.h>; a macro cannot cross
// a module boundary, so the window hook below defines it here.
#ifndef CALLBACK
	#define CALLBACK __stdcall
#endif

export class Engine final : public IEngineAPI
{
	std::optional<saucer::application> _app;
	std::shared_ptr<saucer::window>	   _window;
	std::optional<saucer::smartview>   _view;

	std::shared_ptr<Ui>	  _ui{ nullptr };
	std::shared_ptr<File> _file_user_setting;

	HWND			_hwnd_console;
	std::streambuf *_cin_buffer, *_cout_buffer, *_cerr_buffer;
	std::fstream	_console_input, _console_output, _console_error;
	std::FILE*		_fp_console;

	// UI update ticker: posts update() to the main thread where JS and WebView2 live.
	std::jthread	  _update_ticker;
	std::atomic<bool> _update_ticker_run{ false };

	// Ambient backdrop sampler: captures a low-resolution frame behind the
	// window twice a second; the UI ticker applies the latest palette.
	AmbientSampler _ambient;

	// Debounced WINDOW geometry persistence (see markWindowGeometryDirty).
	std::atomic<bool>						   _geom_dirty{ false };
	std::chrono::steady_clock::time_point	   _geom_dirty_since{};
	std::mutex								   _geom_mutex{};
	static constexpr std::chrono::milliseconds c_geom_flush_delay{ 500 };

	// Move/resize hook (WM_EXITSIZEMOVE): saucer has no move event, so the
	// final position/size after a drag is settled and persisted here.
	WNDPROC _prev_wndproc{ nullptr };

	// Geometry decided by _restoreWindowGeometry, re-applied after show():
	// saucer caches the DPI at window creation (primary monitor), so the
	// pre-show set_size computes the physical size with a stale DPI when
	// restoring onto another monitor. After show() the cache is synced via
	// WM_DPICHANGED and the same logical values land correctly.
	window_geometry::Geometry _restored_geo{};
	unsigned				  _restored_dpi{ 96 };
	bool					  _have_restored{ false };
	static LRESULT CALLBACK	  _windowHookProc(HWND hwnd, UINT msg, WPARAM w_param, LPARAM l_param);

public:
	Engine();
	~Engine() noexcept override;

	static Engine& get();

	void initialize();
	void run();

	saucer::smartview*				webview() override;
	std::shared_ptr<saucer::window> window() override;
	void							showConsole() override;
	void							hideConsole() override;
	void							quit() override;
	void							markWindowGeometryDirty() override;
	void							flushWindowGeometry() override;

	std::shared_ptr<File>& userConfig() override;

	bool hasCyrillicOrSpaceInBinaryPath() override;

private:
	bool		_checkRunApp();
	void		_finish();
	void		_restoreWindowGeometry();
	void		_reapplyWindowGeometry();
	void		_maybeFlushWindowGeometry();
	void		_flushWindowGeometry();
	void		_installMoveHook();
	void		_removeMoveHook();
	void		_onSizeMoveEnd();
	std::string _getSystemLocale();
	void		_forceSetWindowIcon(HWND hwnd, const wchar_t* iconPath);
	void		_applyDarkTitleBar(HWND hwnd);
	void		_setupScheme(saucer::smartview& view);
	void		_startUpdateTicker(saucer::application* app);
	void		_stopUpdateTicker();
	coco::stray _start(saucer::application* app);
};
