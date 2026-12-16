module engine.ambient;

import ext.windows;

namespace
{
	struct AmbientSwatch
	{
		int	   x_pct;
		int	   y_pct;
		BYTE   r;
		BYTE   g;
		BYTE   b;
		double alpha;
	};

	constexpr int c_grid_width	= 320;
	constexpr int c_grid_height = 240;
	constexpr int c_grid_cols	= 4;
	constexpr int c_grid_rows	= 3;
	constexpr int c_cell_size	= c_grid_width / c_grid_cols;
	static_assert(c_cell_size * c_grid_cols == c_grid_width);
	static_assert(c_cell_size * c_grid_rows == c_grid_height);

	std::string buildAmbientCss(const std::span<const BYTE> pixels, std::array<BYTE, c_grid_cols * c_grid_rows * 3>& previous, bool& has_previous)
	{
		std::array<AmbientSwatch, c_grid_cols * c_grid_rows> cells{};
		size_t												 count{ 0 };
		bool												 any_visible{ false };

		for (int row = 0; row < c_grid_rows; ++row)
		{
			for (int col = 0; col < c_grid_cols; ++col)
			{
				int sr = 0;
				int sg = 0;
				int sb = 0;

				for (int y = row * c_cell_size; y < (row + 1) * c_cell_size; ++y)
				{
					for (int x = col * c_cell_size; x < (col + 1) * c_cell_size; ++x)
					{
						const auto i  = static_cast<size_t>((y * c_grid_width + x) * 4);
						sb			 += pixels[i];
						sg			 += pixels[i + 1];
						sr			 += pixels[i + 2];
					}
				}

				constexpr int samples = c_cell_size * c_cell_size;
				const int	  r		  = sr / samples;
				const int	  g		  = sg / samples;
				const int	  b		  = sb / samples;
				const double  luma	  = 0.2126 * r + 0.7152 * g + 0.0722 * b;

				// Averaging cells over a large region washes colors toward gray;
				// pull them away from luma a bit so the backdrop keeps the hue.
				constexpr double saturation = 1.22;
				const auto		 vivid		= [luma](int channel)
				{ return static_cast<int>(std::clamp(std::lround(luma + (channel - luma) * saturation), 0L, 255L)); };

				const int cell_index = row * c_grid_cols + col;
				const int base		 = cell_index * 3;
				int		  vr		 = vivid(r);
				int		  vg		 = vivid(g);
				int		  vb		 = vivid(b);

				// Gentle temporal smoothing: accept only a small part of each
				// new sample so tick-to-tick color changes stay continuous.
				if (has_previous)
				{
					constexpr int keep = 85;
					vr				   = (previous[base] * keep + vr * (100 - keep)) / 100;
					vg				   = (previous[base + 1] * keep + vg * (100 - keep)) / 100;
					vb				   = (previous[base + 2] * keep + vb * (100 - keep)) / 100;
				}
				previous[base]	   = static_cast<BYTE>(vr);
				previous[base + 1] = static_cast<BYTE>(vg);
				previous[base + 2] = static_cast<BYTE>(vb);

				const double vluma		= 0.2126 * vr + 0.7152 * vg + 0.0722 * vb;
				const double visibility = std::clamp((vluma - 8.0) / 42.0, 0.0, 1.0);
				const double alpha		= std::clamp(0.30 + vluma / 255.0 * 0.36, 0.30, 0.66) * visibility;
				any_visible				= any_visible || alpha > 0.01;

				cells[count++] = AmbientSwatch{
					.x_pct = ((col * c_cell_size + c_cell_size / 2) * 100) / c_grid_width,
					.y_pct = ((row * c_cell_size + c_cell_size / 2) * 100) / c_grid_height,
					.r	   = static_cast<BYTE>(vr),
					.g	   = static_cast<BYTE>(vg),
					.b	   = static_cast<BYTE>(vb),
					.alpha = alpha,
				};
			}
		}

		has_previous = true;

		if (!any_visible)
			return {};

		std::string css = "linear-gradient(180deg, rgba(7, 9, 15, 0.22), rgba(7, 9, 15, 0.64))";

		for (size_t i = 0; i < count; ++i)
		{
			const auto& s = cells[i];

			css += std::format(
				", radial-gradient(ellipse 34% 42% at {}% {}%, rgba({}, {}, {}, {:.3f}) 0%, rgba({}, {}, {}, 0) 100%)",
				s.x_pct,
				s.y_pct,
				static_cast<int>(s.r),
				static_cast<int>(s.g),
				static_cast<int>(s.b),
				s.alpha,
				static_cast<int>(s.r),
				static_cast<int>(s.g),
				static_cast<int>(s.b)
			);
		}

		css += ", var(--bg)";
		return css;
	}

	std::string captureAmbientCss(HWND hwnd, std::array<BYTE, c_grid_cols * c_grid_rows * 3>& previous, bool& has_previous)
	{
		if (!hwnd || IsIconic(hwnd))
			return {};

		RECT client{};
		if (!GetClientRect(hwnd, &client) || client.right <= 0 || client.bottom <= 0)
			return {};

		POINT origin{};
		if (!ClientToScreen(hwnd, &origin))
			return {};

		const int screen_x = GetSystemMetrics(SM_XVIRTUALSCREEN);
		const int screen_y = GetSystemMetrics(SM_YVIRTUALSCREEN);
		const int screen_w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
		const int screen_h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
		const int x0	   = std::max<int>(origin.x, screen_x);
		const int y0	   = std::max<int>(origin.y, screen_y);
		const int x1	   = std::min<int>(origin.x + static_cast<int>(client.right), screen_x + screen_w);
		const int y1	   = std::min<int>(origin.y + static_cast<int>(client.bottom), screen_y + screen_h);

		if (x1 <= x0 || y1 <= y0)
			return {};

		struct AffinityRestore
		{
			HWND hwnd;
			~AffinityRestore() { SetWindowDisplayAffinity(hwnd, WDA_NONE); }
		};

		if (!SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE))
			return {};

		const AffinityRestore restore{ hwnd };

		// Let DWM apply the exclusion before grabbing pixels; otherwise a
		// capture racing the state change can sample our own dark window.
		Sleep(20);

		HDC screen = GetDC(nullptr);
		if (!screen)
			return {};

		HDC		mem = CreateCompatibleDC(screen);
		HBITMAP bmp = mem ? CreateCompatibleBitmap(screen, c_grid_width, c_grid_height) : nullptr;

		if (!mem || !bmp)
		{
			if (bmp)
				DeleteObject(bmp);
			if (mem)
				DeleteDC(mem);
			ReleaseDC(nullptr, screen);
			return {};
		}

		const HGDIOBJ old = SelectObject(mem, bmp);
		bool		  captured{ false };
		if (old)
		{
			captured = StretchBlt(mem, 0, 0, c_grid_width, c_grid_height, screen, x0, y0, x1 - x0, y1 - y0, SRCCOPY | CAPTUREBLT) != 0;
			SelectObject(mem, old);
		}

		BITMAPINFO bmi{};
		bmi.bmiHeader.biSize		= sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth		= c_grid_width;
		bmi.bmiHeader.biHeight		= -c_grid_height;
		bmi.bmiHeader.biPlanes		= 1;
		bmi.bmiHeader.biBitCount	= 32;
		bmi.bmiHeader.biCompression = BI_RGB;

		std::vector<BYTE> pixels(static_cast<size_t>(c_grid_width) * c_grid_height * 4);
		const int		  lines = captured ? GetDIBits(mem, bmp, 0, c_grid_height, pixels.data(), &bmi, DIB_RGB_COLORS) : 0;

		DeleteObject(bmp);
		DeleteDC(mem);
		ReleaseDC(nullptr, screen);

		if (lines != c_grid_height)
			return {};

		return buildAmbientCss(pixels, previous, has_previous);
	}
}	 // namespace

namespace
{
	bool supportsCaptureExclusion()
	{
		// WDA_EXCLUDEFROMCAPTURE exists since Windows 10 2004 (build 19041).
		// Older systems silently treat it as WDA_MONITOR (a black rectangle in
		// captures), so check the real build via ntdll's RtlGetVersion instead
		// of relying on SetWindowDisplayAffinity's return value.
		const HMODULE ntdll = LoadLibraryW(L"ntdll.dll");
		if (!ntdll)
			return false;

		using RtlGetVersionFn	   = LONG(__stdcall*)(RTL_OSVERSIONINFOW*);
		const auto rtl_get_version = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
		if (!rtl_get_version)
		{
			FreeLibrary(ntdll);
			return false;
		}

		RTL_OSVERSIONINFOW info{};
		info.dwOSVersionInfoSize = sizeof(info);
		const LONG status		 = rtl_get_version(&info);
		FreeLibrary(ntdll);

		if (status < 0)
			return false;

		if (info.dwMajorVersion != 10)
			return info.dwMajorVersion > 10;

		return info.dwBuildNumber >= 19'041;
	}
}	 // namespace

AmbientSampler::~AmbientSampler()
{
	stop();
}

void AmbientSampler::start(HWND hwnd)
{
	if (_running || !hwnd || !supportsCaptureExclusion())
		return;

	// Probe the API once; if the exclusion is unavailable leave the sampler
	// stopped so the static CSS gradient stays in place.
	if (!SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE))
		return;

	SetWindowDisplayAffinity(hwnd, WDA_NONE);

	_running = true;
	_thread	 = std::jthread([this, hwnd](std::stop_token token) { _run(hwnd, token); });
}

void AmbientSampler::stop()
{
	_running = false;

	if (!_thread.joinable())
		return;

	_thread.request_stop();
	_thread.join();
}

std::string AmbientSampler::takePending()
{
	const std::lock_guard lock{ _mutex };
	if (!_has_pending)
		return {};

	_has_pending = false;
	return std::move(_pending);
}

void AmbientSampler::_run(HWND hwnd, std::stop_token token)
{
	using namespace std::chrono;

	constexpr auto c_first_sample_delay = milliseconds(350);
	constexpr auto c_sample_interval	= milliseconds(500);
	constexpr auto c_sleep_slice		= milliseconds(25);

	// Give the window/WebView2 time to paint the first frame before sampling.
	auto next = steady_clock::now() + c_first_sample_delay;

	std::array<BYTE, c_grid_cols * c_grid_rows * 3> previous{};
	bool											has_previous{ false };

	while (!token.stop_requested() && _running)
	{
		const auto now = steady_clock::now();
		if (now < next)
		{
			const auto remaining = duration_cast<milliseconds>(next - now);
			std::this_thread::sleep_for(remaining < c_sleep_slice ? remaining : c_sleep_slice);
			continue;
		}

		next = now + c_sample_interval;

		if (auto css = captureAmbientCss(hwnd, previous, has_previous); !css.empty())
		{
			const std::lock_guard lock{ _mutex };
			_pending	 = std::move(css);
			_has_pending = true;
		}
	}
}
