export module engine.ambient;

import ext.windows;

// Samples the desktop behind the main window and builds a CSS gradient palette
// for the ambient backdrop. Requires WDA_EXCLUDEFROMCAPTURE (Windows 10 2004+);
// on older systems start() is a no-op and the UI keeps its static gradient.
export class AmbientSampler final
{
public:
	AmbientSampler() = default;
	~AmbientSampler();

	AmbientSampler(const AmbientSampler&)			 = delete;
	AmbientSampler& operator=(const AmbientSampler&) = delete;

	// Starts sampling the desktop behind hwnd. No-op when a sampler is already
	// running or the OS lacks WDA_EXCLUDEFROMCAPTURE (Windows 10 before 2004).
	void start(HWND hwnd);

	// Stops and joins the sampler thread. Idempotent.
	void stop();

	// Returns and clears the latest CSS palette, or empty when none is ready.
	std::string takePending();

private:
	void _run(HWND hwnd, std::stop_token token);

	std::jthread	  _thread;
	std::atomic<bool> _running{ false };
	std::mutex		  _mutex{};
	std::string		  _pending;
	bool			  _has_pending{ false };
};
